#pragma once

// Putting a file in place of another one.
//
// The saves are written beside the file they replace and are then renamed onto it, so
// that a file is either the old one or the new one and never half of one. That rename
// has to be able to replace a file that is already there.
//
// Some C libraries cannot do that: newlib (the console's) implements rename() as link()
// followed by unlink(), and link() refuses a target that is already there, so the rename
// fails and the file is never replaced. What is here does what the rename would have
// done: the old file is put aside, the new one is renamed into its place, and the old one
// is removed only once the new one is there.

#include <filesystem>
#include <string>

namespace gt4r::save {

// Put the file `from` in place of the file `to` (which is replaced). True when `to`
// holds the new file's bytes afterwards. `why`, when given, says what went wrong.
bool replace_file(const std::filesystem::path& from, const std::filesystem::path& to, std::string* why = nullptr);

// The way around a rename that cannot replace a file: the old file is put aside, the new
// one is renamed into its place, and the old one is removed only once the new one is
// there. True when `to` holds the new file's bytes afterwards.
bool replace_file_by_aside(const std::filesystem::path& from, const std::filesystem::path& to, std::string* why = nullptr);

} // namespace gt4r::save
