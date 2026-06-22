#include "http_client.h"
#include <curl/curl.h>

namespace mad {

struct HttpClient::Impl {
    CURL* curl = nullptr;
    struct curl_slist* headers = nullptr;   ///< caller-set headers
};

namespace {

size_t write_cb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* out = static_cast<std::string*>(userdata);
    out->append(ptr, size * nmemb);
    return size * nmemb;
}

} // namespace

HttpClient::HttpClient() : impl_(std::make_unique<Impl>()) {
    impl_->curl = curl_easy_init();
}

HttpClient::~HttpClient() {
    if (impl_->headers) {
        curl_slist_free_all(impl_->headers);
        impl_->headers = nullptr;
    }
    if (impl_->curl) {
        curl_easy_cleanup(impl_->curl);
        impl_->curl = nullptr;
    }
}

void HttpClient::set_header(const std::string& key, const std::string& value) {
    impl_->headers = curl_slist_append(impl_->headers, (key + ": " + value).c_str());
}

void HttpClient::reset_headers() {
    if (impl_->headers) {
        curl_slist_free_all(impl_->headers);
        impl_->headers = nullptr;
    }
}

HttpResponse HttpClient::post(const std::string& url,
                              const std::string& body,
                              const std::string& content_type) {
    HttpResponse resp;
    if (!impl_->curl) {
        resp.error = "curl not initialized";
        return resp;
    }

    // Fresh header chain per call: caller headers + Content-Type.
    struct curl_slist* hdrs = nullptr;
    if (impl_->headers) {
        for (auto* h = impl_->headers; h; h = h->next) {
            hdrs = curl_slist_append(hdrs, h->data);
        }
    }
    hdrs = curl_slist_append(hdrs, ("Content-Type: " + content_type).c_str());

    curl_easy_reset(impl_->curl);
    curl_easy_setopt(impl_->curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(impl_->curl, CURLOPT_POST, 1L);
    curl_easy_setopt(impl_->curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(impl_->curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    curl_easy_setopt(impl_->curl, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(impl_->curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(impl_->curl, CURLOPT_WRITEDATA, &resp.body);
    curl_easy_setopt(impl_->curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(impl_->curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(impl_->curl, CURLOPT_TIMEOUT, 30L);

    CURLcode rc = curl_easy_perform(impl_->curl);
    if (rc != CURLE_OK) {
        resp.error = curl_easy_strerror(rc);
        resp.status_code = 0;
    } else {
        long code = 0;
        curl_easy_getinfo(impl_->curl, CURLINFO_RESPONSE_CODE, &code);
        resp.status_code = code;
    }

    curl_slist_free_all(hdrs);
    return resp;
}

HttpResponse HttpClient::get(const std::string& url) {
    HttpResponse resp;
    if (!impl_->curl) {
        resp.error = "curl not initialized";
        return resp;
    }

    struct curl_slist* hdrs = nullptr;
    if (impl_->headers) {
        for (auto* h = impl_->headers; h; h = h->next) {
            hdrs = curl_slist_append(hdrs, h->data);
        }
    }

    curl_easy_reset(impl_->curl);
    curl_easy_setopt(impl_->curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(impl_->curl, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(impl_->curl, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(impl_->curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(impl_->curl, CURLOPT_WRITEDATA, &resp.body);
    curl_easy_setopt(impl_->curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(impl_->curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(impl_->curl, CURLOPT_TIMEOUT, 30L);

    CURLcode rc = curl_easy_perform(impl_->curl);
    if (rc != CURLE_OK) {
        resp.error = curl_easy_strerror(rc);
        resp.status_code = 0;
    } else {
        long code = 0;
        curl_easy_getinfo(impl_->curl, CURLINFO_RESPONSE_CODE, &code);
        resp.status_code = code;
    }

    curl_slist_free_all(hdrs);
    return resp;
}

} // namespace mad