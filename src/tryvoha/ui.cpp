/*
 * Tryvoha Alert - user interface (map, region panel, list, settings, about)
 * SPDX-License-Identifier: MIT
 */

#include "ui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "bindings.h"
#include "i18n.h"
#include "map_data.h"
#include "settings.h"
#include "theme.h"

namespace tryvoha {
namespace {

constexpr int kContentY = view::kTitleBarHeight;
constexpr int kContentH = view::kScreenHeight - view::kTitleBarHeight - view::kNavBarHeight; // 110
constexpr int kMapX = 2;
constexpr int kMapY = 1;
constexpr int kPanelX = 166;
constexpr int kPanelW = 152;
constexpr int kHintCenters[5] = {49, 105, 161, 217, 273}; // vendor-recommended key slots (keys 4..8)
constexpr int kIntervals[3] = {30, 60, 120};

constexpr uint32_t kYellow = 0xF2C200;
constexpr uint32_t kRed = 0xD62828;

lv_color_t hex(uint32_t v) {
    return lv_color_hex(v);
}

uint16_t rgb565(lv_color_t c) {
    return static_cast<uint16_t>(((c.red & 0xF8) << 8) | ((c.green & 0xFC) << 3) | (c.blue >> 3));
}

uint32_t level_color(Level l) {
    return l == Level::Red ? kRed : kYellow;
}

std::string format_duration(int64_t seconds) {
    if (seconds < 0) seconds = 0;
    const int64_t minutes = seconds / 60;
    char buf[48];
    if (minutes < 60) {
        std::snprintf(buf, sizeof(buf), "%d %s", static_cast<int>(minutes), tr(S::Min));
    } else {
        std::snprintf(buf, sizeof(buf), "%d %s %02d %s", static_cast<int>(minutes / 60), tr(S::HourMin),
                      static_cast<int>(minutes % 60), tr(S::Min));
    }
    return buf;
}

enum class Key { None, Up, Down, Left, Right, Enter, Esc, N4, N5, N6, N7, N8 };

Key classify(uint32_t key) {
    switch (key) {
        case LV_KEY_UP: case 'f': case 'F': return Key::Up;
        case LV_KEY_DOWN: case 'x': case 'X': return Key::Down;
        case LV_KEY_LEFT: case 'z': case 'Z': return Key::Left;
        case LV_KEY_RIGHT: case 'c': case 'C': return Key::Right;
        case LV_KEY_ENTER: case '\r': return Key::Enter;
        case LV_KEY_ESC: return Key::Esc;
        case '4': return Key::N4;
        case '5': return Key::N5;
        case '6': return Key::N6;
        case '7': return Key::N7;
        case '8': return Key::N8;
        default: return Key::None;
    }
}

void make_image_dsc(lv_image_dsc_t& d, const uint8_t* data, int w, int h) {
    std::memset(&d, 0, sizeof(d));
    d.header.magic = LV_IMAGE_HEADER_MAGIC;
    d.header.cf = LV_COLOR_FORMAT_ARGB8888;
    d.header.w = static_cast<uint32_t>(w);
    d.header.h = static_cast<uint32_t>(h);
    d.header.stride = static_cast<uint32_t>(w * 4);
    d.data_size = static_cast<uint32_t>(w * h * 4);
    d.data = data;
}

lv_obj_t* plain(lv_obj_t* parent, int x, int y, int w, int h) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t color) {
    lv_obj_t* l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    return l;
}

} // namespace

TryvohaUi::TryvohaUi(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, DataService& data)
    : vm_(view_model), assets_(assets), data_(data) {
    make_image_dsc(dsc_shahed_, kIcon_shahed, kIconW, kIconH);
    make_image_dsc(dsc_recon_s_, kIcon_recon_s, kSmallIconW, kSmallIconH);
    make_image_dsc(dsc_missile_s_, kIcon_missile_s, kSmallIconW, kSmallIconH);
}

TryvohaUi::~TryvohaUi() {
    if (theme_observer_) lv_observer_remove(theme_observer_);
    if (tick_timer_) lv_timer_delete(tick_timer_);
    toast_.reset();
    title_bar_.reset();
    if (root_ && lv_obj_is_valid(root_)) lv_obj_delete(root_);
    if (map_buf_) lv_draw_buf_destroy(map_buf_);
}

lv_font_t* TryvohaUi::font(int size) {
    lv_font_t* f = assets_.load_standard_font(static_cast<uint32_t>(size), app::StandardFontWeight::Regular);
    if (f) return f;
    return const_cast<lv_font_t*>(size >= 14 ? &lv_font_montserrat_14 : &lv_font_montserrat_12);
}

