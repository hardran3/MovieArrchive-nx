#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace moviearchive::nostr {

struct RelayOptions {
    std::string caBundlePath = "romfs:/cacert.pem";
    bool verifyTls = true;
    int ioTimeoutMs = 1000;
    // How long the TCP connect may take. A host that is gone can hold the system
    // call for a minute, and one such host must not hold the whole refresh.
    int connectTimeoutMs = 4000;
};

// One WebSocket connection to a Nostr relay (wss:// or ws://).
// Blocking on purpose: the UI feeds it from a worker thread.
class RelayClient {
public:
    struct Impl;

    using TextHandler = std::function<void(const std::string&)>;

    RelayClient();
    ~RelayClient();

    RelayClient(const RelayClient&) = delete;
    RelayClient& operator=(const RelayClient&) = delete;

    bool connect(const std::string& url, const RelayOptions& options = RelayOptions());
    bool sendText(const std::string& text);

    // Reads whatever arrived within `timeoutMs` and calls onText per text frame.
    // Returns false when the connection is dead.
    bool poll(int timeoutMs, const TextHandler& onText);

    void close();
    bool isConnected() const { return connected_; }
    const std::string& lastError() const { return lastError_; }
    const std::string& url() const { return url_; }

private:
    Impl* impl_ = nullptr;
    bool connected_ = false;
    std::string url_;
    std::string lastError_;
};

}  // namespace moviearchive::nostr
