#pragma once

#include <string>

namespace moviearchive::notice {

// One slot for each kind of work that can fail. A message stays until that kind
// of work works again, so a failure cannot pass unseen the way a log line does.
enum class Kind { Save, Library, Refresh, Cover, Config };

// Puts `text` on the Home screen for this kind of work.
void fail(Kind kind, const std::string& text);

// This kind of work worked: its message leaves the screen.
void ok(Kind kind);

// The messages that are up, in one line. Empty when everything worked.
std::string text();

}  // namespace moviearchive::notice
