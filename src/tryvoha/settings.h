/*
 * Tryvoha Alert - persistent user settings
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstdint>
#include <string>

#include "i18n.h"

namespace tryvoha {

struct Settings {
    Lang lang = Lang::Uk;
    bool lang_chosen = false;     // false until the first-run language screen was confirmed
    int interval_s = 30;          // API poll interval: 30 / 60 / 120
    bool clock_24h = true;
    bool tz_kyiv = true;          // true: Europe/Kyiv rules, false: system time zone
    std::string my_region;        // API slug without "-oblast", empty = not set
};

Settings& settings();

// Reads the config file (missing file is not an error) and applies language and time zone.
void load_settings();
bool save_settings();

// Applies Settings::tz_kyiv to the process time zone.
void apply_timezone();

std::string settings_path();

// "14:05" or "2:05 PM" depending on Settings::clock_24h, in the process time zone.
std::string format_clock(int64_t unix_time);

} // namespace tryvoha
