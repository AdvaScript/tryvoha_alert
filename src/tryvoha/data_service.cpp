/*
 * Tryvoha Alert - background polling of the Tryvoha.online API
 * SPDX-License-Identifier: MIT
 *
 * API: https://tryvoha.online/api  (free, no key; please keep polling >= 30 s, credit Tryvoha.online)
 */

#include "data_service.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>

#include "http.h"
#include "json.h"

namespace tryvoha {
namespace {

constexpr const char* kBaseUrl = "https://tryvoha.online/api/v1";
constexpr int kHttpTimeoutS = 10;
constexpr int kRetryAfterErrorS = 15;
constexpr int kStatsTtlS = 60;
constexpr int kStatsDebounceMs = 350;

int64_t steady_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

Level parse_level(const std::string& s) {
    if (s == "red") return Level::Red;
    if (s == "yellow") return Level::Yellow;
    return Level::Calm;
}

std::string strip_city_prefix(const std::string& name) {
    return name.rfind("м. ", 0) == 0 ? name.substr(std::strlen("м. ")) : name;
}

} // namespace

DataService::DataService() = default;

DataService::~DataService() {
    stop();
}

std::string DataService::normalize_slug(const std::string& slug) {
    static const std::string kSuffix = "-oblast";
    if (slug.size() > kSuffix.size() && slug.compare(slug.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0) {
        return slug.substr(0, slug.size() - kSuffix.size());
    }
    return slug;
}

int DataService::region_id_for_slug(const std::string& slug) {
    const std::string norm = normalize_slug(slug);
    for (int id = 1; id <= kRegionCount; ++id) {
        if (kRegions[id].slug[0] != '\0' && norm == kRegions[id].slug) {
            return id;
        }
    }
    return 0;
}

void DataService::start() {
    std::lock_guard<std::mutex> lk(mu_);
    if (thread_.joinable() || preview_) return;
    stop_ = false;
    thread_ = std::thread([this] { run(); });
}

void DataService::stop() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void DataService::set_interval(int seconds) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        interval_s_ = std::clamp(seconds, 30, 600); // the API caches for 30-60 s, polling faster is pointless
    }
    cv_.notify_all();
}

void DataService::refresh_now() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        refresh_ = true;
    }
    cv_.notify_all();
}

void DataService::request_stats(int region_id) {
    if (region_id < 1 || region_id > kRegionCount || kRegions[region_id].slug[0] == '\0') return;
    {
        std::lock_guard<std::mutex> lk(mu_);
        const auto& st = stats_[region_id];
        const bool fresh = st.ok && (std::time(nullptr) - st.fetched) < kStatsTtlS;
        if (fresh) return;
        want_stats_ = region_id;
        want_stats_at_ms_ = steady_ms();
    }
    cv_.notify_all();
}

Snapshot DataService::snapshot() const {
    std::lock_guard<std::mutex> lk(mu_);
    return snap_;
}

Stats24h DataService::stats(int region_id) const {
    if (region_id < 1 || region_id > kRegionCount) return {};
    std::lock_guard<std::mutex> lk(mu_);
    return stats_[region_id];
}

void DataService::inject_for_preview(const Snapshot& snap) {
    std::lock_guard<std::mutex> lk(mu_);
    preview_ = true;
    snap_ = snap;
    ++version_;
}

void DataService::inject_stats_for_preview(int region_id, const Stats24h& stats) {
    if (region_id < 1 || region_id > kRegionCount) return;
    std::lock_guard<std::mutex> lk(mu_);
    stats_[region_id] = stats;
    ++version_;
}

