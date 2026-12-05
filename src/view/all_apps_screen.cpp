/*
 * SPDX-License-Identifier: MIT
 */

#include "all_apps_screen.h"

#include "app_runner.h"
#include "launcher_style.h"
#include "linux_input.h"
#include "logger.h"
#include "privileged.h"

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace view {
namespace {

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
    // One fixed hint line for every app. Pressing a key that doesn't apply to the selected app shows why.
    lv_label_set_text(footer_,
                      "#31ce31 Enter# run  #31ce31 Space# hide  #31ce31 D# delete  "
                      "#31ce31 F/X# move  #31ce31 hold ESC# quit");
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

// ---------------------------------------------------------------------------------------------
// Deleting an app
// ---------------------------------------------------------------------------------------------

void AllAppsScreen::begin_delete() {
    if (apps_.empty()) return;
    const auto app = apps_[selected_];

    if (const auto refusal = model::removal_refusal(app); !refusal.empty()) {
        show_message(refusal, lv_color_hex(kHiddenOrange));
        return;
    }

    // dpkg-query and the apt dry run below take a second or two on this device, with the UI frozen
    // while they run, so say what's happening first.
    show_message("Checking what " + app.name + " installed...", lv_color_hex(kTextGrey));
    lv_refr_now(nullptr);

    const auto paths = model::default_paths();
    const auto query = model::owner_query_paths(app, paths.app_root);
    std::vector<std::string> argv = {"/usr/bin/dpkg-query", "-S"};
    argv.insert(argv.end(), query.begin(), query.end());
    const auto owners_result = platform::capture(argv);  // read-only: no root needed
    if (!owners_result.started) {
        show_message("can't ask dpkg who owns " + app.name + ": " + owners_result.error,
                     lv_color_hex(kErrorRed));
        return;
    }
    // dpkg-query exits non-zero when any path is unmatched but still prints the ones it did match,
    // which is exactly the case for a hand-copied app.
    auto plan = model::plan_removal(app, paths, model::parse_dpkg_owners(owners_result.output));
    if (!plan.refusal.empty()) {
        show_message(plan.refusal, lv_color_hex(kHiddenOrange));
        return;
    }

    std::vector<std::string> lines;
    if (plan.kind == model::RemovalKind::Package) {
        const auto version = platform::capture({"/usr/bin/dpkg-query", "-W", "-f=${Version}", plan.package});
        if (version.ok()) plan.package_version = version.output;

        // Dry run first: apt may want to take other packages with it, and the user should see that
        // before anything is removed.
        const auto simulated = platform::capture({"/usr/bin/apt-get", "-s", "-q", "remove", plan.package});
        if (!simulated.ok()) {
            LOG_WARN("apt-get -s remove {} failed: {}", plan.package, simulated.output);
            show_message("apt can't remove " + plan.package + " (see the log)", lv_color_hex(kErrorRed));
            return;
        }
        plan.also_removes = model::parse_apt_removals(simulated.output, plan.package);
        for (const auto& extra : plan.also_removes) {
            if (model::is_protected_package(extra)) {
                show_message("removing " + plan.package + " would take " + extra + " with it",
                             lv_color_hex(kErrorRed));
                return;
            }
        }

        lines.push_back("Removes the package " + plan.package +
                        (plan.package_version.empty() ? "" : " " + plan.package_version) + ".");
        if (!plan.also_removes.empty()) {
            std::string extras;
            for (const auto& name : plan.also_removes) extras += (extras.empty() ? "" : ", ") + name;
            lines.push_back("Also removes: " + extras);
        }
        lines.push_back("Reinstall later from the Store or with apt-get install.");
    } else {
        lines.push_back("No package owns it, so " + std::to_string(plan.files.size()) +
                        " file(s) move to the trash:");
        for (const auto& file : plan.files)
            lines.push_back("  " + std::filesystem::path(file).filename().string());
        lines.push_back("~/.local/share/allapps/trash");
    }

    pending_app_ = app;
    pending_ = std::move(plan);
    mode_ = Mode::ConfirmDelete;
    dialog_.open(screen_, "Delete " + app.name + "?", lines,
                 "#31ce31 Enter# delete  #31ce31 ESC# cancel", false);
}

void AllAppsScreen::ask_for_password() {
    if (platform::sudo_ready()) {  // sudo still has us authenticated from a moment ago
        perform_delete();
        return;
    }
    mode_ = Mode::Password;
    dialog_.open(screen_, "Device password",
                 {"Deleting " + pending_app_.name + " needs root.",
                  "Type the password for user pi:"},
                 "#31ce31 Enter# delete  #31ce31 ESC# cancel", true);
}

void AllAppsScreen::perform_delete() {
    const auto name = pending_app_.name;
    dialog_.set_status("Removing " + name + "...", kTitleYellow);
    lv_refr_now(nullptr);

    pending_stamp_ = model::removal_stamp(std::time(nullptr));
    std::string error;
    std::string trash_dir;
    bool done = false;
    if (pending_.kind == model::RemovalKind::Package) {
        done = remove_package(&error);
    } else {
        const auto dir = model::trash_dir_for(pending_app_, pending_stamp_);
        trash_dir = dir.string();
        done = remove_files(dir, &error);
    }

    if (!done) {
        LOG_WARN("deleting {} failed: {}", name, error);
        dialog_.set_status(error, kErrorRed);
        lv_refr_now(nullptr);
        // Leave the dialog up with the reason; ESC closes it. Nothing was changed.
        mode_ = Mode::ConfirmDelete;
        return;
    }

#if USE_DESKTOP
    // The simulator's sudo is a stub, so nothing was removed: don't write a journal entry for it.
    LOG_INFO("simulator: {} was not really deleted", name);
#else
    record_removal(trash_dir);
    // The launcher may still have a Settings -> Launcher switch for an app that no longer exists.
    if (!pending_app_.config_key.empty() && !pending_app_.builtin) {
        std::string ignored;
        model::set_app_enabled(model::default_paths().config_json, pending_app_.config_key, true,
                               &ignored);
    }
    platform::sudo_invalidate();  // done with root
    launcher_restart_needed_ = true;
    LOG_INFO("deleted {}", name);
#endif

    dialog_.close();
    mode_ = Mode::List;
    const int keep = selected_;
    reload();
    select(keep);
#if USE_DESKTOP
    show_message("simulator: " + name + " was not deleted", lv_color_hex(kHiddenOrange));
#else
    show_message(name + " deleted: home updates when you quit", lv_color_hex(kTitleYellow));
#endif
}

bool AllAppsScreen::remove_package(std::string* error) {
    // DEBIAN_FRONTEND: our stdin is already closed, so a prerm that tried to ask something would
    // fail rather than hang, but say it outright. sudo resets the environment, hence `env`.
    const auto result = platform::sudo_run({"/usr/bin/env", "DEBIAN_FRONTEND=noninteractive",
                                            "/usr/bin/apt-get", "-y", "remove", pending_.package},
                                           dialog_.password());
    if (result.ok()) return true;
    if (error) {
        // apt's last line is the useful one ("Unable to lock", "dpkg was interrupted", ...).
        const auto last = result.output.rfind('\n');
        *error = !result.started ? result.error
                 : result.output.empty()
                     ? "apt-get remove failed (code " + std::to_string(result.exit_code) + ")"
                     : result.output.substr(last == std::string::npos ? 0 : last + 1);
    }
    LOG_WARN("apt-get remove {} (code {}): {}", pending_.package, result.exit_code, result.output);
    return false;
}

bool AllAppsScreen::remove_files(const std::filesystem::path& dir, std::string* error) {
#if !USE_DESKTOP
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);  // under our own HOME, no root needed
    if (ec) {
        if (error) *error = "can't make " + dir.string() + ": " + ec.message();
        return false;
    }
#endif
    // Moved, not deleted: /usr/share and HOME are the same filesystem here, so this is instant and
    // the app can be put back by hand. Root is only needed because /usr/share is root-owned.
    std::vector<std::string> argv = {"/usr/bin/mv", "-f"};
    argv.insert(argv.end(), pending_.files.begin(), pending_.files.end());
    argv.push_back(dir.string());
    const auto result = platform::sudo_run(argv, dialog_.password());
    if (result.ok()) return true;
    if (error) {
        *error = !result.started ? result.error
                 : result.output.empty() ? "mv failed (code " + std::to_string(result.exit_code) + ")"
                                         : result.output;
    }
    LOG_WARN("moving {}'s files to the trash (code {}): {}", pending_app_.name, result.exit_code,
             result.output);
    return false;
}

void AllAppsScreen::record_removal(const std::string& trash_dir) {
    const auto path = model::removal_journal_path();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream log(path, std::ios::app);
    if (!log) {
        LOG_WARN("can't write {}", path.string());
        return;
    }
    log << model::journal_line(pending_stamp_, pending_app_, pending_, trash_dir) << '\n';
}

void AllAppsScreen::cancel_dialog(const std::string& message) {
    dialog_.close();
    mode_ = Mode::List;
    pending_ = {};
    show_message(message, lv_color_hex(kTextGrey));
}

bool AllAppsScreen::key_listener(uint32_t key, const char*, bool long_pressed, void* user_data) {
    auto* self = static_cast<AllAppsScreen*>(user_data);
    return self && self->handle_key(key, long_pressed);
}

bool AllAppsScreen::handle_key(uint32_t key, bool long_pressed) {
    // Hold ESC always quits, dialog or not: it's the device-wide way out, and the launcher's own
    // watchdog kills us on it anyway.
    if (long_pressed) {
        if (key == LV_KEY_ESC) quit_requested_ = true;
        return true;  // no auto-repeat: one step per press
    }

    switch (mode_) {
        case Mode::ConfirmDelete:
            return handle_confirm_key(key);
        case Mode::Password:
            return handle_password_key(key);
        case Mode::List:
            break;
    }
    return handle_list_key(key);
}

bool AllAppsScreen::handle_list_key(uint32_t key) {
    switch (key) {
        case LV_KEY_ESC:
            show_message("Hold ESC to exit", lv_color_hex(kTitleYellow));
            return true;
        case LV_KEY_UP:
        case 'f':
        case 'F':
            move(-1);
            return true;
        case LV_KEY_DOWN:
        case 'x':
        case 'X':
            move(1);
            return true;
        case LV_KEY_LEFT:
        case 'z':
        case 'Z':
            move(-kPageRows);
            return true;
        case LV_KEY_RIGHT:
        case 'c':
        case 'C':
            move(kPageRows);
            return true;
        case LV_KEY_ENTER:
            run_selected();
            return true;
        case ' ':
            toggle_selected();
            return true;
        case 'd':
        case 'D':
            begin_delete();
            return true;
        default:
            return false;
    }
}

bool AllAppsScreen::handle_confirm_key(uint32_t key) {
    if (key == LV_KEY_ENTER) {
        ask_for_password();
        return true;
    }
    if (key == LV_KEY_ESC) {
        cancel_dialog(pending_app_.name + " kept");
        return true;
    }
    return true;  // the dialog owns every other key while it's open
}

bool AllAppsScreen::handle_password_key(uint32_t key) {
    if (key == LV_KEY_ESC) {
        cancel_dialog(pending_app_.name + " kept");
        return true;
    }
    if (key == LV_KEY_BACKSPACE) {
        dialog_.backspace();
        return true;
    }
    if (key == LV_KEY_ENTER) {
        std::string error;
        dialog_.set_status("Checking...", kTextGrey);
        lv_refr_now(nullptr);
        if (!platform::sudo_authenticate(dialog_.password(), &error)) {
            LOG_WARN("sudo authentication failed: {}", error);
            dialog_.set_status(error, kErrorRed);
            return true;  // stay on the field so it can be typed again
        }
        perform_delete();
        return true;
    }
    if (key >= 0x20 && key < 0x7f) {
        dialog_.type(static_cast<char>(key));
        return true;
    }
    return true;
}

} // namespace view
