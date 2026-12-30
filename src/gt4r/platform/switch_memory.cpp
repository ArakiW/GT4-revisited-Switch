// The console's own memory, asked with the retail-legal Application syscall svcGetInfo (0x29):
//
//   svcGetInfo(InfoType_TotalMemorySize)  the memory the console gave this game
//   svcGetInfo(InfoType_UsedMemorySize)   what this game is using of it
//
// NOTE: Do NOT call svcGetSystemInfo (0x6f) here! 0x6f is a privileged system-module SVC
// forbidden in retail/HOME Menu Application NPDMs — calling it from an installed NSP on
// real Horizon OS / Atmosphere kills the process immediately at startup with InvalidSvc.

#include "gt4r/platform/memory.h"

#include <cstdlib>
#include <cstring>
#include <new>
#include <pthread.h>
#include <switch.h>

namespace gt4r::platform {

namespace {

bool ask_info(u32 id, u64& out) {
    u64 value = 0;
    if (R_FAILED(svcGetInfo(&value, id, CUR_PROCESS_HANDLE, 0))) return false;
    if (value == 0) return false;
    out = value;
    return true;
}

} // namespace

MemoryInfo memory_info() {
    MemoryInfo m;
    const bool have_process = ask_info(InfoType_TotalMemorySize, m.available) &&
                              ask_info(InfoType_UsedMemorySize, m.used);
    m.known = have_process;
    return m;
}

bool is_low_memory_applet() {
    const AppletType at = appletGetAppletType();
    if (at != AppletType_Application && at != AppletType_SystemApplication) return true;
    const MemoryInfo m = memory_info();
    return m.known && m.available > 0 && m.available < (1024ULL * 1024ULL * 1024ULL);
}

} // namespace gt4r::platform

// devkitPro libnx defaults pthread/std::thread/std::async stack size to only 128 KB (0x20000),
// and hardcodes priority 0x3B (59, lowest starvation level) on default Core 0 inside
// __syscall_thread_create — which both risks Mesa/Menu stack overflow and lets background workers
// either starve at 0x3B or contend with the main 60 FPS render/physics thread on Core 0.
// Linked with -Wl,--wrap=pthread_create on Switch:
//   1. Expands worker stacks to 1 MiB (512 KiB in low-memory Applet mode);
//   2. Sets worker priority to 0x30 (48: cleanly below main thread 0x2C=44, above 0x3B starvation);
//   3. Pins worker affinity to Cores 1 & 2 (mask 0x6) in Application mode, keeping Core 0 free for
//      the main render/physics thread and strictly leaving Core 3 untouched for Horizon OS
//      (Volume 31 §4.2.4: taking Core 3 regresses real-hardware FPS by -6%).
namespace {

struct PthreadWorkerTrampolineArg {
    void* (*start_routine)(void*);
    void* arg;
};

bool switch_thread_opt_enabled() {
    static const bool enabled = [] {
        const char* v = std::getenv("GT4R_SWITCH_THREAD_OPT");
        if (!v || !*v) return true;
        return std::strcmp(v, "0") != 0 && std::strcmp(v, "off") != 0 && std::strcmp(v, "false") != 0;
    }();
    return enabled;
}

void* pthread_worker_trampoline(void* raw) {
    auto* pack = static_cast<PthreadWorkerTrampolineArg*>(raw);
    void* (*fn)(void*) = pack->start_routine;
    void* arg = pack->arg;
    delete pack;
    if (switch_thread_opt_enabled()) {
        // Priority 0x30 (48): strictly below main thread (0x2C = 44), above libnx default 0x3B (59).
        svcSetThreadPriority(CUR_THREAD_HANDLE, 0x30);
        // Cores 1 & 2 only (bitmask 0x6): keeps Core 0 dedicated to 60 FPS main loop and leaves Core 3 for HOS.
        if (!gt4r::platform::is_low_memory_applet()) {
            svcSetThreadCoreMask(CUR_THREAD_HANDLE, -1, 0x6);
        }
    }
    return fn(arg);
}

} // namespace

