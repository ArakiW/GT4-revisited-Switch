#pragma once

// Copying files.
//
// The C library's own copy is not everywhere: on the console it is not implemented (the
// call fails with ENOSYS), so the bytes are read and written by hand instead. That is
// the same on every machine, and it is what the saves and their backups use.

#include <filesystem>
#include <string>

namespace gt4r {

// A copy of a file's bytes: `to` is written (and replaces what is there).
bool copy_file_bytes(const std::filesystem::path& from, const std::filesystem::path& to, std::string* why = nullptr);

// A copy of a folder: the folder is made, and the files in it (and the folders in it)
// are copied into it.
bool copy_folder(const std::filesystem::path& from, const std::filesystem::path& to, std::string* why = nullptr);

} // namespace gt4r
