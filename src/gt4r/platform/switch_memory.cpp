// The console's own memory, asked with the system calls the kernel has for it:
//
//   svcGetInfo(InfoType_TotalMemorySize)  the memory the console gave this game
//   svcGetInfo(InfoType_UsedMemorySize)   what this game is using of it
//   svcGetSystemInfo(SystemInfoType_TotalPhysicalMemorySize)  the console's memory
//
// INVALID_HANDLE is the kernel's way of naming the current process (libnx's own
// switch/kernel/detect.h asks the same way). A call that fails (an emulator that does
// not know the id, a console that does not answer) leaves the numbers at zero and the
// report says that the machine did not tell.

#include "gt4r/platform/memory.h"

#include <switch.h>

namespace gt4r::platform {

namespace {

// The numbers about the process. The kernel's own name for the process that is
// asking is CUR_PROCESS_HANDLE; INVALID_HANDLE means "the system" to these calls,
// which is why the process's own numbers do not come with it. A zero answer is
// taken as no answer (a running game has used memory, and a game was given some),
// so the other handle is tried as well.
bool ask_info(u32 id, u64& out) {
    const Handle handles[2] = {CUR_PROCESS_HANDLE, INVALID_HANDLE};
    for (const Handle handle : handles) {
        u64 value = 0;
        if (R_FAILED(svcGetInfo(&value, id, handle, 0))) continue;
        if (value == 0) continue;
        out = value;
        return true;
    }
    return false;
}

// The numbers about the machine: the system itself, which is what INVALID_HANDLE
// names here.
bool ask_system(u64 id, u64& out) {
    const Handle handles[2] = {INVALID_HANDLE, CUR_PROCESS_HANDLE};
    for (const Handle handle : handles) {
        u64 value = 0;
        if (R_FAILED(svcGetSystemInfo(&value, id, handle, 0))) continue;
        if (value == 0) continue;
        out = value;
        return true;
    }
    return false;
}

} // namespace

MemoryInfo memory_info() {
    MemoryInfo m;
    const bool have_process = ask_info(InfoType_TotalMemorySize, m.available) &&
                              ask_info(InfoType_UsedMemorySize, m.used);
    const bool have_system = ask_system(SystemInfoType_TotalPhysicalMemorySize, m.system_total) &&
                              ask_system(SystemInfoType_UsedPhysicalMemorySize, m.system_used);
    m.known = have_process || have_system;
    return m;
}

} // namespace gt4r::platform
