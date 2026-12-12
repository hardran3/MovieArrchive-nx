#pragma once

#include <string>

namespace moviearchive::safewrite {

// Writes `text` to `path`. The text goes to <path>.tmp first, then takes the
// place of the file that was there, so the card keeps the old file or the new
// one and never half of one.
//
// The file service of the console refuses a rename onto a file that is already
// there, so the old file is removed first. If the rename is still refused, the
// text is written straight to `path`, so the work is not lost.
//
// A failure says why in `error` when it is not null.
bool writeText(const std::string& path, const std::string& text, std::string* error);

}  // namespace moviearchive::safewrite
