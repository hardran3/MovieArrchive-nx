#include "core/log.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sys/stat.h>
#include <sys/statvfs.h>

namespace moviearchive {
namespace {

// Not thread_local: thread-local storage is not reliable on the Switch at
// startup, and a bad TLS access kills the app before main().
const char* g_step = "startup";

std::mutex g_mutex;
FILE* g_file = nullptr;
std::atomic<bool> g_alive{false};
std::string g_path;
std::chrono::steady_clock::time_point g_start;
const size_t kMaxBytes = 512 * 1024;

void makeDirectories(const std::string& path)
{
    std::string current;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t slash = path.find('/', start);
        const std::string part = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (!part.empty()) {
            current += part;
            mkdir(current.c_str(), 0777);
        }
        if (slash == std::string::npos)
            break;
        current += "/";
        start = slash + 1;
    }
}

// Runs before main(), so we can tell a crash before main() from one inside it.
__attribute__((constructor(101))) void earlyBootMark()
{
    FILE* marker = std::fopen("sdmc:/switch/MovieArchive/boot.txt", "w");
    if (marker != nullptr) {
        std::fputs("constructors ran\n", marker);
        std::fclose(marker);
    }
}

}  // namespace

void logInit(const std::string& path)
{
    // Say hello on stdout first, so `nxlink -s -d` shows us even if the file
    // cannot be opened at all.
    std::printf("MovieArchive: log init for %s\n", path.c_str());
    std::fflush(stdout);

    std::lock_guard<std::mutex> lock(g_mutex);

    g_path = path;
    const size_t lastSlash = path.rfind('/');
    if (lastSlash != std::string::npos)
        makeDirectories(path.substr(0, lastSlash));

    // Rotate once so the card does not fill up.
    struct stat info;
    if (stat(path.c_str(), &info) == 0 && static_cast<size_t>(info.st_size) > kMaxBytes) {
        const std::string old = path + ".old";
        std::remove(old.c_str());
        std::rename(path.c_str(), old.c_str());
    }

    errno = 0;
    g_file = std::fopen(path.c_str(), "a");
    if (g_file == nullptr) {
        const int openError = errno;
        std::printf("MovieArchive: cannot open %s, error %d (%s)\n", path.c_str(), openError,
            std::strerror(openError));
        std::fflush(stdout);

        // A crash can leave the old handle on the card; move it aside and retry.
        const std::string previous = path + ".prev";
        std::remove(previous.c_str());
        std::rename(path.c_str(), previous.c_str());
        g_file = std::fopen(path.c_str(), "a");

        if (g_file == nullptr) {
            // Last resort: a file next to the app folder.
            g_file = std::fopen("sdmc:/MovieArchive.log", "a");
            if (g_file != nullptr)
                g_path = "sdmc:/MovieArchive.log";
        }
    }

    struct statvfs card;
    if (statvfs("sdmc:/", &card) == 0) {
        std::printf("MovieArchive: card free %llu MB\n",
            static_cast<unsigned long long>(card.f_bavail) * card.f_frsize / (1024ULL * 1024ULL));
        std::fflush(stdout);
    }

    g_start = std::chrono::steady_clock::now();
    g_alive = true;
}

void logShutdown()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_alive = false;
    if (g_file != nullptr) {
        std::fflush(g_file);
        std::fclose(g_file);
        g_file = nullptr;
    }
}

const std::string& logPath() { return g_path; }

void logStep(const char* name) { g_step = name; }

const char* logCurrentStep() { return g_step; }

void logf(const char* format, ...)
{
    if (!g_alive.load())
        return;

    char message[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    const auto elapsed = std::chrono::steady_clock::now() - g_start;
    const double seconds = std::chrono::duration<double>(elapsed).count();

    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_alive.load())
        return;

    if (g_file != nullptr) {
        std::fprintf(g_file, "[%8.3f] %s\n", seconds, message);
        std::fflush(g_file);
    }
    std::fprintf(stdout, "[%8.3f] %s\n", seconds, message);
    std::fflush(stdout);
}

}  // namespace moviearchive
