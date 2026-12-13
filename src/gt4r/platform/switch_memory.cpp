// The console's own memory, asked with the retail-legal Application syscall svcGetInfo (0x29):
//
//   svcGetInfo(InfoType_TotalMemorySize)  the memory the console gave this game
//   svcGetInfo(InfoType_UsedMemorySize)   what this game is using of it
//
// NOTE: Do NOT call svcGetSystemInfo (0x6f) here! 0x6f is a privileged system-module SVC
// forbidden in retail/HOME Menu Application NPDMs — calling it from an installed NSP on
// real Horizon OS / Atmosphere kills the process immediately at startup with InvalidSvc.

#include "gt4r/platform/memory.h"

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

} // namespace gt4r::platform
