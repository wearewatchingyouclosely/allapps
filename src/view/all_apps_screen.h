/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "app_catalog.h"
#include "lvgl.h"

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
    // True once a show/hide switch was written: the launcher must restart to pick it up.
    bool launcher_restart_needed() const { return launcher_restart_needed_; }

private:
    static bool key_listener(uint32_t key, const char* name, bool long_pressed, void* user_data);
    bool handle_key(uint32_t key, bool long_pressed);

    void reload();
    void rebuild_rows();
    void select(int index);
    void move(int delta);
    void run_selected();
    void toggle_selected();
    void show_footer_hint();
    void show_message(const std::string& text, lv_color_t color);

    std::vector<model::AppEntry> apps_;
    std::vector<lv_obj_t*> rows_;
    int selected_ = 0;
    bool quit_requested_ = false;
    bool launcher_restart_needed_ = false;

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* count_label_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* footer_ = nullptr;
};

} // namespace view
