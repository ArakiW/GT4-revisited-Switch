// Putting a file in place of another one: the way the saves are written, and the way
// around a filesystem whose rename cannot replace a file that is there (the console's).

#include "test_framework.h"

#include "gt4r/save/replace.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

fs::path work_dir() {
    const fs::path dir = fs::temp_directory_path() / "gt4r-replace-file";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    return dir;
}

void write(const fs::path& p, const std::string& text) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
}

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

} // namespace

// The file that is there is replaced by the new one, and the new one is gone.
TEST(a_file_is_put_in_place_of_another_one) {
    const fs::path dir = work_dir();
    const fs::path target = dir / "garage", tmp = dir / "garage.new";
    write(target, "old"), write(tmp, "new");
    std::string why;
    CHECK(gt4r::save::replace_file(tmp, target, &why));
    CHECK(read(target) == "new");
    CHECK(!fs::exists(tmp));
    // (Nothing is left beside it.)
    CHECK(!fs::exists(fs::path(target.string() + ".old")));
}

// The way around a rename that cannot replace a file: the old file is put aside, the new
// one is renamed in, and the old one is gone once the new one is there.
TEST(the_old_file_is_put_aside_and_the_new_one_renamed_in) {
    const fs::path dir = work_dir();
    const fs::path target = dir / "garage", tmp = dir / "garage.new";
    write(target, "old"), write(tmp, "new");
    std::string why;
    CHECK(gt4r::save::replace_file_by_aside(tmp, target, &why));
    CHECK(read(target) == "new");
    CHECK(!fs::exists(tmp));
    CHECK(!fs::exists(fs::path(target.string() + ".old")));
}

// A name that is taken is not used: the leftover of an earlier write is not lost.
TEST(the_name_beside_the_file_is_free) {
    const fs::path dir = work_dir();
    const fs::path target = dir / "garage", tmp = dir / "garage.new";
    write(target, "old"), write(tmp, "new");
    write(fs::path(target.string() + ".old"), "an earlier leftover");
    std::string why;
    CHECK(gt4r::save::replace_file_by_aside(tmp, target, &why));
    CHECK(read(target) == "new");
    // (The earlier leftover is still there: it was not this write's to remove.)
    CHECK(read(fs::path(target.string() + ".old")) == "an earlier leftover");
}

// A file that cannot be put in place: the old file is left as it was, and the new one is
// left beside it. Nothing is lost.
TEST(a_save_is_never_lost) {
    const fs::path dir = work_dir();
    const fs::path target = dir / "garage";
    write(target, "old");
    std::string why;
    CHECK(!gt4r::save::replace_file(dir / "there-is-no-such-file", target, &why));
    CHECK(read(target) == "old");
    CHECK(!why.empty());
    std::printf("  why: %s\n", why.c_str());
}
