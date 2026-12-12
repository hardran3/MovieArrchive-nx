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

bool replaceWith(const std::string& file, const std::string& path)
{
    // A plain rename is one step where the platform allows it.
    if (std::rename(file.c_str(), path.c_str()) == 0)
        return true;
    std::remove(path.c_str());
    return std::rename(file.c_str(), path.c_str()) == 0;
}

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
    if (replaceWith(temp, path))
        return true;

    // The rename is refused even with nothing in the way: write the file
    // straight, so the text is not lost.
    std::remove(temp.c_str());
    return writeAll(path, text, error);
}

}  // namespace moviearchive::safewrite
