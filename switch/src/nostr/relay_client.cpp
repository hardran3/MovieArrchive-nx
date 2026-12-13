#include "nostr/relay_client.hpp"

#include "nostr/ws_handshake.hpp"

#include "core/log.hpp"

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/error.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <wslay/wslay.h>

#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <cstring>

namespace moviearchive::nostr {
namespace {

struct ParsedUrl {
    bool tls = true;
    std::string host;
    std::string port;
    std::string path;
};

// Our own code for "the wait ran out", so the caller can tell it from an error.
constexpr int kConnectTimeout = 1;

// mbedtls_net_connect waits for the system timeout, which can be a minute on a host
// that is gone. The socket goes non-blocking for the connect and the wait is ours:
// a relay that does not answer costs connectTimeoutMs and no more.
int connectWithTimeout(mbedtls_net_context& net, const char* host, const char* port, int timeoutMs)
{
    mbedtls_net_set_nonblock(&net);
    const int result = mbedtls_net_connect(&net, host, port, MBEDTLS_NET_PROTO_TCP);
    if (result == 0) {
        mbedtls_net_set_block(&net);
        return 0;
    }
    if (result != MBEDTLS_ERR_SSL_WANT_READ && result != MBEDTLS_ERR_SSL_WANT_WRITE)
        return result;

    fd_set writable;
    FD_ZERO(&writable);
    FD_SET(net.fd, &writable);
    struct timeval limit;
    limit.tv_sec = timeoutMs / 1000;
    limit.tv_usec = (timeoutMs % 1000) * 1000;
    const int ready = select(net.fd + 1, nullptr, &writable, nullptr, &limit);
    mbedtls_net_set_block(&net);

    if (ready == 0)
        return kConnectTimeout;
    if (ready < 0)
        return -1;

    // The socket may be writable because the connect failed: ask for the reason.
    int error = 0;
    socklen_t length = sizeof(error);
    if (getsockopt(net.fd, SOL_SOCKET, SO_ERROR, &error, &length) != 0 || error != 0)
        return -1;
    return 0;
}

bool parseUrl(const std::string& url, ParsedUrl& out)
{
    std::string rest;
    if (url.rfind("wss://", 0) == 0) {
        rest = url.substr(6);
        out.tls = true;
        out.port = "443";
    } else if (url.rfind("ws://", 0) == 0) {
        rest = url.substr(5);
        out.tls = false;
        out.port = "80";
    } else {
        return false;
    }

    const size_t slash = rest.find('/');
    const std::string hostPort = slash == std::string::npos ? rest : rest.substr(0, slash);
    out.path = slash == std::string::npos ? "/" : rest.substr(slash);

    const size_t colon = hostPort.rfind(':');
    if (colon != std::string::npos) {
        out.host = hostPort.substr(0, colon);
        out.port = hostPort.substr(colon + 1);
    } else {
        out.host = hostPort;
    }
    return !out.host.empty();
}

}  // namespace

struct RelayClient::Impl {
    RelayClient* owner = nullptr;

    mbedtls_net_context net{};
    mbedtls_ssl_context ssl{};
    mbedtls_ssl_config conf{};
    mbedtls_entropy_context entropy{};
    mbedtls_ctr_drbg_context drbg{};
    mbedtls_x509_crt ca{};

    bool tls = false;
    bool sslReady = false;
    bool caLoaded = false;

    wslay_event_context_ptr ws = nullptr;
    // Set when wslay reported a fatal error. The manual forbids another call of
    // wslay_event_recv() after that until the connection is closed.
    bool wsBroken = false;
    TextHandler onText;

    std::string host;
    uint32_t readTimeoutMs = 1000;

    int readSome(uint8_t* buffer, size_t length)
    {
        int result = tls ? mbedtls_ssl_read(&ssl, buffer, length)
                         : mbedtls_net_recv_timeout(&net, buffer, length, readTimeoutMs);
        return result;
    }