extern "C" int __real_pthread_create(pthread_t* thread, const pthread_attr_t* attr,
                                     void* (*start_routine)(void*), void* arg);

extern "C" int __wrap_pthread_create(pthread_t* thread, const pthread_attr_t* attr,
                                     void* (*start_routine)(void*), void* arg) {
    pthread_attr_t local;
    if (attr) local = *attr;
    else pthread_attr_init(&local);
    const size_t min_stack = gt4r::platform::is_low_memory_applet() ? size_t(512 * 1024) : size_t(1024 * 1024);
    if (!local.stackaddr && (local.stacksize <= 0 || size_t(local.stacksize) < min_stack)) {
        pthread_attr_setstacksize(&local, min_stack);
    }
    int rc = 0;
    if (start_routine && switch_thread_opt_enabled()) {
        auto* pack = new (std::nothrow) PthreadWorkerTrampolineArg{start_routine, arg};
        if (pack) {
            rc = __real_pthread_create(thread, &local, pthread_worker_trampoline, pack);
            if (rc != 0) delete pack;
        } else {
            rc = __real_pthread_create(thread, &local, start_routine, arg);
        }
    } else {
        rc = __real_pthread_create(thread, &local, start_routine, arg);
    }
    if (!attr) pthread_attr_destroy(&local);
    return rc;
}

// devkitPro libnx does not implement __syscall_thread_detach: pthread_detach() returns ENOSYS
// ("Function not implemented"), causing any C++ std::thread::detach() (e.g. VersionCheck::start,
// ModArchive, Pcsx2Relister) to throw an uncaught std::system_error and abort on Switch.
// Meanwhile, stubbing detach to `return 0` without ever joining leaks Horizon OS thread handles
// and stacks until the 96-thread process limit is exhausted.
// Linked with -Wl,--wrap=pthread_detach: hands detached pthreads to a lightweight background
// libnx reaper thread that calls pthread_join() to reclaim each thread's handle and stack cleanly.
namespace {

constexpr size_t kReaperQueueCap = 128;
Mutex g_reaper_mutex;
CondVar g_reaper_cv;
pthread_t g_reaper_queue[kReaperQueueCap]{};
size_t g_reaper_head = 0;
size_t g_reaper_tail = 0;
size_t g_reaper_count = 0;
bool g_reaper_started = false;
Thread g_reaper_thread{};

void detached_reaper_main(void*) {
    for (;;) {
        mutexLock(&g_reaper_mutex);
        while (g_reaper_count == 0) {
            condvarWait(&g_reaper_cv, &g_reaper_mutex);
        }
        const pthread_t tid = g_reaper_queue[g_reaper_head];
        g_reaper_head = (g_reaper_head + 1) % kReaperQueueCap;
        --g_reaper_count;
        mutexUnlock(&g_reaper_mutex);
        pthread_join(tid, nullptr);
    }
}

void ensure_reaper_started_locked() {
    if (g_reaper_started) return;
    if (R_SUCCEEDED(threadCreate(&g_reaper_thread, detached_reaper_main, nullptr, nullptr, 64 * 1024, 0x34, 0))) {
        if (R_SUCCEEDED(threadStart(&g_reaper_thread))) {
            g_reaper_started = true;
        } else {
            threadClose(&g_reaper_thread);
        }
    }
}

} // namespace

extern "C" int __wrap_pthread_detach(pthread_t thread) {
    mutexLock(&g_reaper_mutex);
    ensure_reaper_started_locked();
    if (g_reaper_started && g_reaper_count < kReaperQueueCap) {
        g_reaper_queue[g_reaper_tail] = thread;
        g_reaper_tail = (g_reaper_tail + 1) % kReaperQueueCap;
        ++g_reaper_count;
        condvarWakeOne(&g_reaper_cv);
    }
    mutexUnlock(&g_reaper_mutex);
    return 0;
}
