/*
 * Tryvoha Alert - minimal blocking HTTPS GET
 * SPDX-License-Identifier: MIT
 */

#include "http.h"

#include <cstdio>
#include <cstdlib>

#if defined(TRYVOHA_HAVE_LIBCURL)
#include <curl/curl.h>
#endif

namespace tryvoha {
namespace {

constexpr size_t kMaxBody = 2 * 1024 * 1024; // the API answers are a few tens of KB at most
constexpr const char* kUserAgent = "TryvohaAlert/0.1 (CardputerZero)";

#if defined(TRYVOHA_HAVE_LIBCURL)

size_t on_data(char* ptr, size_t size, size_t nmemb, void* user) {
    auto* body = static_cast<std::string*>(user);
    const size_t n = size * nmemb;
    if (body->size() + n > kMaxBody) {
        return 0; // abort the transfer
    }
    body->append(ptr, n);
    return n;
}

HttpResult do_get(const std::string& url, int timeout_s) {
    HttpResult r;
    static bool curl_ready = (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);
    if (!curl_ready) {
        r.error = "curl init failed";
        return r;
    }
    CURL* c = curl_easy_init();
    if (!c) {
        r.error = "curl_easy_init failed";
        return r;
    }
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &r.body);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, static_cast<long>(timeout_s));
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, static_cast<long>(timeout_s));
    curl_easy_setopt(c, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    const CURLcode rc = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(c);
    r.status = static_cast<int>(status);
    if (rc != CURLE_OK) {
        r.error = curl_easy_strerror(rc);
        r.body.clear();
        return r;
    }
    r.ok = status >= 200 && status < 300;
    if (!r.ok) {
        r.error = "HTTP " + std::to_string(status);
    }
    return r;
}

#else // curl binary fallback

bool url_is_safe(const std::string& url) {
    if (url.rfind("https://", 0) != 0) return false;
    for (char c : url) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == ':' || c == '/' || c == '.' || c == '_' || c == '-' || c == '?' || c == '=' || c == '&';
        if (!ok) return false;
    }
    return true;
}

HttpResult do_get(const std::string& url, int timeout_s) {
    HttpResult r;
    if (!url_is_safe(url)) {
        r.error = "unsafe url";
        return r;
    }
    // The URL is restricted to a conservative character set above, so single-quoting is sufficient.
    const std::string cmd = "curl -sS -L --max-redirs 3 --proto =https --max-time " + std::to_string(timeout_s) +
                            " -A '" + kUserAgent + "' -w '\\n%{http_code}' '" + url + "' 2>&1";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        r.error = "cannot run curl";
        return r;
    }
    std::string out;
    char buf[4096];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), pipe)) > 0) {
        if (out.size() + n > kMaxBody) break;
        out.append(buf, n);
    }
    pclose(pipe);
    const auto nl = out.find_last_of('\n');
    int status = 0;
    if (nl != std::string::npos) {
        status = std::atoi(out.c_str() + nl + 1);
        out.resize(nl);
    }
    r.status = status;
    if (status >= 200 && status < 300) {
        r.ok = true;
        r.body = std::move(out);
    } else {
        r.error = status ? "HTTP " + std::to_string(status) : "network error";
    }
    return r;
}

#endif

} // namespace

HttpResult http_get(const std::string& url, int timeout_s) {
    return do_get(url, timeout_s);
}

} // namespace tryvoha
