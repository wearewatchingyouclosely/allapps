/*
 * SPDX-License-Identifier: MIT
 *
 * A one-at-a-time dialog over the list: the "delete this app?" confirmation and the password field
 * the removal needs. Styled like the launcher's own panels, and sized for the 320x170 screen.
 */

#pragma once

#include "lvgl.h"

#include <string>
#include <vector>

namespace view {

class Modal {
public:
    Modal() = default;
    ~Modal();
    Modal(const Modal&) = delete;
    Modal& operator=(const Modal&) = delete;

    // Replaces whatever was open. `lines` is the body, one label each, wrapped and clipped to the
    // box; `hint` is the key-hint line and may use LVGL recolor markup.
    void open(lv_obj_t* parent, const std::string& title, const std::vector<std::string>& lines,
              const std::string& hint, bool password_field);
    void close();
    bool is_open() const { return overlay_ != nullptr; }
    bool has_password_field() const { return field_ != nullptr; }

    // Status line under the body: errors, progress.
    void set_status(const std::string& text, uint32_t color);

    // Password editing. The text is only held here until the caller hands it to sudo, and is wiped
    // when the dialog closes.
    void type(char character);
    void backspace();
    const std::string& password() const { return password_; }

private:
    void refresh_field();

    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* box_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* field_ = nullptr;
    std::string password_;
};

} // namespace view
