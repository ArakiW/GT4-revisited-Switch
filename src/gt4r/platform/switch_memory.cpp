// The console's own memory, asked with the retail-legal Application syscall svcGetInfo (0x29):
//
//   svcGetInfo(InfoType_TotalMemorySize)  the memory the console gave this game
//   svcGetInfo(InfoType_UsedMemorySize)   what this game is using of it
//
// NOTE: Do NOT call svcGetSystemInfo (0x6f) here! 0x6f is a privileged system-module SVC
// forbidden in retail/HOME Menu Application NPDMs — calling it from an installed NSP on
// real Horizon OS / Atmosphere kills the process immediately at startup with InvalidSvc.

#include "gt4r/platform/memory.h"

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
// which can overflow during MenuCars/MenuSlides/CarDatabase/Mesa worker execution (e.g. a single
// Mesa compiler frame allocates 132 KB). Linked with -Wl,--wrap=pthread_create on Switch so every
// worker thread without a custom stack buffer receives a safe page-aligned 1 MiB stack (512 KiB
// in low-memory Applet mode).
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
    const int rc = __real_pthread_create(thread, &local, start_routine, arg);
    if (!attr) pthread_attr_destroy(&local);
    return rc;
}
