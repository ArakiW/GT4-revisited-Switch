#include "gt4r/base/file_copy.h"

#include <fstream>
#include <system_error>
#include <vector>

namespace gt4r {

namespace fs = std::filesystem;

namespace {

// The bytes in flight at a time.
constexpr size_t kChunk = 64 * 1024;

} // namespace

bool copy_file_bytes(const fs::path& from, const fs::path& to, std::string* why) {
    std::ifstream in(from, std::ios::binary);
    if (!in) {
        if (why) *why = "cannot read " + from.filename().string();
        return false;
    }
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!out) {
        if (why) *why = "cannot write " + to.filename().string();
        return false;
    }
    std::vector<char> buffer(kChunk);
    while (in) {
        in.read(buffer.data(), std::streamsize(buffer.size()));
        const std::streamsize got = in.gcount();
        if (got > 0) out.write(buffer.data(), got);
    }
    out.flush();
    if (!out) {
        if (why) *why = "cannot write " + to.filename().string();
        return false;
    }
    return true;
}

bool copy_folder(const fs::path& from, const fs::path& to, std::string* why) {
    std::error_code ec;
    fs::create_directories(to, ec);
    if (ec) {
        if (why) *why = "cannot make the folder " + to.filename().string() + ": " + ec.message();
        return false;
    }
    for (const auto& e : fs::directory_iterator(from, ec)) {
        const fs::path target = to / e.path().filename();
        if (e.is_directory()) {
            if (!copy_folder(e.path(), target, why)) return false;
            continue;
        }
        if (!e.is_regular_file()) continue;
        if (!copy_file_bytes(e.path(), target, why)) return false;
    }
    if (ec) {
        if (why) *why = "cannot read the folder " + from.filename().string() + ": " + ec.message();
        return false;
    }
    return true;
}

} // namespace gt4r
