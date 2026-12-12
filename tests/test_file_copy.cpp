// Copying files by hand: the console's own copy is not implemented, so the game reads
// the bytes and writes them itself.

#include "test_framework.h"

#include "gt4r/base/file_copy.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

fs::path work_dir() {
    const fs::path dir = fs::temp_directory_path() / "gt4r-file-copy";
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

// A file's bytes are copied: a small one, and one bigger than the buffer it goes in.
TEST(a_file_is_copied) {
    const fs::path dir = work_dir();
    const fs::path from = dir / "from", to = dir / "to";
    write(from, "the bytes of the file");
    std::string why;
    CHECK(gt4r::copy_file_bytes(from, to, &why));
    CHECK(read(to) == "the bytes of the file");
    std::printf("  why: %s\n", why.c_str());
}

TEST(a_big_file_is_copied) {
    const fs::path dir = work_dir();
    const fs::path from = dir / "big", to = dir / "big.copy";
    std::string big;
    big.reserve(300000);
    for (int i = 0; i < 300000; ++i) big.push_back(char('a' + (i % 26)));
    write(from, big);
    std::string why;
    CHECK(gt4r::copy_file_bytes(from, to, &why));
    CHECK(fs::file_size(to) == big.size());
    CHECK(read(to) == big);
}

// A folder is copied: its files, and the folders in it.
TEST(a_folder_is_copied) {
    const fs::path dir = work_dir();
    const fs::path from = dir / "card", to = dir / "card.copy";
    fs::create_directories(from / "inner");
    write(from / "game", "the game data");
    write(from / "garage", "the garage");
    write(from / "inner" / "deeper", "a file in a folder in it");
    std::string why;
    CHECK(gt4r::copy_folder(from, to, &why));
    CHECK(read(to / "game") == "the game data");
    CHECK(read(to / "garage") == "the garage");
    CHECK(read(to / "inner" / "deeper") == "a file in a folder in it");
    std::printf("  why: %s\n", why.c_str());
}

// A file that is not there: the copy says so and does not write anything.
TEST(a_file_that_is_not_there_is_not_copied) {
    const fs::path dir = work_dir();
    std::string why;
    CHECK(!gt4r::copy_file_bytes(dir / "there-is-no-such-file", dir / "to", &why));
    CHECK(!why.empty());
    CHECK(!fs::exists(dir / "to"));
    std::printf("  why: %s\n", why.c_str());
}
