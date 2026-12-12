// Host test for core/notice: the words that stay on the Home screen after a
// failure, and the success that takes them away.
#include <cassert>
#include <cstdio>
#include <string>

#include "core/notice.hpp"

using namespace moviearchive;

namespace {

bool has(const std::string& text, const char* part)
{
    return text.find(part) != std::string::npos;
}

}  // namespace

int main()
{
    assert(notice::text().empty());
    std::printf("notice: nothing on the screen at the start\n");

    // A save that fails says so, and says so still on the next frame: nothing
    // but a success of the same kind takes the words away.
    notice::fail(notice::Kind::Save, "Places did not save.");
    assert(has(notice::text(), "Places did not save."));
    assert(has(notice::text(), "Places did not save."));
    std::printf("notice: a failed save stays on the screen\n");

    notice::ok(notice::Kind::Save);
    assert(notice::text().empty());
    std::printf("notice: a save that works again takes the words away\n");

    // Two kinds of work fail: both fit on the one line.
    notice::fail(notice::Kind::Save, "Places did not save.");
    notice::fail(notice::Kind::Cover, "A cover did not download.");
    const std::string both = notice::text();
    assert(has(both, "Places did not save.") && has(both, "A cover did not download."));
    std::printf("notice: two failures show at once\n");

    // The last word of a kind wins, so the screen is never a list of old news.
    notice::fail(notice::Kind::Save, "Places did not save again.");
    const std::string replaced = notice::text();
    assert(has(replaced, "again"));
    assert(!has(replaced, "Places did not save."));
    std::printf("notice: the last word of a kind wins\n");

    // One success clears only its own kind.
    notice::ok(notice::Kind::Save);
    const std::string rest = notice::text();
    assert(rest.find("Places") == std::string::npos);
    assert(has(rest, "A cover did not download."));
    std::printf("notice: one success leaves the other words alone\n");

    notice::ok(notice::Kind::Cover);
    assert(notice::text().empty());
    std::printf("notice: all clear\n");
    return 0;
}