    bool writeAll(const uint8_t* data, size_t length)
    {
        size_t sent = 0;
        while (sent < length) {
            int result = tls ? mbedtls_ssl_write(&ssl, data + sent, length - sent)
                             : mbedtls_net_send(&net, data + sent, length - sent);
            if (result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE)
                continue;
            if (result <= 0)
                return false;
            sent += static_cast<size_t>(result);
        }
        return true;
    }
};

namespace {

ssize_t wslayRecv(wslay_event_context_ptr ctx, uint8_t* buffer, size_t length, int, void* user)
{
    auto* impl = static_cast<RelayClient::Impl*>(user);
    const int result = impl->readSome(buffer, length);
    if (result > 0)
        return result;

    // The documented form (wslay tutorial and wslay_event_recv(3)): return -1 and
    // name the reason with wslay_event_set_error(). A different number here is not
    // "no data": wslay takes it as a fatal callback failure, queues a close frame
    // and turns reading off for this socket for good.
    if (result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE
        || result == MBEDTLS_ERR_SSL_TIMEOUT) {
        wslay_event_set_error(ctx, WSLAY_ERR_WOULDBLOCK);
        return -1;
    }

    // 0 is end of file and MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY is a polite goodbye:
    // the relay hung up. That is a failure, and the socket must not be read again.
    wslay_event_set_error(ctx, WSLAY_ERR_CALLBACK_FAILURE);
    return -1;
}

ssize_t wslaySend(wslay_event_context_ptr, const uint8_t* data, size_t length, int, void* user)
{
    auto* impl = static_cast<RelayClient::Impl*>(user);
    if (!impl->writeAll(data, length))
        return WSLAY_ERR_CALLBACK_FAILURE;
    return static_cast<ssize_t>(length);
}

int wslayGenMask(wslay_event_context_ptr, uint8_t* buffer, size_t length, void* user)
{
    auto* impl = static_cast<RelayClient::Impl*>(user);
    return mbedtls_ctr_drbg_random(&impl->drbg, buffer, length) == 0 ? 0 : -1;
}

void wslayOnMessage(wslay_event_context_ptr, const wslay_event_on_msg_recv_arg* arg, void* user)
{
    auto* impl = static_cast<RelayClient::Impl*>(user);
    if (arg->opcode != WSLAY_TEXT_FRAME || impl->onText == nullptr)
        return;
    impl->onText(std::string(reinterpret_cast<const char*>(arg->msg), arg->msg_length));
}

bool isFatal(int result)
{
    return result < 0 && result != MBEDTLS_ERR_SSL_WANT_READ && result != MBEDTLS_ERR_SSL_WANT_WRITE
        && result != MBEDTLS_ERR_SSL_TIMEOUT;
}

}  // namespace

RelayClient::RelayClient()
    : impl_(new Impl())
{
    impl_->owner = this;
}

RelayClient::~RelayClient()
{
    close();
    delete impl_;
}

bool RelayClient::connect(const std::string& url, const RelayOptions& options)
{
    close();

    ParsedUrl parsed;
    if (!parseUrl(url, parsed)) {
        lastError_ = "relay url must start with wss:// or ws://";
        return false;
    }

    url_ = url;
    impl_->tls = parsed.tls;
    impl_->host = parsed.host;

    mbedtls_net_init(&impl_->net);
    mbedtls_ssl_init(&impl_->ssl);
    mbedtls_ssl_config_init(&impl_->conf);
    mbedtls_entropy_init(&impl_->entropy);
    mbedtls_ctr_drbg_init(&impl_->drbg);
    mbedtls_x509_crt_init(&impl_->ca);

    MA_STEP("relay: tcp connect");
    const int connectResult = connectWithTimeout(impl_->net, parsed.host.c_str(), parsed.port.c_str(),
        options.connectTimeoutMs);
    if (connectResult != 0) {
        if (connectResult == kConnectTimeout) {
            MA_LOG("relay: connect timeout after %d ms host=%s", options.connectTimeoutMs,
                parsed.host.c_str());
            lastError_ = "the relay did not answer within " + std::to_string(options.connectTimeoutMs) + " ms";
        } else {
            char reason[128] = {0};
            mbedtls_strerror(connectResult, reason, sizeof(reason));
            MA_LOG("relay: connect failed code=%d (%s) host=%s errno=%d", connectResult, reason,
                parsed.host.c_str(), errno);
            lastError_ = "cannot open TCP connection to " + parsed.host + ":" + parsed.port;
        }
        close();
        return false;
    }

    if (impl_->tls) {
        static const char* kPersonalization = "moviearchive-relay";
        if (mbedtls_ctr_drbg_seed(&impl_->drbg, mbedtls_entropy_func, &impl_->entropy,
                reinterpret_cast<const unsigned char*>(kPersonalization), std::strlen(kPersonalization))
            != 0) {
            lastError_ = "random generator failed to start";
            close();
            return false;
        }

        if (mbedtls_ssl_config_defaults(&impl_->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                MBEDTLS_SSL_PRESET_DEFAULT)
            != 0) {
            lastError_ = "TLS config failed";
            close();
            return false;
        }

        mbedtls_ssl_conf_rng(&impl_->conf, mbedtls_ctr_drbg_random, &impl_->drbg);
        mbedtls_ssl_conf_read_timeout(&impl_->conf, options.ioTimeoutMs);
        mbedtls_ssl_conf_min_version(&impl_->conf, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);

        if (!options.caBundlePath.empty()) {
            impl_->caLoaded = mbedtls_x509_crt_parse_file(&impl_->ca, options.caBundlePath.c_str()) == 0;
            if (impl_->caLoaded)
                mbedtls_ssl_conf_ca_chain(&impl_->conf, &impl_->ca, nullptr);
        }
        mbedtls_ssl_conf_authmode(&impl_->conf,
            options.verifyTls && impl_->caLoaded ? MBEDTLS_SSL_VERIFY_REQUIRED : MBEDTLS_SSL_VERIFY_NONE);

        if (mbedtls_ssl_setup(&impl_->ssl, &impl_->conf) != 0) {
            lastError_ = "TLS setup failed";
            close();
            return false;
        }
        impl_->sslReady = true;
        mbedtls_ssl_set_hostname(&impl_->ssl, parsed.host.c_str());
        mbedtls_ssl_set_bio(&impl_->ssl, &impl_->net, mbedtls_net_send, mbedtls_net_recv,
            mbedtls_net_recv_timeout);

        MA_STEP("relay: tls handshake");
        int result = 0;
        for (int attempt = 0; attempt < 200; attempt++) {
            result = mbedtls_ssl_handshake(&impl_->ssl);
            if (result == 0)
                break;
            if (result != MBEDTLS_ERR_SSL_WANT_READ && result != MBEDTLS_ERR_SSL_WANT_WRITE
                && result != MBEDTLS_ERR_SSL_TIMEOUT) {
                char reason[128] = {0};
                mbedtls_strerror(result, reason, sizeof(reason));
                MA_LOG("relay: tls failed code=%d (%s) host=%s", result, reason, parsed.host.c_str());
                lastError_ = "TLS handshake failed";
                close();
                return false;
            }
        }
        if (result != 0) {
            lastError_ = "TLS handshake timed out";
            close();
            return false;
        }
    }

    // WebSocket opening handshake, RFC 6455 section 4.1.
    uint8_t keyBytes[16] = {0};
    if (impl_->tls) {
        if (mbedtls_ctr_drbg_random(&impl_->drbg, keyBytes, sizeof(keyBytes)) != 0) {
            lastError_ = "cannot create the WebSocket key";
            close();
            return false;
        }
    } else {
        for (size_t i = 0; i < sizeof(keyBytes); i++)
            keyBytes[i] = static_cast<uint8_t>(i * 17 + 3);
    }

    std::string hostHeader = parsed.host;
    if ((parsed.tls && parsed.port != "443") || (!parsed.tls && parsed.port != "80"))
        hostHeader += ":" + parsed.port;

    const std::string request = buildHandshakeRequest(hostHeader, parsed.path, webSocketKeyFromBytes(keyBytes, sizeof(keyBytes)));
    if (!impl_->writeAll(reinterpret_cast<const uint8_t*>(request.data()), request.size())) {
        lastError_ = "cannot send the WebSocket handshake";
        close();
        return false;
    }

    std::string response;
    for (int i = 0; i < 8192; i++) {
        if (response.size() >= 4 && response.compare(response.size() - 4, 4, "\r\n\r\n") == 0)
            break;
        uint8_t byte = 0;
        const int result = impl_->readSome(&byte, 1);
        if (result <= 0) {
            lastError_ = "relay closed the connection during the handshake";
            close();
            return false;
        }
        response.push_back(static_cast<char>(byte));
    }

    std::string handshakeError;
    if (!parseHandshakeResponse(response, handshakeError)) {
        lastError_ = handshakeError;
        close();
        return false;
    }

    wslay_event_callbacks callbacks;
    std::memset(&callbacks, 0, sizeof(callbacks));
    callbacks.recv_callback = wslayRecv;
    callbacks.send_callback = wslaySend;
    callbacks.genmask_callback = wslayGenMask;
    callbacks.on_msg_recv_callback = wslayOnMessage;

    impl_->wsBroken = false;
    if (wslay_event_context_client_init(&impl_->ws, &callbacks, impl_) != 0) {
        lastError_ = "cannot start the WebSocket framing";
        impl_->ws = nullptr;
        close();
        return false;
    }

    connected_ = true;
    lastError_.clear();
    return true;
}

bool RelayClient::sendText(const std::string& text)
{
    if (!connected_ || impl_->ws == nullptr)
        return false;

    wslay_event_msg message{};
    message.opcode = WSLAY_TEXT_FRAME;
    message.msg = reinterpret_cast<const uint8_t*>(text.data());
    message.msg_length = text.size();

    if (wslay_event_queue_msg(impl_->ws, &message) != 0) {
        lastError_ = "cannot queue the message";
        return false;
    }
    if (wslay_event_send(impl_->ws) != 0) {
        lastError_ = "cannot send the message";
        connected_ = false;
        return false;
    }
    return true;
}

bool RelayClient::poll(int timeoutMs, const TextHandler& onText)
{
    if (!connected_ || impl_->ws == nullptr || impl_->wsBroken)
        return false;

    if (impl_->tls && impl_->sslReady)
        mbedtls_ssl_conf_read_timeout(&impl_->conf, timeoutMs);
    impl_->readTimeoutMs = static_cast<uint32_t>(timeoutMs <= 0 ? 1 : timeoutMs);

    impl_->onText = onText;

    const int result = wslay_event_recv(impl_->ws);
    impl_->onText = nullptr;

    // Flush what wslay queued, a pong or a request, on every poll. A frame left in
    // the queue is a message the relay never sees.
    wslay_event_send(impl_->ws);

    if (result == 0 || result == WSLAY_ERR_WOULDBLOCK)
        return true;

    // A fatal error from wslay: the socket may not be read again. The owner drops
    // it and the destructor closes it.
    lastError_ = "relay connection lost";
    impl_->wsBroken = true;
    connected_ = false;
    return false;
}

void RelayClient::close()
{
    if (impl_ == nullptr)
        return;

    if (impl_->ws != nullptr) {
        wslay_event_queue_close(impl_->ws, WSLAY_CODE_NORMAL_CLOSURE, nullptr, 0);
        wslay_event_send(impl_->ws);
        wslay_event_context_free(impl_->ws);
        impl_->ws = nullptr;
    }
    if (impl_->sslReady) {
        mbedtls_ssl_close_notify(&impl_->ssl);
        mbedtls_ssl_free(&impl_->ssl);
        impl_->sslReady = false;
    }
    if (impl_->tls) {
        mbedtls_x509_crt_free(&impl_->ca);
        mbedtls_ssl_config_free(&impl_->conf);
        mbedtls_ctr_drbg_free(&impl_->drbg);
        mbedtls_entropy_free(&impl_->entropy);
    }
    mbedtls_net_free(&impl_->net);
    impl_->caLoaded = false;
    connected_ = false;
}

}  // namespace moviearchive::nostr
