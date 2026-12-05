/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "app_catalog.h"
#include "app_removal.h"
#include "lvgl.h"
#include "modal.h"

#include <filesystem>
#include <string>
#include <vector>

namespace view {

// One full-screen list of every launcher app, styled like the stock launcher (black, yellow title,
// grey selection bar, key-hint footer).
class AllAppsScreen {
public:
    AllAppsScreen();
    ~AllAppsScreen();
    AllAppsScreen(const AllAppsScreen&) = delete;
    AllAppsScreen& operator=(const AllAppsScreen&) = delete;

    void build();
    bool quit_requested() const { return quit_requested_; }
    // True once a show/hide switch was written or an app was deleted: the launcher must restart to
    // pick either up.
    bool launcher_restart_needed() const { return launcher_restart_needed_; }

private:
    // What the keys mean right now: the list, or one of the delete dialogs over it.
    enum class Mode {
        List,
        ConfirmDelete,  // "Delete X?" - Enter goes ahead, ESC cancels
        Password,       // typing the device password the removal needs
    };

    static bool key_listener(uint32_t key, const char* name, bool long_pressed, void* user_data);
    bool handle_key(uint32_t key, bool long_pressed);
    bool handle_list_key(uint32_t key);
    bool handle_confirm_key(uint32_t key);
    bool handle_password_key(uint32_t key);

    void reload();
    void rebuild_rows();
    void select(int index);
    void move(int delta);
    void run_selected();
    void toggle_selected();

    // Delete: work out the plan, confirm it, get root, then do it.
    void begin_delete();
    void ask_for_password();
    void perform_delete();
    bool remove_package(std::string* error);
    bool remove_files(const std::filesystem::path& trash_dir, std::string* error);
    void record_removal(const std::string& trash_dir);
    void cancel_dialog(const std::string& message);

    void show_footer_hint();
    void show_message(const std::string& text, lv_color_t color);

    std::vector<model::AppEntry> apps_;
    std::vector<lv_obj_t*> rows_;
    int selected_ = 0;
    bool quit_requested_ = false;
    bool launcher_restart_needed_ = false;

    Mode mode_ = Mode::List;
    Modal dialog_;
    model::AppEntry pending_app_;    // the app the open dialog is about
    model::RemovalPlan pending_;     // and what deleting it would do
    std::string pending_stamp_;      // one UTC stamp per deletion: trash folder name and log line

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* count_label_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* footer_ = nullptr;
};

} // namespace view