int TryvohaUi::my_region_id() const {
    const std::string& slug = settings().my_region;
    if (slug.empty()) return 0;
    for (int id = 1; id <= kRegionCount; ++id) {
        if (slug == kRegions[id].slug) return id;
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------
// structure
// ---------------------------------------------------------------------------------------------

void TryvohaUi::start() {
    build_root();
    const int mine = my_region_id();
    sel_id_ = mine ? mine : 13 /* placeholder, fixed below */;
    // default selection: Kyiv city when nothing is stored
    if (!mine) {
        for (int id = 1; id <= kRegionCount; ++id) {
            if (std::strcmp(kRegions[id].slug, "kyiv") == 0) sel_id_ = id;
        }
    }
    lang_sel_ = settings().lang == Lang::En ? 1 : 0;
    last_version_ = data_.version();
    tick_timer_ = lv_timer_create(tick_cb, 500, this);
    theme_observer_ = lv_subject_add_observer(vm_.dark_mode_subject(), theme_cb, this);
    ready_ = true;
    show_page(settings().lang_chosen ? Page::Main : Page::Language);
    lv_screen_load(root_);
}

void TryvohaUi::build_root() {
    root_ = lv_obj_create(nullptr);
    lv_obj_remove_style_all(root_);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(root_, view::kScreenWidth, view::kScreenHeight);
    reactive::bind_theme(root_, vm_.dark_mode_subject(), reactive::ThemeRole::Screen);

    title_bar_ = std::make_unique<view::widgets::TitleBar>(root_, vm_, assets_);
    title_bar_->build();

    content_ = plain(root_, 0, kContentY, view::kScreenWidth, kContentH);
    reactive::bind_theme(content_, vm_.dark_mode_subject(), reactive::ThemeRole::Surface);

    hint_bar_ = plain(root_, 0, view::kScreenHeight - view::kNavBarHeight, view::kScreenWidth, view::kNavBarHeight);
    reactive::bind_theme(hint_bar_, vm_.dark_mode_subject(), reactive::ThemeRole::Bar);

    toast_ = std::make_unique<view::widgets::Toast>(lv_layer_top(), vm_, assets_);
    toast_->build();
}

void TryvohaUi::clear_content() {
    lv_obj_clean(content_);
    if (map_buf_) {
        lv_draw_buf_destroy(map_buf_);
        map_buf_ = nullptr;
    }
    map_canvas_ = name_label_ = chip_ = chip_label_ = shahed_img_ = recon_img_ = missile_img_ = nullptr;
    d_label_ = rd_label_ = m_label_ = unit_label_ = foot_label_ = nullptr;
    list_rows_.clear();
    setting_rows_ = {};
    lang_boxes_ = {};
}

void TryvohaUi::set_title(const std::string& text) {
    lv_subject_copy_string(vm_.title_subject(), text.c_str());
}

void TryvohaUi::set_hints(const std::vector<Hint>& hints) {
    lv_obj_clean(hint_bar_);
    const auto pal = view::palette(vm_.is_dark_mode());
    for (size_t i = 0; i < hints.size() && i < 5; ++i) {
        lv_obj_t* slot = plain(hint_bar_, kHintCenters[i] - 28, 0, 56, view::kNavBarHeight);
        lv_obj_t* icon = label(slot, hints[i].symbol, &lv_font_montserrat_14, pal.primary);
        lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 2);
        lv_obj_t* text = label(slot, hints[i].text, font(11), pal.text);
        lv_obj_set_width(text, 56);
        lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(text, LV_LABEL_LONG_CLIP);
        lv_obj_align(text, LV_ALIGN_BOTTOM_MID, 0, -1);
    }
}

void TryvohaUi::show_page(Page page) {
    page_ = page;
    clear_content();
    switch (page) {
        case Page::Language: build_language(); break;
        case Page::Main: build_main(); break;
        case Page::List: build_list(); break;
        case Page::Settings: build_settings(); break;
        case Page::About: build_about(); break;
    }
}

void TryvohaUi::rebuild_current() {
    show_page(page_);
}

void TryvohaUi::debug_show(Page page) {
    show_page(page);
}

void TryvohaUi::debug_select_region(int region_id) {
    select_region(region_id);
}

// ---------------------------------------------------------------------------------------------
// language page
// ---------------------------------------------------------------------------------------------

void TryvohaUi::build_language() {
    const auto pal = view::palette(vm_.is_dark_mode());
    set_title("Tryvoha");
    lv_obj_t* cap = label(content_, tr(S::ChooseLanguage), font(14), pal.text);
    lv_obj_set_width(cap, view::kScreenWidth);
    lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(cap, 0, 8);

    const char* names[2] = {"Українська", "English"};
    for (int i = 0; i < 2; ++i) {
        lv_obj_t* box = plain(content_, 14 + i * 152, 36, 140, 56);
        lv_obj_set_style_radius(box, 8, 0);
        lv_obj_set_style_bg_color(box, pal.button, 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(box, 3, 0);
        lv_obj_t* l = label(box, names[i], font(14), pal.text);
        lv_obj_center(l);
        lang_boxes_[static_cast<size_t>(i)] = box;
    }
    auto highlight = [this, pal]() {
        for (int i = 0; i < 2; ++i) {
            lv_obj_set_style_border_color(lang_boxes_[static_cast<size_t>(i)],
                                          i == lang_sel_ ? pal.primary : pal.border, 0);
        }
    };
    highlight();
    set_hints({{LV_SYMBOL_LEFT, ""}, {LV_SYMBOL_OK, "Enter"}, {LV_SYMBOL_RIGHT, ""}});
}

// ---------------------------------------------------------------------------------------------
// main page: map + panel
// ---------------------------------------------------------------------------------------------

void TryvohaUi::build_main() {
    const auto pal = view::palette(vm_.is_dark_mode());

    map_canvas_ = lv_canvas_create(content_);
    map_buf_ = lv_draw_buf_create(kMapW, kMapH, LV_COLOR_FORMAT_RGB565, 0);
    lv_canvas_set_draw_buf(map_canvas_, map_buf_);
    lv_obj_set_pos(map_canvas_, kMapX, kMapY);

    lv_obj_t* panel = plain(content_, kPanelX, 0, kPanelW, kContentH);
    name_label_ = label(panel, "", font(14), pal.text);
    lv_obj_set_size(name_label_, kPanelW, 34);
    lv_obj_set_pos(name_label_, 0, 0);
    lv_label_set_long_mode(name_label_, LV_LABEL_LONG_DOT);

    chip_ = plain(panel, 0, 35, kPanelW, 20);
    lv_obj_set_style_radius(chip_, 4, 0);
    lv_obj_set_style_bg_opa(chip_, LV_OPA_COVER, 0);
    chip_label_ = label(chip_, "", font(12), pal.text);
    lv_obj_set_width(chip_label_, kPanelW - 6);
    lv_label_set_long_mode(chip_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(chip_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(chip_label_, LV_ALIGN_CENTER, 0, 0);

    shahed_img_ = lv_image_create(panel);
    lv_image_set_src(shahed_img_, &dsc_shahed_);
    lv_obj_set_pos(shahed_img_, 0, 57);
    d_label_ = label(panel, "", font(14), pal.text);
    lv_obj_set_pos(d_label_, 46, 60);
    unit_label_ = label(panel, tr(S::Last24h), font(11), pal.text_disabled);
    lv_obj_set_pos(unit_label_, 84, 63);

    recon_img_ = lv_image_create(panel);
    lv_image_set_src(recon_img_, &dsc_recon_s_);
    lv_obj_set_pos(recon_img_, 0, 81);
    rd_label_ = label(panel, "", font(12), pal.text);
    lv_obj_set_pos(rd_label_, 30, 80);

    missile_img_ = lv_image_create(panel);
    lv_image_set_src(missile_img_, &dsc_missile_s_);
    lv_obj_set_pos(missile_img_, 76, 81);
    m_label_ = label(panel, "", font(12), pal.text);
    lv_obj_set_pos(m_label_, 106, 80);

    foot_label_ = label(panel, "", font(11), pal.text_disabled);
    lv_obj_set_width(foot_label_, kPanelW);
    lv_label_set_long_mode(foot_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(foot_label_, 0, 97);

    set_hints({{LV_SYMBOL_SETTINGS, tr(S::NavSettings)},
               {LV_SYMBOL_REFRESH, tr(S::NavRefresh)},
               {LV_SYMBOL_HOME, tr(S::NavMine)},
               {LV_SYMBOL_LIST, tr(S::NavList)},
               {LV_SYMBOL_BELL, tr(S::NavAbout)}});
    data_.request_stats(sel_id_);
    refresh_main();
}

TryvohaUi::Status TryvohaUi::status_of(int id) const {
    Status st;
    if (id < 1 || id > kRegionCount) return st;
    const Snapshot snap = data_.snapshot();
    const RegionAlert& ra = snap.regions[static_cast<size_t>(id)];
    if (ra.level != Level::Calm) {
        st.level = ra.level;
        st.since = ra.since;
    } else if (ra.partial != Level::Calm) {
        st.level = ra.partial;
        st.partial = true;
        st.since = ra.partial_since;
    }
    return st;
}

void TryvohaUi::draw_map() {
    if (!map_canvas_ || !map_buf_) return;
    const bool dark = vm_.is_dark_mode();
    const auto pal = view::palette(dark);
    const Snapshot snap = data_.snapshot();

    const uint16_t c_bg = rgb565(pal.surface);
    const uint16_t c_calm = rgb565(hex(dark ? 0x46586D : 0xB4C1D0));
    const uint16_t c_nodata = rgb565(hex(dark ? 0x2B2F36 : 0xD9DCE1));
    const uint16_t c_border = rgb565(hex(dark ? 0x0D0E12 : 0xFFFFFF));
    const uint16_t c_sel = rgb565(hex(dark ? 0xFFFFFF : 0x000000));
    const uint16_t c_mine = rgb565(hex(0x00C8FF));
    const uint16_t c_yellow = rgb565(hex(kYellow));
    const uint16_t c_red = rgb565(hex(kRed));

    int kyiv_id = 0;
    for (int id = 1; id <= kRegionCount; ++id) {
        if (std::strcmp(kRegions[id].slug, "kyiv") == 0) kyiv_id = id;
    }

    auto id_at = [&](int x, int y) -> int {
        if (x < 0 || y < 0 || x >= kMapW || y >= kMapH) return 0;
        return kMapIds[y * kMapW + x];
    };
    auto same_region = [&](int a, int b) { return a == b || a == kyiv_id || b == kyiv_id; };
    const bool sel_tiny = sel_id_ == kyiv_id;

    for (int y = 0; y < kMapH; ++y) {
        auto* row = reinterpret_cast<uint16_t*>(map_buf_->data + static_cast<size_t>(y) * map_buf_->header.stride);
        for (int x = 0; x < kMapW; ++x) {
            const int id = id_at(x, y);
            if (id == 0) {
                row[x] = c_bg;
                continue;
            }
            const RegionAlert& ra = snap.regions[static_cast<size_t>(id)];
            uint16_t color = kRegions[id].slug[0] == '\0' ? c_nodata : c_calm;
            if (ra.level != Level::Calm) {
                color = ra.level == Level::Red ? c_red : c_yellow;
            } else if (ra.partial != Level::Calm && ((x + y) & 1) == 0) {
                color = ra.partial == Level::Red ? c_red : c_yellow;
            }
            bool border = false;
            bool edge = false;
            const int nb[4] = {id_at(x - 1, y), id_at(x + 1, y), id_at(x, y - 1), id_at(x, y + 1)};
            for (int n : nb) {
                if (n != id) edge = true;
                if (n != 0 && !same_region(n, id)) border = true;
            }
            if (border && id != kyiv_id) color = c_border;
            if (id == sel_id_ && edge && !sel_tiny) color = c_sel;
            row[x] = color;
        }
    }

    // Kyiv city is a 3x3 marker: highlight it with a ring drawn around it.
    if (sel_tiny && kyiv_id) {
        const int cx = kRegions[kyiv_id].cx, cy = kRegions[kyiv_id].cy;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != 2) continue;
                const int x = cx + dx, y = cy + dy;
                if (x < 0 || y < 0 || x >= kMapW || y >= kMapH) continue;
                reinterpret_cast<uint16_t*>(map_buf_->data + static_cast<size_t>(y) * map_buf_->header.stride)[x] = c_sel;
            }
        }
    }

    // "My region" marker.
    if (const int mine = my_region_id(); mine) {
        const int cx = kRegions[mine].cx, cy = kRegions[mine].cy;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int x = cx + dx, y = cy + dy;
                if (x < 0 || y < 0 || x >= kMapW || y >= kMapH) continue;
                reinterpret_cast<uint16_t*>(map_buf_->data + static_cast<size_t>(y) * map_buf_->header.stride)[x] =
                    (dx == 0 && dy == 0) ? c_mine : c_border;
            }
        }
    }
    lv_obj_invalidate(map_canvas_);
}

