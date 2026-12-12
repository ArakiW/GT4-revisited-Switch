#pragma once

// The paths the game opens and remembers: a path with a root ("/games/x.iso"), a device in
// front of it ("sdmc:/gt4/x.iso"), and the broken one an older version of the port wrote down
// ("/sdmc:/gt4/x.iso"), where the folder the game runs in was put in front of the device.

#include <string>

namespace gt4r {

// A path with a root ("/games/x.iso") or a device in front of it ("sdmc:/gt4/x.iso") is
// absolute already: the folder the game runs in must not be put in front of it.
inline bool is_absolute_path(const std::string& path) {
    if (path.empty()) return false;
    if (path[0] == '/' || path[0] == '\\') return true;
    const size_t colon = path.find(':');
    return colon != std::string::npos && colon > 0; // "sdmc:/..." and "C:\..." alike
}

// The device path of a path that was written down broken: "/sdmc:/gt4/x.iso" is
// "sdmc:/gt4/x.iso" again. A path with a root of its own ("/games/x.iso"), a Windows path
// and a relative one are left alone.
inline std::string repaired_device_path(const std::string& path) {
    if (path.size() > 2 && path[0] == '/' && path[1] != '/' && path.find(':') != std::string::npos) return path.substr(1);
    return path;
}

} // namespace gt4r
