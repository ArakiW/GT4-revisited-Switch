// What the machine says about its memory: how much this process may use, how much of
// it it does use, and how much the machine has in all.
//
// Only the console can answer this: the Switch's own system calls say how much memory
// the game was given and how much of it is in use, and that is the number that decides
// whether a race fits on the console at all (the console has a few hundred megabytes
// for a game, where a desktop has gigabytes). A desktop build has no answer to give
// and says so; the self-check's report then carries that instead of a number.

#pragma once

#include <cstdint>

namespace gt4r::platform {

struct MemoryInfo {
    bool known = false;            // the machine could be asked at all
    std::uint64_t available = 0;   // the memory given to this process (bytes)
    std::uint64_t used = 0;        // what this process is using of it (bytes)
    std::uint64_t system_total = 0;  // the machine's own memory (bytes)
    std::uint64_t system_used = 0;   // what the system is using of it (bytes)
};

// What the machine says. On the console: the console's own numbers.
MemoryInfo memory_info();

// True on Switch when running inside the low-memory Album/Applet environment (~350-442 MB RAM
// instead of full 3.28 GB Application RAM). Always false on desktop/mobile.
bool is_low_memory_applet();

} // namespace gt4r::platform
