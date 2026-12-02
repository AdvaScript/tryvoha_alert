/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "application_config.h"
#include "asset_manager.h"
#include "logger.h"
#include "linux_input.h"
#include "screenshot_service.h"
#include "data_service.h"
#include "settings.h"
#include "ui.h"
#include "base_viewmodel.h"
#include "theme.h"
#include "toast.h"

#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "tryvoha-alert.conf"
#endif

namespace app {
namespace {

void quit_requested_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* running = static_cast<bool*>(lv_observer_get_user_data(observer));
    if (running && lv_subject_get_int(subject)) {
        *running = false;
    }
}

struct DarkModePersistence {
    std::string config_path;
    bool last_dark_mode;
};

std::string writable_config_path() {
#if USE_DESKTOP
    return APP_CONFIG_FILE;
#else
    if (const char* xdg_config_home = std::getenv("XDG_CONFIG_HOME")) {
        const std::filesystem::path root(xdg_config_home);
        if (!root.empty() && root.is_absolute()) {
            return (root / "tryvoha-alert" / "tryvoha-alert.conf").string();
        }
    }
    if (const char* home = std::getenv("HOME")) {
        const std::filesystem::path root(home);
        if (!root.empty() && root.is_absolute()) {
            return (root / ".config" / "tryvoha-alert" / "tryvoha-alert.conf").string();
        }
    }
    return APP_CONFIG_FILE;
#endif
}

void persist_dark_mode_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* persistence = static_cast<DarkModePersistence*>(lv_observer_get_user_data(observer));
    if (!persistence) {
        return;
    }
    const bool dark_mode = lv_subject_get_int(subject) != 0;
    if (dark_mode == persistence->last_dark_mode) {
        return;
    }
    persistence->last_dark_mode = dark_mode;

    ApplicationConfig config;
    config.dark_mode = dark_mode;
    std::string error;
    if (save_application_config(persistence->config_path, config, error)) {
        LOG_INFO("saved config: {} (dark_mode={})",
                 persistence->config_path,
                 config.dark_mode ? "yes" : "no");
    } else {
        LOG_WARN("failed to save config {}: {}", persistence->config_path, error);
    }
}

class ShortcutController {
public:
    ShortcutController(viewmodel::BaseViewModel& view_model, AssetManager& assets, tryvoha::TryvohaUi& ui)
        : view_model_(view_model),
          ui_(ui),
          toast_(std::make_unique<view::widgets::Toast>(lv_layer_top(), view_model, assets)) {
        toast_->build();
        platform::set_global_key_listener(global_key_listener, this);
    }

    ~ShortcutController() {
        platform::clear_global_key_listener(global_key_listener, this);
    }

private:
    bool handle_key(uint32_t key, bool long_pressed) {
        if (key == platform::kKeyPrintScreen) {
            if (!long_pressed) {
                const auto result = platform::screenshot::capture_active_screen();
                if (result.success) {
                    LOG_INFO("screenshot saved: {}", result.path);
                    toast_->show_highlighted("Saved to ", result.path, "", view::widgets::ToastTone::Success, 5200, true);
                } else {
                    LOG_WARN("screenshot failed: {}", result.error);
                    toast_->show("Screenshot failed: " + result.error, view::widgets::ToastTone::Error, 3200);
                }
            }
            return true;
        }

        if (key == platform::kKeyHelp) {
            if (!long_pressed) {
                toast_->show(tryvoha::language() == tryvoha::Lang::Uk
                                 ? "F/Z/X/C: вибір · Enter: мій регіон · 4-8: меню"
                                 : "F/Z/X/C: move · Enter: my region · 4-8: menu",
                             view::widgets::ToastTone::Default, 4500);
            }
            return true;
        }

        // Holding ESC quits the app; the short press is handled by the UI (back / hint).
        if (key == LV_KEY_ESC && long_pressed) {
            view_model_.request_quit();
            return true;
        }
        return ui_.handle_key(key, long_pressed);
    }

    static bool global_key_listener(uint32_t key, const char*, bool long_pressed, void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        return controller && controller->handle_key(key, long_pressed);
    }

    viewmodel::BaseViewModel& view_model_;
    tryvoha::TryvohaUi& ui_;
    std::unique_ptr<view::widgets::Toast> toast_;
};

