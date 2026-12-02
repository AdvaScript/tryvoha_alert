/*
 * Tryvoha Alert - background polling of the Tryvoha.online API
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

#include "map_data.h"

namespace tryvoha {

enum class Level : uint8_t { Calm = 0, Yellow = 1, Red = 2 };

struct RegionAlert {
    Level level = Level::Calm;      // alert on the whole oblast
    int64_t since = 0;              // unix time, 0 = unknown
    Level partial = Level::Calm;    // highest level among districts (only when level == Calm)
    int64_t partial_since = 0;
};

struct Snapshot {
    bool ever_ok = false;           // at least one successful /alerts response
    bool last_ok = false;           // the most recent attempt succeeded
    int64_t fetched = 0;            // unix time of the last successful response
    int active_total = 0;           // "active" counter reported by the API
    std::string error;
    std::array<RegionAlert, kRegionCount + 1> regions{};
};

struct Stats24h {
    bool ok = false;
    bool pending = false;
    int64_t fetched = 0;
    int d = -1, rd = -1, m = -1, a = -1, u = -1; // threats by type, -1 = unknown
    int alerts = -1;
    int minutes_total = -1;
};

// Pure parsers (no I/O), exposed for tests. They return false on malformed input.
bool parse_alerts_json(const std::string& body, Snapshot& out, std::string& error);
bool parse_stats_json(const std::string& body, Stats24h& out);

class DataService {
public:
    DataService();
    ~DataService();
    DataService(const DataService&) = delete;
    DataService& operator=(const DataService&) = delete;

    void start();
    void stop();

    void set_interval(int seconds);
    void refresh_now();
    void request_stats(int region_id); // 1..kRegionCount; cached for 60 s, fetched after a short debounce

    Snapshot snapshot() const;
    Stats24h stats(int region_id) const;
    uint32_t version() const { return version_.load(); } // bumped whenever the UI should redraw

    static std::string normalize_slug(const std::string& slug);
    static int region_id_for_slug(const std::string& slug);

    // For tests / desktop previews without network: injects data instead of polling.
    void inject_for_preview(const Snapshot& snap);
    void inject_stats_for_preview(int region_id, const Stats24h& stats);

private:
    void run();
    bool fetch_alerts();
    bool fetch_stats(int region_id);

    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::thread thread_;
    bool stop_ = false;
    bool preview_ = false;
    bool refresh_ = false;
    int interval_s_ = 30;
    int want_stats_ = 0;
    int64_t want_stats_at_ms_ = 0;

    Snapshot snap_;
    std::array<Stats24h, kRegionCount + 1> stats_{};
    std::atomic<uint32_t> version_{1};
};

} // namespace tryvoha
