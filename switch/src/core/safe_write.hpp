#pragma once

#include <string>

namespace moviearchive::safewrite {

// Puts `file` at `path`, over the file that may be there already. The file
// service of the console refuses that rename, so the old file goes first.
// `file` is gone after a true; after a false it is still there.
bool replaceWith(const std::string& file, const std::string& path);

// Writes `text` to `path` through `replaceWith()`, so the card keeps the old
// file or the new one and never half of one. If the rename is refused even
// then, the text is written straight to `path`, so the work is not lost.
//
// A failure says why in `error` when it is not null.
bool writeText(const std::string& path, const std::string& text, std::string* error);

}  // namespace moviearchive::safewrite