bool parse_alerts_json(const std::string& body, Snapshot& next, std::string& error) {
    Json doc;
    if (!parse_json(body, doc) || !doc.is_object()) {
        error = "bad response";
        return false;
    }
    const Json* list = doc.get("alerts");
    if (!list || !list->is_array()) {
        error = "bad response";
        return false;
    }
    next.active_total = static_cast<int>(doc.num("active", 0));
    for (const Json& item : list->items) {
        if (!item.is_object()) continue;
        const Level level = parse_level(item.str("level"));
        if (level == Level::Calm) continue;
        const int64_t since = parse_iso8601_utc(item.str("started_at"));
        const std::string type = item.str("type");
        const std::string oblast_slug = item.str("oblast_slug");
        const bool is_district = type == "district" || (!oblast_slug.empty() && type != "state");

        int id = DataService::region_id_for_slug(is_district ? oblast_slug : item.str("slug"));
        if (id == 0 && !is_district) {
            // Fallback: match by Ukrainian name in case the slug scheme differs from the page URLs.
            const std::string uk = strip_city_prefix(item.str("name_uk"));
            for (int i = 1; i <= kRegionCount; ++i) {
                if (kRegions[i].slug[0] != '\0' && uk == strip_city_prefix(kRegions[i].name_uk)) {
                    id = i;
                    break;
                }
            }
        }
        if (id == 0) continue;
        RegionAlert& ra = next.regions[static_cast<size_t>(id)];
        if (is_district) {
            if (level > ra.partial) {
                ra.partial = level;
                ra.partial_since = since;
            } else if (level == ra.partial && since && (ra.partial_since == 0 || since < ra.partial_since)) {
                ra.partial_since = since;
            }
        } else if (level >= ra.level) {
            ra.level = level;
            ra.since = since;
        }
    }
    return true;
}

bool parse_stats_json(const std::string& body, Stats24h& st) {
    Json doc;
    if (!parse_json(body, doc) || !doc.is_object()) return false;
    st.ok = true;
    st.fetched = std::time(nullptr);
    // Only threat types that occurred are present in the object; absent means zero.
    const Json* th = doc.get("threats");
    auto count = [&](const char* k) { return th && th->is_object() ? static_cast<int>(th->num(k, 0)) : 0; };
    st.d = count("d");
    st.rd = count("rd");
    st.m = count("m");
    st.a = count("a");
    st.u = count("u");
    if (const Json* al = doc.get("alerts"); al && al->is_object()) {
        st.alerts = static_cast<int>(al->num("count", -1));
        st.minutes_total = static_cast<int>(al->num("minutes_total", -1));
    }
    return true;
}

bool DataService::fetch_alerts() {
    const HttpResult res = http_get(std::string(kBaseUrl) + "/alerts", kHttpTimeoutS);
    std::string error;
    Snapshot next;
    bool ok = false;
    if (!res.ok) {
        error = res.error.empty() ? "request failed" : res.error;
    } else {
        ok = parse_alerts_json(res.body, next, error);
    }

    std::lock_guard<std::mutex> lk(mu_);
    if (ok) {
        next.ever_ok = true;
        next.last_ok = true;
        next.fetched = std::time(nullptr);
        snap_ = std::move(next);
    } else {
        snap_.last_ok = false;
        snap_.error = error;
    }
    ++version_;
    return ok;
}

bool DataService::fetch_stats(int region_id) {
    const std::string url = std::string(kBaseUrl) + "/stats/" + kRegions[region_id].slug + "?period=24h";
    const HttpResult res = http_get(url, kHttpTimeoutS);
    Stats24h st;
    if (res.ok) parse_stats_json(res.body, st);
    std::lock_guard<std::mutex> lk(mu_);
    if (st.ok) {
        stats_[region_id] = st;
    } else {
        stats_[region_id].pending = false;
    }
    ++version_;
    return st.ok;
}

void DataService::run() {
    using namespace std::chrono;
    auto next_poll = steady_clock::now();
    std::unique_lock<std::mutex> lk(mu_);
    while (!stop_) {
        const auto now = steady_clock::now();
        const bool do_alerts = refresh_ || now >= next_poll;
        int stats_id = 0;
        auto wake = next_poll;
        if (want_stats_) {
            const auto due = steady_clock::time_point(milliseconds(want_stats_at_ms_ + kStatsDebounceMs));
            if (now >= due) {
                stats_id = want_stats_;
                want_stats_ = 0;
                stats_[stats_id].pending = true;
            } else if (due < wake) {
                wake = due;
            }
        }
        if (!do_alerts && !stats_id) {
            cv_.wait_until(lk, wake);
            continue;
        }
        refresh_ = false;
        lk.unlock();
        bool ok = true;
        if (do_alerts) ok = fetch_alerts();
        if (stats_id) fetch_stats(stats_id);
        lk.lock();
        if (do_alerts) {
            next_poll = steady_clock::now() + seconds(ok ? interval_s_ : std::min(interval_s_, kRetryAfterErrorS));
        }
    }
}

} // namespace tryvoha
