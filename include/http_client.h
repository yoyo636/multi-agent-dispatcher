#pragma once

#include <string>
#include <memory>

namespace mad {

/**
 * @brief HTTP response with real status code captured from libcurl.
 */
struct HttpResponse {
    long status_code = 0;    ///< 0 means network/curl error (see error field)
    std::string body;
    std::string error;       ///< curl-level error message, empty on HTTP success
};

/**
 * @brief Thin libcurl wrapper. One instance per request thread is safest
 *        (CURLeasy handles are not thread-safe across simultaneous calls).
 */
class HttpClient {
public:
    HttpClient();
    ~HttpClient();

    // Set a request header (accumulated until reset).
    void set_header(const std::string& key, const std::string& value);

    // Clear all custom headers (Content-Type is re-added per call).
    void reset_headers();

    HttpResponse post(const std::string& url,
                      const std::string& body,
                      const std::string& content_type = "application/json");

    HttpResponse get(const std::string& url);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace mad