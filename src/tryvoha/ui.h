/*
 * Tryvoha Alert - user interface (map, region panel, list, settings, about)
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "asset_manager.h"
#include "base_viewmodel.h"
#include "data_service.h"
#include "i18n.h"
#include "icons_data.h"
#include "lvgl.h"
#include "titlebar.h"
#include "toast.h"

namespace tryvoha {

class TryvohaUi {
public:
    TryvohaUi(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, DataService& data);
    ~TryvohaUi();

    TryvohaUi(const TryvohaUi&) = delete;
    TryvohaUi& operator=(const TryvohaUi&) = delete;

    void start();

    // Short (or long) key press as delivered by the platform key router.
    // Returns true when the key was consumed.
    bool handle_key(uint32_t key, bool long_pressed);

    // Used by the desktop screenshot tooling to jump straight to a page / region.
    enum class Page { Language, Main, List, Settings, About };
    void debug_show(Page page);
    void debug_select_region(int region_id);

private:
    enum class Dir { Up, Down, Left, Right };

    struct Hint {
        const char* symbol;
        const char* text;
    };

    struct SettingRow {
        lv_obj_t* row = nullptr;
        lv_obj_t* name = nullptr;
        lv_obj_t* value = nullptr;
    };

    struct Status {
        Level level = Level::Calm;
        bool partial = false;
        int64_t since = 0;
    };

    // structure
    void build_root();
    void show_page(Page page);
    void clear_content();
    void set_hints(const std::vector<Hint>& hints);
    void set_title(const std::string& text);

    // pages
    void build_language();
    void build_main();
    void build_list();
    void build_settings();
    void build_about();

    // main page
    void draw_map();
    void refresh_main();
    void refresh_panel();
    void select_region(int id);
    void move_selection(Dir dir);
    void toggle_my_region();
    Status status_of(int id) const;

    // list / settings pages
    void update_list_selection();
    void refresh_settings_values();
    void change_setting(int delta, bool enter);

    // misc
    void on_tick();
    void check_my_region_change();
    void on_theme_changed();
    void rebuild_current();
    void apply_language(Lang lang);
    int my_region_id() const;
    lv_font_t* font(int size);

    static void tick_cb(lv_timer_t* timer);
    static void theme_cb(lv_observer_t* observer, lv_subject_t* subject);

    viewmodel::BaseViewModel& vm_;
    app::AssetManager& assets_;
    DataService& data_;

    lv_obj_t* root_ = nullptr;
    lv_obj_t* content_ = nullptr;
    lv_obj_t* hint_bar_ = nullptr;
    std::unique_ptr<view::widgets::TitleBar> title_bar_;
    std::unique_ptr<view::widgets::Toast> toast_;
    lv_timer_t* tick_timer_ = nullptr;
    lv_observer_t* theme_observer_ = nullptr;
    bool ready_ = false;

    Page page_ = Page::Main;
    uint32_t last_version_ = 0;
    uint32_t tick_count_ = 0;

    // main page widgets
    lv_obj_t* map_canvas_ = nullptr;
    lv_draw_buf_t* map_buf_ = nullptr;
    lv_obj_t* name_label_ = nullptr;
    lv_obj_t* chip_ = nullptr;
    lv_obj_t* chip_label_ = nullptr;
    lv_obj_t* shahed_img_ = nullptr;
    lv_obj_t* recon_img_ = nullptr;
    lv_obj_t* missile_img_ = nullptr;
    lv_obj_t* d_label_ = nullptr;
    lv_obj_t* rd_label_ = nullptr;
    lv_obj_t* m_label_ = nullptr;
    lv_obj_t* unit_label_ = nullptr;
    lv_obj_t* foot_label_ = nullptr;
    int sel_id_ = 0;

    // my-region notification state
    bool prev_my_valid_ = false;
    Level prev_my_level_ = Level::Calm;

    // list page
    std::vector<int> list_ids_;
    std::vector<lv_obj_t*> list_rows_;
    int list_idx_ = 0;

    // settings page
    std::array<SettingRow, 7> setting_rows_{};
    int setting_idx_ = 0;

    // language page
    std::array<lv_obj_t*, 2> lang_boxes_{};
    int lang_sel_ = 0;

    // icon descriptors (ARGB8888 images built from icons_data.h)
    lv_image_dsc_t dsc_shahed_{};
    lv_image_dsc_t dsc_recon_s_{};
    lv_image_dsc_t dsc_missile_s_{};
};

} // namespace tryvoha
