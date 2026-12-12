#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace moviearchive {

// Downloads cover images to the SD card once and keeps them there.
// One small worker thread, so the UI never waits on the network.
class CoverCache {
public:
    using ReadyCallback = std::function<void(const std::string& localPath)>;
    using Downloader = std::function<bool(const std::string& url, const std::string& localPath)>;

    static CoverCache& instance();

    // Default directory is sdmc:/switch/MovieArchive/covers.
    void configure(const std::string& directory);

    // Path on the SD card when the cover is already there, else empty.
    std::string cachedPath(const std::string& url);

    // Queues a download when needed. The callback runs on the worker thread,
    // with an empty path when the download failed.
    void request(const std::string& url, ReadyCallback onReady);

    // Test hook: replace the network downloader.
    void setDownloader(Downloader downloader);

    void clear();
    size_t pending() const;

    // Called on exit: waits a moment for the worker, so it does not use the
    // network while the app shuts sockets down.
    void stop();

private:
    CoverCache() = default;
    ~CoverCache();

    void startWorker();
    void workerLoop();
    bool defaultDownload(const std::string& url, const std::string& localPath);

    mutable std::mutex mutex_;
    std::deque<std::string> queue_;
    std::map<std::string, std::vector<ReadyCallback>> waiters_;
    std::map<std::string, std::string> done_;
    std::set<std::string> queued_;
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stopping_{false};
    std::atomic<bool> starting_{false};
    std::atomic<bool> workerDone_{false};
    std::string directory_ = "sdmc:/switch/MovieArchive/covers";
    Downloader downloader_;
};

}  // namespace moviearchive