void TryvohaUi::refresh_panel() {
    if (!name_label_ || sel_id_ < 1) return;
    const auto pal = view::palette(vm_.is_dark_mode());
    const RegionInfo& info = kRegions[sel_id_];
    const bool has_api = info.slug[0] != '\0';
    const Snapshot snap = data_.snapshot();
    const int64_t now = static_cast<int64_t>(std::time(nullptr));

    std::string name = region_name(info.name_uk, info.name_en);
    if (sel_id_ == my_region_id()) name += "  \xE2\x98\x85"; // ★ marks "my region"
    lv_label_set_text(name_label_, name.c_str());

    // status chip
    std::string chip_text;
    uint32_t chip_bg = 0;
    lv_color_t chip_fg = pal.text;
    if (!has_api) {
        chip_text = tr(S::NoApiData);
        lv_obj_set_style_bg_color(chip_, pal.button, 0);
    } else if (!snap.ever_ok) {
        chip_text = snap.error.empty() ? tr(S::Loading) : tr(S::NoConnection);
        lv_obj_set_style_bg_color(chip_, pal.button, 0);
    } else {
        const Status st = status_of(sel_id_);
        if (st.level == Level::Calm) {
            chip_text = tr(S::Calm);
            lv_obj_set_style_bg_color(chip_, pal.button, 0);
        } else {
            chip_bg = level_color(st.level);
            chip_fg = hex(st.level == Level::Red ? 0xFFFFFF : 0x1A1A1A);
            if (st.partial) {
                chip_text = st.level == Level::Red ? tr(S::PartialAlert) : tr(S::PartialDrone);
            } else {
                chip_text = st.level == Level::Red ? tr(S::Alert) : tr(S::DroneThreat);
            }
            if (st.since > 0 && now >= st.since) {
                chip_text += " \xC2\xB7 " + format_duration(now - st.since);
            }
            lv_obj_set_style_bg_color(chip_, hex(chip_bg), 0);
        }
    }
    lv_label_set_text(chip_label_, chip_text.c_str());
    lv_obj_set_style_text_color(chip_label_, chip_fg, 0);

    // threats in the last 24 h
    const Stats24h st24 = data_.stats(sel_id_);
    auto count_text = [&](int v) -> std::string {
        if (v >= 0) return std::to_string(v);
        return st24.pending ? "…" : "–";
    };
    auto show = [&](lv_obj_t* o, bool visible) {
        if (!o) return;
        if (visible) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    };
    for (lv_obj_t* o : {shahed_img_, recon_img_, missile_img_, d_label_, rd_label_, m_label_, unit_label_}) show(o, has_api);
    if (has_api) {
        lv_label_set_text(d_label_, count_text(st24.ok ? st24.d : -1).c_str());
        lv_label_set_text(rd_label_, count_text(st24.ok ? st24.rd : -1).c_str());
        lv_label_set_text(m_label_, count_text(st24.ok ? st24.m : -1).c_str());
    }

    // footer: freshness of the data
    std::string foot;
    if (!has_api) {
        foot = tr(S::NotCovered);
    } else if (!snap.ever_ok) {
        foot = snap.error.empty() ? "" : snap.error;
    } else {
        const bool stale = !snap.last_ok || (now - snap.fetched) > 3 * settings().interval_s + 10;
        foot = std::string(stale ? tr(S::Stale) : tr(S::UpdatedAt)) + " " + format_clock(snap.fetched);
    }
    lv_label_set_text(foot_label_, foot.c_str());
}

