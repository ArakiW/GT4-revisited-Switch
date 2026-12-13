// The memory a machine does not tell: the desktop builds have no console to ask, and
// the numbers the console gives are the point of the call (gt4r/platform/memory.h).

#include "gt4r/platform/memory.h"

namespace gt4r::platform {

MemoryInfo memory_info() {
    // A desktop machine's own memory is not the console's, and the self-check's report
    // is read on the console: a number from here would only be misleading.
    return MemoryInfo{};
}

bool is_low_memory_applet() { return false; }

} // namespace gt4r::platform
