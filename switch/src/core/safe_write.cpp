#include "core/safe_write.hpp"

#include <cstdio>
#include <sys/stat.h>

namespace moviearchive::safewrite {
namespace {

void makeParentDirectories(const std::string& path)
{
    const size_t lastSlash = path.rfind('/');
    if (lastSlash == std::string::npos || lastSlash == 0)
        return;

    size_t start = 0;
    while (start <= lastSlash) {
        const size_t slash = path.find('/', start);
        if (slash == std::string::npos || slash > lastSlash)
            break;

        const std::string current = path.substr(0, slash);
        if (!current.empty() && current.back() != ':')
            mkdir(current.c_str(), 0777);
        start = slash + 1;
    }
}

// Puts `from` at `to` even when `to` is there. The console refuses that rename,
// so the old file goes first; that leaves the new one one rename away.
bool renameOver(const std::string& from, const std::string& to)
{
    if (std::rename(from.c_str(), to.c_str()) == 0)
        return true;
    std::remove(to.c_str());
    return std::rename(from.c_str(), to.c_str()) == 0;
}

bool writeAll(const std::string& path, const std::string& text, std::string* error)
{
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        if (error != nullptr)
            *error = "cannot open " + path;
        return false;
    }

    const size_t written = std::fwrite(text.data(), 1, text.size(), file);
    const bool flushed = std::fflush(file) == 0;
    std::fclose(file);

    if (written != text.size() || !flushed) {
        if (error != nullptr)
            *error = "short write to " + path;
        return false;
    }
    return true;
}

}  // namespace

bool writeText(const std::string& path, const std::string& text, std::string* error)
{
    if (error != nullptr)
        error->clear();

    makeParentDirectories(path);

    const std::string temp = path + ".tmp";
    if (!writeAll(temp, text, error)) {
        std::remove(temp.c_str());
        return false;
    }

    if (renameOver(temp, path))
        return true;

    // Still refused: write the file straight, so the text is not lost.
    std::remove(temp.c_str());
    return writeAll(path, text, error);
}

}  // namespace moviearchive::safewrite