void TryvohaUi::refresh_main() {
    draw_map();
    refresh_panel();
    const Snapshot snap = data_.snapshot();
    std::string title = tr(S::Title);
    if (snap.ever_ok) title += " " + std::to_string(snap.active_total);
    set_title(title);
}

void TryvohaUi::select_region(int id) {
    if (id < 1 || id > kRegionCount) return;
    sel_id_ = id;
    if (page_ == Page::Main) {
        data_.request_stats(sel_id_);
        refresh_main();
    }
}

void TryvohaUi::move_selection(Dir dir) {
    const float dx = dir == Dir::Left ? -1.f : dir == Dir::Right ? 1.f : 0.f;
    const float dy = dir == Dir::Up ? -1.f : dir == Dir::Down ? 1.f : 0.f;
    const RegionInfo& cur = kRegions[sel_id_];
    int best = 0;
    float best_score = 1e9f;
    for (int id = 1; id <= kRegionCount; ++id) {
        if (id == sel_id_) continue;
        const float vx = static_cast<float>(kRegions[id].cx - cur.cx);
        const float vy = static_cast<float>(kRegions[id].cy - cur.cy);
        const float par = vx * dx + vy * dy;      // distance along the pressed direction
        const float perp = std::abs(vx * dy - vy * dx); // sideways offset
        if (par <= 0.5f) continue;
        const float score = par + 1.6f * perp;
        if (score < best_score) {
            best_score = score;
            best = id;
        }
    }
    if (best) select_region(best);
}

