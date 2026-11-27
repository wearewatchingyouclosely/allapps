/*
 * SPDX-License-Identifier: MIT
 */

#include "all_apps_screen.h"

#include "app_runner.h"
#include "linux_input.h"
#include "logger.h"

#include <cstdio>

namespace view {
namespace {

// Measured from the stock launcher's screens (learn/04_APP_DEV_GUIDE).
constexpr uint32_t kBlack = 0x000000;
constexpr uint32_t kTitleYellow = 0xCDAA00;
constexpr uint32_t kSelectGrey = 0x292829;
constexpr uint32_t kTextWhite = 0xFFFFFF;
constexpr uint32_t kTextGrey = 0x9C9D9C;
constexpr uint32_t kHiddenOrange = 0xF6A131;
constexpr uint32_t kKeyGreen = 0x31CE31;
constexpr uint32_t kErrorRed = 0xFF504A;

constexpr int32_t kWidth = 320;
constexpr int32_t kHeight = 170;
constexpr int32_t kTopBar = 20;
constexpr int32_t kFooter = 18;
constexpr int32_t kRowHeight = 26;
constexpr int32_t kIconSize = 22;
constexpr uint32_t kMaxIconPx = 256;
constexpr int kPageRows = 5;

lv_obj_t* plain_obj(lv_obj_t* parent) {
    auto* obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, uint32_t color) {
    auto* l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    return l;
}

const char* badge_text(const model::AppEntry& app) {
    // Origin first (ships with the device vs installed from the Store), then whether it's hidden on home.
    if (app.builtin && !app.switchable) return "always on";
    if (app.preinstalled) return app.enabled ? "built-in" : "hidden, built-in";
    if (!app.enabled) return "hidden, store app";
    if (app.no_display) return "no-display";
    if (!app.terminal) return "store app";
    if (app.terminal) return "terminal";
    return "";
}

} // namespace

AllAppsScreen::AllAppsScreen() = default;

AllAppsScreen::~AllAppsScreen() {
    platform::clear_global_key_listener(key_listener, this);
}

void AllAppsScreen::build() {
    screen_ = lv_obj_create(nullptr);
    lv_obj_remove_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(kBlack), 0);
    lv_obj_set_style_bg_opa(screen_, LV_OPA_COVER, 0);

    // Top bar: yellow title left, position counter right (launcher style).
    auto* title = label(screen_, "All Apps", &lv_font_montserrat_16, kTitleYellow);
    lv_obj_set_pos(title, 6, 1);
    count_label_ = label(screen_, "", &lv_font_montserrat_12, kTextGrey);
    lv_obj_align(count_label_, LV_ALIGN_TOP_RIGHT, -6, 3);

