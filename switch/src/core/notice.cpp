#include "core/notice.hpp"

#include <array>
#include <mutex>

namespace moviearchive::notice {
namespace {

// The worker thread writes here and the draw thread reads, so one lock.
std::mutex gMutex;
std::array<std::string, 5> gText;  // one per Kind

}  // namespace

void fail(Kind kind, const std::string& text)
{
    std::lock_guard<std::mutex> lock(gMutex);
    gText[static_cast<size_t>(kind)] = text;
}

void ok(Kind kind)
{
    std::lock_guard<std::mutex> lock(gMutex);
    gText[static_cast<size_t>(kind)].clear();
}

std::string text()
{
    std::lock_guard<std::mutex> lock(gMutex);

    std::string out;
    for (const std::string& line : gText) {
        if (line.empty())
            continue;
        if (!out.empty())
            out += "   ";
        out += line;
    }
    return out;
}

}  // namespace moviearchive::notice