void TryvohaUi::toggle_my_region() {
    if (sel_id_ < 1 || kRegions[sel_id_].slug[0] == '\0') return;
    Settings& s = settings();
    if (s.my_region == kRegions[sel_id_].slug) {
        s.my_region.clear();
        toast_->show(tr(S::ToastMyRegionCleared), view::widgets::ToastTone::Default, 1800);
    } else {
        s.my_region = kRegions[sel_id_].slug;
        toast_->show(std::string(tr(S::ToastMyRegionSet)) + " " + region_name(kRegions[sel_id_].name_uk, kRegions[sel_id_].name_en),
                     view::widgets::ToastTone::Success, 1800);
    }
    prev_my_valid_ = false;
    save_settings();
    refresh_main();
}

// ---------------------------------------------------------------------------------------------
// list page
// ---------------------------------------------------------------------------------------------

void TryvohaUi::build_list() {
    const auto pal = view::palette(vm_.is_dark_mode());
    set_title(tr(S::ListTitle));
    const Snapshot snap = data_.snapshot();

    list_ids_.clear();
    for (int id = 1; id <= kRegionCount; ++id) list_ids_.push_back(id);
    auto rank = [&](int id) {
        if (kRegions[id].slug[0] == '\0') return -1;
        const Status st = status_of(id);
        return st.level == Level::Calm ? 0 : (st.partial ? 1 : 2) * 10 + static_cast<int>(st.level);
    };
    std::stable_sort(list_ids_.begin(), list_ids_.end(), [&](int a, int b) {
        const int ra = rank(a), rb = rank(b);
        if (ra != rb) return ra > rb;
        return std::strcmp(region_name(kRegions[a].name_uk, kRegions[a].name_en),
                           region_name(kRegions[b].name_uk, kRegions[b].name_en)) < 0;
    });
    list_idx_ = 0;
    for (size_t i = 0; i < list_ids_.size(); ++i) {
        if (list_ids_[i] == sel_id_) list_idx_ = static_cast<int>(i);
    }

    lv_obj_t* box = lv_obj_create(content_);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, 2, 0);
    lv_obj_set_size(box, view::kScreenWidth - 4, kContentH);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    const int64_t now = static_cast<int64_t>(std::time(nullptr));

    for (int id : list_ids_) {
        const RegionInfo& info = kRegions[id];
        lv_obj_t* row = lv_obj_create(box);
        lv_obj_remove_style_all(row);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(row, view::kScreenWidth - 4, 22);
        lv_obj_set_style_radius(row, 4, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        list_rows_.push_back(row);

        const Status st = status_of(id);
        const bool has_api = info.slug[0] != '\0';
        lv_obj_t* dot = plain(row, 6, 6, 10, 10);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(dot, !has_api ? pal.text_disabled : st.level == Level::Calm ? pal.success : hex(level_color(st.level)), 0);

        lv_obj_t* name = label(row, region_name(info.name_uk, info.name_en), font(14), pal.text);
        lv_obj_set_width(name, 190);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(name, 24, 2);

        std::string right;
        if (!has_api) right = "–";
        else if (st.level != Level::Calm && st.since > 0) right = format_duration(now - st.since);
        else if (st.level == Level::Calm && snap.ever_ok) right = tr(S::Calm);
        lv_obj_t* r = label(row, right.c_str(), font(12), pal.text_disabled);
        lv_obj_set_width(r, 90);
        lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(r, view::kScreenWidth - 4 - 96, 4);
    }
    update_list_selection();
    set_hints({{LV_SYMBOL_UP, ""}, {LV_SYMBOL_DOWN, ""}, {LV_SYMBOL_OK, tr(S::NavPick)}, {LV_SYMBOL_LEFT, tr(S::NavBack)}});
}