    // Scrolling list between top bar and footer.
    list_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(list_);
    lv_obj_set_pos(list_, 0, kTopBar);
    lv_obj_set_size(list_, kWidth, kHeight - kTopBar - kFooter);
    lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(list_, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_style_bg_color(list_, lv_color_hex(0x737573), LV_PART_SCROLLBAR);
    lv_obj_set_style_width(list_, 2, LV_PART_SCROLLBAR);

    // Footer: key hints or status messages.
    footer_ = label(screen_, "", &lv_font_montserrat_10, kTextGrey);
    lv_label_set_recolor(footer_, true);
    lv_obj_set_size(footer_, kWidth - 12, 13);  // one line; longer text is cut with "..."
    lv_label_set_long_mode(footer_, LV_LABEL_LONG_DOT);
    lv_obj_align(footer_, LV_ALIGN_BOTTOM_LEFT, 6, -2);

    lv_screen_load(screen_);
    platform::set_global_key_listener(key_listener, this);
    reload();
}

void AllAppsScreen::reload() {
    std::string warnings;
    apps_ = model::load_catalog(model::default_paths(), &warnings);
    if (!warnings.empty()) LOG_WARN("catalog: {}", warnings);
    LOG_INFO("catalog: {} apps", apps_.size());
    rebuild_rows();
    select(selected_ < static_cast<int>(apps_.size()) ? selected_ : 0);
}

void AllAppsScreen::rebuild_rows() {
    lv_obj_clean(list_);
    rows_.clear();
    for (const auto& app : apps_) {
        auto* row = plain_obj(list_);
        lv_obj_set_size(row, kWidth, kRowHeight);
        lv_obj_set_style_bg_color(row, lv_color_hex(kSelectGrey), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);

        // Icons: stock ones are 80-256 px. Bigger files (one Store app ships 1254x1254) would cost
        // ~6 MB per decode on a 352 MiB device, so those get a lettered placeholder instead.
        const std::string src = app.icon_path.empty() ? std::string() : "A:" + app.icon_path;
        lv_image_header_t header{};
        const bool icon_ok = !src.empty() &&
                             lv_image_decoder_get_info(src.c_str(), &header) == LV_RESULT_OK &&
                             header.w > 0 && header.w <= kMaxIconPx && header.h <= kMaxIconPx;
        if (icon_ok) {
            auto* icon = lv_image_create(row);
            lv_image_set_src(icon, src.c_str());
            lv_image_set_scale(icon, static_cast<uint32_t>(256 * kIconSize / header.w));
            lv_obj_set_size(icon, kIconSize, kIconSize);
            lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_CENTER);
            lv_obj_align(icon, LV_ALIGN_LEFT_MID, 6, 0);
        } else {
            auto* box = plain_obj(row);
            lv_obj_set_size(box, kIconSize, kIconSize);
            lv_obj_set_style_radius(box, 5, 0);
            lv_obj_set_style_bg_color(box, lv_color_hex(0x414441), 0);
            lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
            lv_obj_align(box, LV_ALIGN_LEFT_MID, 6, 0);
            const char letter[2] = {app.name.empty() ? '?' : app.name[0], '\0'};
            auto* l = label(box, letter, &lv_font_montserrat_14, kTextWhite);
            lv_obj_center(l);
        }

        const bool dim = !app.runnable();
        auto* name = label(row, app.name.c_str(), &lv_font_montserrat_14, dim ? kTextGrey : kTextWhite);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_width(name, 170);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 6 + kIconSize + 8, 0);

        const char* badge = badge_text(app);
        if (*badge) {
            auto* b = label(row, badge, &lv_font_montserrat_10, app.enabled ? kTextGrey : kHiddenOrange);
            lv_obj_align(b, LV_ALIGN_RIGHT_MID, -8, 0);
        }
        rows_.push_back(row);
    }
    if (apps_.empty()) {
        auto* empty = label(list_, "No apps found", &lv_font_montserrat_14, kTextGrey);
        lv_obj_set_style_pad_all(empty, 8, 0);
    }
}

void AllAppsScreen::select(int index) {
    if (apps_.empty()) {
        lv_label_set_text(count_label_, "0");
        show_footer_hint();
        return;
    }
    const int count = static_cast<int>(apps_.size());
    index = ((index % count) + count) % count;
    if (selected_ >= 0 && selected_ < static_cast<int>(rows_.size())) {
        lv_obj_set_style_bg_opa(rows_[selected_], LV_OPA_TRANSP, 0);
    }
    selected_ = index;
    lv_obj_set_style_bg_opa(rows_[selected_], LV_OPA_COVER, 0);
    lv_obj_scroll_to_view(rows_[selected_], LV_ANIM_OFF);
    lv_label_set_text_fmt(count_label_, "%d/%d", selected_ + 1, count);
    show_footer_hint();
}

void AllAppsScreen::move(int delta) {
    const int last = static_cast<int>(apps_.size()) - 1;
    int target = selected_ + delta;
    if (delta > 1 || delta < -1) {  // paging stops at the ends; single steps wrap around
        target = target < 0 ? 0 : (target > last ? last : target);
    }
    select(target);
}

void AllAppsScreen::show_footer_hint() {
    // The same four hints for every app; an action that doesn't apply to the selected app is dimmed
    // (pressing it then says why).
    const bool any = !apps_.empty();
    const bool can_run = any && apps_[selected_].runnable();
    const bool can_switch = any && apps_[selected_].switchable;
    auto part = [](bool on, const char* key, const char* word) {
        return std::string(on ? "#31ce31 " : "#4a4a4a ") + key + "# " + (on ? "" : "#4a4a4a ") + word +
               (on ? "" : "#");
    };
    const std::string text = part(can_run, "Enter", "run") + "  " + part(can_switch, "Space", "show/hide") + "  " +
                             part(any, "F/X", "move") + "  " + part(true, "hold ESC", "quit");
    lv_label_set_text(footer_, text.c_str());
    lv_obj_set_style_text_color(footer_, lv_color_hex(kTextGrey), 0);
}

