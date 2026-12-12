#include "gt4r/save/replace.h"

#include "gt4r/base/file_copy.h"

#include <system_error>

namespace gt4r::save {

namespace fs = std::filesystem;

namespace {

// A name beside the file that nothing has: the old file is put aside under it.
fs::path free_name(const fs::path& file, const char* suffix) {
    fs::path p = fs::path(file.string() + suffix);
    std::error_code ec;
    for (int i = 1; fs::exists(p, ec); ++i) p = fs::path(file.string() + suffix + std::to_string(i));
    return p;
}

} // namespace

bool replace_file_by_aside(const fs::path& from, const fs::path& to, std::string* why) {
    std::error_code ec;
    // The old file, put aside under a name nothing has.
    const fs::path aside = free_name(to, ".old");
    ec.clear();
    fs::rename(to, aside, ec);
    if (ec) {
        // The old file cannot be moved: write the new one over it instead. The new file
        // is still there, so nothing is lost.
        if (!copy_file_bytes(from, to, why)) return false;
        std::error_code ignored;
        fs::remove(from, ignored);
        return true;
    }
    // The new file in the old one's place.
    ec.clear();
    fs::rename(from, to, ec);
    if (ec) {
        // It did not go in: put the old file back where it was.
        std::error_code ignored;
        fs::rename(aside, to, ignored);
        if (why) *why = "cannot rename " + from.filename().string() + " onto " + to.filename().string() + ": " + ec.message();
        return false;
    }
    // The new file is there: the old one can go.
    std::error_code ignored;
    fs::remove(aside, ignored);
    return true;
}

bool replace_file(const fs::path& from, const fs::path& to, std::string* why) {
    std::error_code ec;
    fs::rename(from, to, ec);
    if (!ec) return true;
    const std::error_code direct = ec;
    ec.clear();
    if (fs::is_regular_file(to, ec)) {
        // The file is there and the rename would not replace it: do it by hand.
        return replace_file_by_aside(from, to, why);
    }
    // There is no file to replace, so the rename failed for another reason: the new file
    // is written where it belongs all the same.
    if (!copy_file_bytes(from, to, why)) {
        if (why) *why = "cannot put " + from.filename().string() + " in place of " + to.filename().string() + ": " + direct.message() + "; " + *why;
        return false;
    }
    std::error_code ignored;
    fs::remove(from, ignored);
    return true;
}

} // namespace gt4r::save