void TryvohaUi::update_list_selection() {
    const auto pal = view::palette(vm_.is_dark_mode());
    for (size_t i = 0; i < list_rows_.size(); ++i) {
        const bool sel = static_cast<int>(i) == list_idx_;
        lv_obj_set_style_bg_color(list_rows_[i], sel ? pal.button : pal.surface, 0);
        lv_obj_set_style_border_width(list_rows_[i], sel ? 2 : 0, 0);
        lv_obj_set_style_border_color(list_rows_[i], pal.primary, 0);
    }
    if (list_idx_ >= 0 && list_idx_ < static_cast<int>(list_rows_.size())) {
        lv_obj_scroll_to_view(list_rows_[static_cast<size_t>(list_idx_)], LV_ANIM_OFF);
    }
}

// ---------------------------------------------------------------------------------------------
// settings page
// ---------------------------------------------------------------------------------------------

void TryvohaUi::build_settings() {
    const auto pal = view::palette(vm_.is_dark_mode());
    set_title(tr(S::SettingsTitle));
    lv_obj_t* box = lv_obj_create(content_);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, 2, 0);
    lv_obj_set_size(box, view::kScreenWidth - 4, kContentH);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);

    const S names[7] = {S::SetLanguage, S::SetInterval, S::SetClock, S::SetTimezone, S::SetTheme, S::SetMyRegion, S::SetAbout};
    for (size_t i = 0; i < setting_rows_.size(); ++i) {
        SettingRow& r = setting_rows_[i];
        r.row = lv_obj_create(box);
        lv_obj_remove_style_all(r.row);
        lv_obj_remove_flag(r.row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(r.row, view::kScreenWidth - 4, 24);
        lv_obj_set_style_radius(r.row, 4, 0);
        lv_obj_set_style_bg_opa(r.row, LV_OPA_COVER, 0);
        r.name = label(r.row, tr(names[i]), font(14), pal.text);
        lv_obj_set_pos(r.name, 8, 3);
        r.value = label(r.row, "", font(14), pal.primary);
        lv_obj_set_width(r.value, 170);
        lv_obj_set_style_text_align(r.value, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(r.value, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(r.value, view::kScreenWidth - 4 - 178, 3);
    }
    refresh_settings_values();
    set_hints({{LV_SYMBOL_UP, ""}, {LV_SYMBOL_DOWN, ""}, {LV_SYMBOL_LEFT, ""}, {LV_SYMBOL_RIGHT, ""}, {LV_SYMBOL_CLOSE, "Esc"}});
}

void TryvohaUi::refresh_settings_values() {
    const auto pal = view::palette(vm_.is_dark_mode());
    const Settings& s = settings();
    std::string vals[7];
    vals[0] = s.lang == Lang::Uk ? "Українська" : "English";
    vals[1] = std::to_string(s.interval_s) + " " + tr(S::ValSeconds);
    vals[2] = s.clock_24h ? tr(S::Val24h) : tr(S::Val12h);
    vals[3] = s.tz_kyiv ? tr(S::ValKyiv) : tr(S::ValSystem);
    vals[4] = vm_.is_dark_mode() ? tr(S::ValDark) : tr(S::ValLight);
    if (const int mine = my_region_id(); mine) vals[5] = region_name(kRegions[mine].name_uk, kRegions[mine].name_en);
    else vals[5] = tr(S::ValNone);
    vals[6] = ">";
    for (size_t i = 0; i < setting_rows_.size(); ++i) {
        const bool sel = static_cast<int>(i) == setting_idx_;
        std::string text = vals[i];
        if (sel && i != 6 && !(i == 5 && my_region_id() == 0)) text = "< " + text + " >";
        lv_label_set_text(setting_rows_[i].value, text.c_str());
        lv_obj_set_style_bg_color(setting_rows_[i].row, sel ? pal.button : pal.surface, 0);
        lv_obj_set_style_border_width(setting_rows_[i].row, sel ? 2 : 0, 0);
        lv_obj_set_style_border_color(setting_rows_[i].row, pal.primary, 0);
    }
    lv_obj_scroll_to_view(setting_rows_[static_cast<size_t>(setting_idx_)].row, LV_ANIM_OFF);
}

void TryvohaUi::apply_language(Lang lang) {
    settings().lang = lang;
    set_language(lang);
    save_settings();
}

void TryvohaUi::change_setting(int delta, bool enter) {
    Settings& s = settings();
    switch (setting_idx_) {
        case 0:
            apply_language(s.lang == Lang::Uk ? Lang::En : Lang::Uk);
            rebuild_current(); // all texts change
            return;
        case 1: {
            int idx = 0;
            for (int i = 0; i < 3; ++i) if (kIntervals[i] == s.interval_s) idx = i;
            idx = (idx + (delta >= 0 ? 1 : 2)) % 3;
            s.interval_s = kIntervals[idx];
            data_.set_interval(s.interval_s);
            break;
        }
        case 2: s.clock_24h = !s.clock_24h; break;
        case 3:
            s.tz_kyiv = !s.tz_kyiv;
            apply_timezone();
            break;
        case 4:
            vm_.toggle_dark_mode(); // theme observer rebuilds the page
            return;
        case 5:
            if (!s.my_region.empty()) {
                s.my_region.clear();
                prev_my_valid_ = false;
            }
            break;
        case 6:
            if (enter) {
                show_page(Page::About);
                return;
            }
            return;
        default: return;
    }
    save_settings();
    refresh_settings_values();
}

// ---------------------------------------------------------------------------------------------
// about page
// ---------------------------------------------------------------------------------------------

void TryvohaUi::build_about() {
    const auto pal = view::palette(vm_.is_dark_mode());
    set_title(tr(S::AboutTitle));
    lv_obj_t* name = label(content_, "Tryvoha Alert  v0.1.0", font(14), pal.text);
    lv_obj_set_pos(name, 8, 4);
    const S lines[3] = {S::AboutLine1, S::AboutLine2, S::AboutLine3};
    int y = 28;
    for (int i = 0; i < 3; ++i) {
        lv_obj_t* l = label(content_, tr(lines[i]), font(12), i == 2 ? pal.warning : pal.text);
        lv_obj_set_width(l, view::kScreenWidth - 16);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_pos(l, 8, y);
        y += i == 2 ? 30 : 20;
    }
    set_hints({{LV_SYMBOL_CLOSE, "Esc"}});
}

// ---------------------------------------------------------------------------------------------
// input
// ---------------------------------------------------------------------------------------------

bool TryvohaUi::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) return false;
    const Key k = classify(key);
    if (k == Key::None) return false;

    switch (page_) {
        case Page::Language:
            if (k == Key::Left || k == Key::Right) {
                lang_sel_ = k == Key::Left ? 0 : 1;
                const auto pal = view::palette(vm_.is_dark_mode());
                for (int i = 0; i < 2; ++i) {
                    lv_obj_set_style_border_color(lang_boxes_[static_cast<size_t>(i)], i == lang_sel_ ? pal.primary : pal.border, 0);
                }
                set_language(lang_sel_ == 0 ? Lang::Uk : Lang::En);
                return true;
            }
            if (k == Key::Enter) {
                apply_language(lang_sel_ == 0 ? Lang::Uk : Lang::En);
                settings().lang_chosen = true;
                save_settings();
                show_page(Page::Main);
                return true;
            }
            return k != Key::Esc;
        case Page::Main:
            switch (k) {
                case Key::Up: move_selection(Dir::Up); return true;
                case Key::Down: move_selection(Dir::Down); return true;
                case Key::Left: move_selection(Dir::Left); return true;
                case Key::Right: move_selection(Dir::Right); return true;
                case Key::Enter:
                case Key::N6: toggle_my_region(); return true;
                case Key::N4: setting_idx_ = 0; show_page(Page::Settings); return true;
                case Key::N5:
                    data_.refresh_now();
                    toast_->show(tr(S::Loading), view::widgets::ToastTone::Default, 1200);
                    return true;
                case Key::N7: show_page(Page::List); return true;
                case Key::N8: show_page(Page::About); return true;
                case Key::Esc: toast_->show(tr(S::ToastHoldEsc), view::widgets::ToastTone::Warning, 1800); return true;
                default: return false;
            }
        case Page::List:
            if (k == Key::Up && list_idx_ > 0) { --list_idx_; update_list_selection(); return true; }
            if (k == Key::Down && list_idx_ + 1 < static_cast<int>(list_ids_.size())) { ++list_idx_; update_list_selection(); return true; }
            if (k == Key::Enter) {
                sel_id_ = list_ids_[static_cast<size_t>(list_idx_)];
                show_page(Page::Main);
                return true;
            }
            if (k == Key::Esc || k == Key::Left) { show_page(Page::Main); return true; }
            return true;
        case Page::Settings:
            if (k == Key::Up && setting_idx_ > 0) { --setting_idx_; refresh_settings_values(); return true; }
            if (k == Key::Down && setting_idx_ + 1 < static_cast<int>(setting_rows_.size())) { ++setting_idx_; refresh_settings_values(); return true; }
            if (k == Key::Left) { change_setting(-1, false); return true; }
            if (k == Key::Right) { change_setting(1, false); return true; }
            if (k == Key::Enter) { change_setting(1, true); return true; }
            if (k == Key::Esc) { show_page(Page::Main); return true; }
            return true;
        case Page::About:
            if (k == Key::Esc || k == Key::Left || k == Key::Enter) {
                show_page(setting_idx_ == 6 ? Page::Settings : Page::Main);
                return true;
            }
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// periodic work
// ---------------------------------------------------------------------------------------------

void TryvohaUi::tick_cb(lv_timer_t* timer) {
    auto* self = static_cast<TryvohaUi*>(lv_timer_get_user_data(timer));
    if (self) self->on_tick();
}

void TryvohaUi::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* self = static_cast<TryvohaUi*>(lv_observer_get_user_data(observer));
    if (self && self->ready_) self->on_theme_changed();
}

void TryvohaUi::on_theme_changed() {
    rebuild_current();
}

void TryvohaUi::on_tick() {
    ++tick_count_;
    const uint32_t v = data_.version();
    const bool changed = v != last_version_;
    last_version_ = v;
    if (changed) check_my_region_change();

    if (page_ == Page::Main) {
        if (changed) refresh_main();
        else if (tick_count_ % 4 == 0) refresh_panel(); // keeps "27 min" and freshness current
        if (tick_count_ % 120 == 0) data_.request_stats(sel_id_);
    }
}

void TryvohaUi::check_my_region_change() {
    const int mine = my_region_id();
    const Snapshot snap = data_.snapshot();
    if (!mine || !snap.ever_ok) {
        prev_my_valid_ = false;
        return;
    }
    const Status st = status_of(mine);
    if (prev_my_valid_ && st.level != prev_my_level_) {
        const char* name = region_name(kRegions[mine].name_uk, kRegions[mine].name_en);
        if (st.level == Level::Calm) {
            toast_->show(std::string(tr(S::ToastClearIn)) + " " + name, view::widgets::ToastTone::Success, 6000);
        } else {
            toast_->show(std::string(tr(S::ToastAlertIn)) + " " + name,
                         st.level == Level::Red ? view::widgets::ToastTone::Error : view::widgets::ToastTone::Warning, 8000);
        }
    }
    prev_my_valid_ = true;
    prev_my_level_ = st.level;
}

} // namespace tryvoha