void AllAppsScreen::show_message(const std::string& text, lv_color_t color) {
    lv_label_set_text(footer_, text.c_str());
    lv_obj_set_style_text_color(footer_, color, 0);
}

void AllAppsScreen::run_selected() {
    if (apps_.empty()) return;
    const auto app = apps_[selected_];  // copy: reload() below replaces apps_
    if (!app.runnable()) {
        show_message(app.terminal ? app.name + " runs in a terminal: open it from home"
                                  : app.name + " is part of the launcher: open it from home",
                     lv_color_hex(kHiddenOrange));
        return;
    }

    LOG_INFO("running {}: {}", app.name, app.exec);
    show_message("Starting " + app.name + "...", lv_color_hex(kTitleYellow));
    lv_refr_now(nullptr);

    // Hand the screen over: no LVGL timers (so no flushes) until the child exits.
    lv_timer_enable(false);
    const auto result = platform::run_blocking(app.exec);
    lv_timer_enable(true);

    platform::drain_key_input();
    reload();  // the app may have changed what's installed
    lv_obj_invalidate(screen_);
    lv_refr_now(nullptr);

    char text[160];
    if (!result.started) {
        std::snprintf(text, sizeof(text), "%s", result.error.c_str());
        show_message(text, lv_color_hex(kErrorRed));
    } else if (result.exit_code != 0) {
        std::snprintf(text, sizeof(text), "%s exited with code %d%s%s", app.name.c_str(), result.exit_code,
                      result.error.empty() ? "" : ": ", result.error.c_str());
        show_message(text, lv_color_hex(kHiddenOrange));
    }
    LOG_INFO("{} returned: started={} code={}", app.name, result.started, result.exit_code);
}

void AllAppsScreen::toggle_selected() {
    if (apps_.empty()) return;
    auto& app = apps_[selected_];
    if (app.config_key.empty()) return;
    if (app.builtin && !app.switchable) {
        show_message(app.name + " is always on home", lv_color_hex(kHiddenOrange));
        return;
    }
    if (!app.switchable) {
        // The launcher treats Store-installed apps as always-on and ignores their switch.
        show_message("The stock launcher always shows Store apps",
                     lv_color_hex(kHiddenOrange));
        return;
    }
    const bool show = !app.enabled;
    std::string error;
    if (!model::set_app_enabled(model::default_paths().config_json, app.config_key, show, &error)) {
        LOG_WARN("toggle {} failed: {}", app.name, error);
        show_message(error, lv_color_hex(kErrorRed));
        return;
    }
    LOG_INFO("{} -> {} ({})", app.name, show ? "shown" : "hidden", app.config_key);
    launcher_restart_needed_ = true;
    const std::string name = app.name;
    const int keep = selected_;
    reload();  // re-reads the config we just wrote, so the row shows what's really on disk
    select(keep);
    show_message(name + (show ? " shown" : " hidden") + " on home: applies when you quit",
                 lv_color_hex(kTitleYellow));
}

bool AllAppsScreen::key_listener(uint32_t key, const char*, bool long_pressed, void* user_data) {
    auto* self = static_cast<AllAppsScreen*>(user_data);
    return self && self->handle_key(key, long_pressed);
}

bool AllAppsScreen::handle_key(uint32_t key, bool long_pressed) {
    if (key == LV_KEY_ESC) {
        if (long_pressed) quit_requested_ = true;
        else show_message("Hold ESC to exit", lv_color_hex(kTitleYellow));
        return true;
    }
    if (long_pressed) return true;  // no auto-repeat: one step per press

    switch (key) {
        case LV_KEY_UP:
        case 'f':
            move(-1);
            return true;
        case LV_KEY_DOWN:
        case 'x':
            move(1);
            return true;
        case LV_KEY_LEFT:
        case 'z':
            move(-kPageRows);
            return true;
        case LV_KEY_RIGHT:
        case 'c':
            move(kPageRows);
            return true;
        case LV_KEY_ENTER:
            run_selected();
            return true;
        case ' ':
            toggle_selected();
            return true;
        default:
            return false;
    }
}

} // namespace view
