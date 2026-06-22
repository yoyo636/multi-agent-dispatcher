// Lightweight single-threaded HTTP server usable both for tests and for
// `--self-contained` demo mode where it mocks every HTTP-based agent
// (hermes / kimi_webbridge / ollama) so the demo runs without external services.
//
// Not production-grade; just enough to verify request wiring and to make
// the demo fully runnable out of the box.
//
// Usage:
//   MockHttpServer s;
//   s.start();                              // binds to 127.0.0.1:0 (auto-port)
//   s.add_rule({"POST", "/command", 200, "application/json", R"({"ok":true})"});
//   auto url = s.base_url() + "/command";
//   ... exercise dispatcher against url ...
//   s.stop();

#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace mad {

struct MockRule {
    std::string method;          ///< "GET" / "POST"
    std::string path;            ///< "/command"
    int         status = 200;    ///< response status
    std::string content_type = "application/json";
    std::string body;            ///< raw response body
};

struct MockRecord {
    std::string method;
    std::string path;
    std::string body;            ///< request body for POST
};

class MockHttpServer {
public:
    MockHttpServer();
    ~MockHttpServer();

    /// Bind to 127.0.0.1 on a random port and start accepting.
    /// Returns false on failure (port collision, etc.).
    bool start();

    /// Shut down the accept thread and close the listening socket.
    void stop();

    /// True between successful start() and stop().
    bool running() const { return running_.load(); }

    /// "http://127.0.0.1:<port>"
    std::string base_url() const;

    uint16_t port() const { return port_; }

    /// Declare a default rule used when no path-specific match exists.
    void set_default(const MockRule& r);

    /// Match exact (method, path); later rules override earlier ones.
    void add_rule(const MockRule& r);

    /// Recorded request log (thread-safe copy).
    std::vector<MockRecord> received() const;

private:
    void serve_loop();
    void handle_client(int client_fd);

    mutable std::mutex             mu_;
    std::vector<MockRule>          rules_;
    std::vector<MockRecord>        log_;
    MockRule                       default_rule_{"GET", "/", 404, "text/plain", "not found"};

    std::atomic<bool>              running_{false};
    std::thread                    thr_;
    int                            listen_fd_ = -1;
    uint16_t                       port_ = 0;
};

} // namespace mad