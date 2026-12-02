/*
 * Tryvoha Alert - persistent user settings
 * SPDX-License-Identifier: MIT
 */

#include "settings.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace tryvoha {
namespace {

Settings g_settings;

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) {
        return {};
    }
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

bool parse_bool(const std::string& v, bool fallback) {
    if (v == "yes" || v == "true" || v == "1") return true;
    if (v == "no" || v == "false" || v == "0") return false;
    return fallback;
}

int sanitize_interval(int v) {
    if (v <= 30) return 30;
    if (v <= 60) return 60;
    return 120;
}

// Slugs are [a-z-] only; reject anything else so a hand-edited file cannot inject odd URLs.
std::string sanitize_slug(const std::string& v) {
    for (char c : v) {
        const bool ok = (c >= 'a' && c <= 'z') || c == '-';
        if (!ok) return {};
    }
    return v;
}

} // namespace

Settings& settings() {
    return g_settings;
}

std::string settings_path() {
#if USE_DESKTOP
    return "tryvoha-alert-settings.conf";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) {
        const std::filesystem::path root(xdg);
        if (!root.empty() && root.is_absolute()) {
            return (root / "tryvoha-alert" / "settings.conf").string();
        }
    }
    if (const char* home = std::getenv("HOME")) {
        const std::filesystem::path root(home);
        if (!root.empty() && root.is_absolute()) {
            return (root / ".config" / "tryvoha-alert" / "settings.conf").string();
        }
    }
    return "/tmp/tryvoha-alert-settings.conf";
#endif
}

void apply_timezone() {
    if (g_settings.tz_kyiv) {
        // POSIX rule string instead of a zoneinfo name: works even without tzdata on the device.
        setenv("TZ", "EET-2EEST,M3.5.0/3,M10.5.0/4", 1);
    } else {
        unsetenv("TZ");
    }
    tzset();
}

void load_settings() {
    Settings s;
    std::ifstream file(settings_path());
    std::string line;
    while (std::getline(file, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos || line[0] == '#' || line[0] == '[') {
            continue;
        }
        const std::string key = trim(line.substr(0, eq));
        const std::string val = trim(line.substr(eq + 1));
        if (key == "language") {
            s.lang = val == "en" ? Lang::En : Lang::Uk;
        } else if (key == "language_chosen") {
            s.lang_chosen = parse_bool(val, false);
        } else if (key == "interval") {
            s.interval_s = sanitize_interval(std::atoi(val.c_str()));
        } else if (key == "clock_24h") {
            s.clock_24h = parse_bool(val, true);
        } else if (key == "tz_kyiv") {
            s.tz_kyiv = parse_bool(val, true);
        } else if (key == "my_region") {
            s.my_region = sanitize_slug(val);
        }
    }
    g_settings = s;
    set_language(g_settings.lang);
    apply_timezone();
}

bool save_settings() {
    const std::filesystem::path path(settings_path());
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream file(path, std::ios::trunc);
    if (!file) {
        return false;
    }
    file << "[tryvoha]\n"
         << "language=" << (g_settings.lang == Lang::En ? "en" : "uk") << "\n"
         << "language_chosen=" << (g_settings.lang_chosen ? "yes" : "no") << "\n"
         << "interval=" << g_settings.interval_s << "\n"
         << "clock_24h=" << (g_settings.clock_24h ? "yes" : "no") << "\n"
         << "tz_kyiv=" << (g_settings.tz_kyiv ? "yes" : "no") << "\n"
         << "my_region=" << g_settings.my_region << "\n";
    return static_cast<bool>(file);
}

std::string format_clock(int64_t unix_time) {
    const std::time_t t = static_cast<std::time_t>(unix_time);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[16];
    if (g_settings.clock_24h) {
        std::snprintf(buf, sizeof(buf), "%02d:%02d", tm.tm_hour, tm.tm_min);
    } else {
        const int h12 = tm.tm_hour % 12 == 0 ? 12 : tm.tm_hour % 12;
        std::snprintf(buf, sizeof(buf), "%d:%02d %s", h12, tm.tm_min, tm.tm_hour < 12 ? "AM" : "PM");
    }
    return buf;
}

} // namespace tryvoha
