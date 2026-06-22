#include "mock_http_server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <sstream>

namespace mad {

MockHttpServer::MockHttpServer() = default;

MockHttpServer::~MockHttpServer() { stop(); }

bool MockHttpServer::start() {
    listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0) return false;

    int yes = 1;
    ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;  // ephemeral
    if (::bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }

    socklen_t alen = sizeof(addr);
    if (::getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&addr), &alen) < 0) {
        ::close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }
    port_ = ntohs(addr.sin_port);

    if (::listen(listen_fd_, 16) < 0) {
        ::close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }

    running_.store(true);
    thr_ = std::thread([this] { serve_loop(); });
    return true;
}

void MockHttpServer::stop() {
    if (!running_.exchange(false)) return;
    if (listen_fd_ >= 0) {
        ::shutdown(listen_fd_, SHUT_RDWR);
        ::close(listen_fd_);
        listen_fd_ = -1;
    }
    if (thr_.joinable()) thr_.join();
}

std::string MockHttpServer::base_url() const {
    std::ostringstream oss;
    oss << "http://127.0.0.1:" << port_;
    return oss.str();
}

void MockHttpServer::set_default(const MockRule& r) {
    std::lock_guard<std::mutex> g(mu_);
    default_rule_ = r;
}

void MockHttpServer::add_rule(const MockRule& r) {
    std::lock_guard<std::mutex> g(mu_);
    rules_.push_back(r);
}

std::vector<MockRecord> MockHttpServer::received() const {
    std::lock_guard<std::mutex> g(mu_);
    return log_;
}

namespace {

bool read_request(int fd, std::string& method, std::string& path,
                  std::unordered_map<std::string, std::string>& headers,
                  std::string& body) {
    std::string raw;
    char buf[4096];
    while (true) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) return false;
        raw.append(buf, buf + n);
        auto header_end = raw.find("\r\n\r\n");
        if (header_end != std::string::npos) {
            auto content_length_pos = raw.find("Content-Length:");
            size_t content_length = 0;
            if (content_length_pos != std::string::npos) {
                auto eol = raw.find("\r\n", content_length_pos);
                std::string cl = raw.substr(content_length_pos + 15,
                                            eol - content_length_pos - 15);
                content_length = std::stoul(cl);
            }
            size_t body_start = header_end + 4;
            if (raw.size() >= body_start + content_length) {
                body = raw.substr(body_start, content_length);
                raw.resize(header_end);
                break;
            }
        }
    }

    std::istringstream iss(raw);
    std::string line;
    if (!std::getline(iss, line)) return false;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::istringstream rl(line);
    rl >> method >> path;

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) break;
        auto colon = line.find(':');
        if (colon != std::string::npos) {
            std::string k = line.substr(0, colon);
            std::string v = line.substr(colon + 1);
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(0, 1);
            headers[k] = v;
        }
    }
    return true;
}

void send_response(int fd, int status, const std::string& content_type,
                   const std::string& body) {
    std::ostringstream status_line;
    status_line << "HTTP/1.1 " << status << " ";
    switch (status) {
        case 200: status_line << "OK"; break;
        case 400: status_line << "Bad Request"; break;
        case 404: status_line << "Not Found"; break;
        case 500: status_line << "Internal Server Error"; break;
        default:  status_line << "Status"; break;
    }
    status_line << "\r\n";

    std::ostringstream headers;
    headers << "Content-Type: " << content_type << "\r\n";
    headers << "Content-Length: " << body.size() << "\r\n";
    headers << "Connection: close\r\n\r\n";

    std::string response = status_line.str() + headers.str() + body;
    ::send(fd, response.data(), response.size(), 0);
}

} // namespace

void MockHttpServer::handle_client(int fd) {
    std::string method, path, body;
    std::unordered_map<std::string, std::string> headers;
    if (!read_request(fd, method, path, headers, body)) {
        ::close(fd);
        return;
    }

    {
        std::lock_guard<std::mutex> g(mu_);
        log_.push_back({method, path, body});
    }

    MockRule rule = default_rule_;
    {
        std::lock_guard<std::mutex> g(mu_);
        // Last matching rule wins.
        for (const auto& r : rules_) {
            if (r.method == method && r.path == path) rule = r;
        }
    }
    send_response(fd, rule.status, rule.content_type, rule.body);
    ::close(fd);
}

void MockHttpServer::serve_loop() {
    while (running_.load()) {
        sockaddr_in caddr{};
        socklen_t   clen = sizeof(caddr);
        int cfd = ::accept(listen_fd_, reinterpret_cast<sockaddr*>(&caddr), &clen);
        if (cfd < 0) {
            if (!running_.load()) return;
            continue;
        }
        handle_client(cfd);
    }
}

} // namespace mad