#if USE_DESKTOP
// Desktop-only preview helpers: TRYVOHA_PREVIEW=1 feeds demo data instead of calling the API,
// TRYVOHA_PAGE / TRYVOHA_REGION pick what to show, TRYVOHA_SHOT=<n> saves a screenshot after n frames and exits.
void inject_preview_data(tryvoha::DataService& data) {
    using tryvoha::Level;
    tryvoha::Snapshot snap;
    snap.ever_ok = snap.last_ok = true;
    snap.fetched = static_cast<int64_t>(std::time(nullptr));
    snap.active_total = 7;
    const int64_t now = snap.fetched;
    auto id_of = [](const char* slug) {
        for (int i = 1; i <= tryvoha::kRegionCount; ++i) {
            if (std::string(tryvoha::kRegions[i].slug) == slug) return i;
        }
        return 0;
    };
    auto set = [&](const char* slug, Level l, int minutes) {
        auto& r = snap.regions[static_cast<size_t>(id_of(slug))];
        r.level = l;
        r.since = now - minutes * 60;
    };
    set("xarkivska", Level::Red, 27);
    set("sumska", Level::Red, 95);
    set("dnipropetrovska", Level::Yellow, 12);
    set("zaporizka", Level::Red, 140);
    set("xersonska", Level::Red, 300);
    set("kyivska", Level::Yellow, 8);
    snap.regions[static_cast<size_t>(id_of("poltavska"))].partial = Level::Yellow;
    snap.regions[static_cast<size_t>(id_of("poltavska"))].partial_since = now - 5 * 60;
    snap.regions[static_cast<size_t>(id_of("cernigivska"))].partial = Level::Red;
    snap.regions[static_cast<size_t>(id_of("cernigivska"))].partial_since = now - 20 * 60;
    data.inject_for_preview(snap);
    const char* with_stats[] = {"xarkivska", "kyiv", "kyivska", "odeska", "lvivska"};
    int n = 0;
    for (const char* slug : with_stats) {
        tryvoha::Stats24h st;
        st.ok = true;
        st.fetched = now;
        st.d = 35 - n * 7;
        st.rd = 2 + n;
        st.m = n == 0 ? 4 : 0;
        data.inject_stats_for_preview(id_of(slug), st);
        ++n;
    }
}
#endif

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#endif
}
#endif

} // namespace

int Application::run() {
    logger::Logger::init();
    logger::Logger::set_tag("tryvoha");

    lv_init();

    AssetManager assets;
    for (const auto& root : assets.roots()) {
        LOG_INFO("asset root: {}", root.string());
    }

    viewmodel::BaseViewModel view_model;
    const std::string user_config_path = writable_config_path();
    std::string loaded_config_path = APP_CONFIG_FILE;
    if (user_config_path != APP_CONFIG_FILE) {
        std::error_code filesystem_error;
        if (std::filesystem::is_regular_file(user_config_path, filesystem_error)) {
            loaded_config_path = user_config_path;
        }
    }

    ApplicationConfig config;
    std::string config_error;
    if (load_application_config(loaded_config_path, config, config_error)) {
        view_model.set_dark_mode(config.dark_mode);
        LOG_INFO("loaded config: {} (dark_mode={})",
                 loaded_config_path,
                 config.dark_mode ? "yes" : "no");
    } else {
        LOG_WARN("failed to load config {}: {}; using defaults", loaded_config_path, config_error);
    }

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }

    auto* standard_font = assets.load_standard_font(14);
    view::apply_lvgl_theme(display,
                           view_model.is_dark_mode(),
                           standard_font ? standard_font : LV_FONT_DEFAULT);

#if USE_DESKTOP
    simulator_frame.bind_dark_mode(view_model.dark_mode_subject());
#endif

    tryvoha::load_settings();
    view::widgets::set_clock_formatter(&tryvoha::format_clock);
    tryvoha::DataService data;
    data.set_interval(tryvoha::settings().interval_s);
#if USE_DESKTOP
    const bool preview = std::getenv("TRYVOHA_PREVIEW") != nullptr;
    if (preview) {
        inject_preview_data(data);
    }
#endif
    tryvoha::TryvohaUi ui(view_model, assets, data);
    ui.start();
    ShortcutController shortcuts(view_model, assets, ui);
    data.start();

#if USE_DESKTOP
    if (const char* page = std::getenv("TRYVOHA_PAGE")) {
        const std::string p = page;
        if (p == "list") ui.debug_show(tryvoha::TryvohaUi::Page::List);
        else if (p == "settings") ui.debug_show(tryvoha::TryvohaUi::Page::Settings);
        else if (p == "about") ui.debug_show(tryvoha::TryvohaUi::Page::About);
        else if (p == "language") ui.debug_show(tryvoha::TryvohaUi::Page::Language);
        else ui.debug_show(tryvoha::TryvohaUi::Page::Main);
    }
    if (const char* region = std::getenv("TRYVOHA_REGION")) {
        for (int i = 1; i <= tryvoha::kRegionCount; ++i) {
            if (std::string(tryvoha::kRegions[i].slug) == region) ui.debug_select_region(i);
        }
    }
    const char* shot_env = std::getenv("TRYVOHA_SHOT");
    int shot_frames = shot_env ? std::atoi(shot_env) : -1;
#endif

    DarkModePersistence dark_mode_persistence{user_config_path, view_model.is_dark_mode()};
    auto* dark_mode_observer = lv_subject_add_observer(view_model.dark_mode_subject(),
                                                        persist_dark_mode_observer,
                                                        &dark_mode_persistence);

    bool running = true;
    auto* quit_observer = lv_subject_add_observer(view_model.quit_requested_subject(),
                                                  quit_requested_observer,
                                                  &running);

    LOG_INFO("LVGL app started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    while (running
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        lv_timer_handler();
        lv_delay_ms(5);
#if USE_DESKTOP
        if (shot_frames > 0 && --shot_frames == 0) {
            const auto result = platform::screenshot::capture_active_screen();
            LOG_INFO("preview screenshot: {} ({})", result.success ? result.path : result.error, result.success);
            running = false;
        }
#endif
    }
    data.stop();

    if (quit_observer) {
        lv_observer_remove(quit_observer);
    }
    if (dark_mode_observer) {
        lv_observer_remove(dark_mode_observer);
    }

    return 0;
}

} // namespace app
