/*
 * Tryvoha Alert - minimal blocking HTTPS GET
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <string>

namespace tryvoha {

struct HttpResult {
    bool ok = false;      // transport succeeded AND status was 2xx
    int status = 0;
    std::string body;
    std::string error;    // short, human-readable, English (log/diagnostics only)
};

// Blocking GET. Must be called from a worker thread, never from the LVGL thread.
// Backend: libcurl when the build found it (TRYVOHA_HAVE_LIBCURL), otherwise the `curl` binary.
HttpResult http_get(const std::string& url, int timeout_s);

} // namespace tryvoha
