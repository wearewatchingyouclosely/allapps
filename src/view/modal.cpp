/*
 * SPDX-License-Identifier: MIT
 */

#include "modal.h"

#include "launcher_style.h"

namespace view {
namespace {

constexpr int32_t kBoxMargin = 7;
constexpr int32_t kBoxPad = 7;
constexpr int32_t kMaxBullets = 28;  // what fits on one line; longer passwords still work

lv_obj_t* modal_label(lv_obj_t* parent, const char* text, const lv_font_t* font, uint32_t color) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_width(label, kWidth - 2 * (kBoxMargin + kBoxPad));
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    return label;
}

} // namespace

Modal::~Modal() {
    close();
}

void Modal::open(lv_obj_t* parent, const std::string& title, const std::vector<std::string>& lines,
                 const std::string& hint, bool password_field) {
    close();
    if (!parent) return;

    // Dim the list behind the box so it's obvious the keys now belong to the dialog.
    overlay_ = lv_obj_create(parent);
    lv_obj_remove_style_all(overlay_);
    lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(overlay_, 0, 0);
    lv_obj_set_size(overlay_, kWidth, kHeight);
    lv_obj_set_style_bg_color(overlay_, lv_color_hex(kBlack), 0);
    lv_obj_set_style_bg_opa(overlay_, LV_OPA_80, 0);

    box_ = lv_obj_create(overlay_);
    lv_obj_remove_style_all(box_);
    lv_obj_remove_flag(box_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(box_, kBoxMargin, kBoxMargin);
    lv_obj_set_size(box_, kWidth - 2 * kBoxMargin, kHeight - 2 * kBoxMargin);
    lv_obj_set_style_bg_color(box_, lv_color_hex(kPanelGrey), 0);
    lv_obj_set_style_bg_opa(box_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(box_, lv_color_hex(kBorderGrey), 0);
    lv_obj_set_style_border_width(box_, 1, 0);
    lv_obj_set_style_radius(box_, 6, 0);
    lv_obj_set_style_pad_all(box_, kBoxPad, 0);
    lv_obj_set_flex_flow(box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(box_, 3, 0);

    modal_label(box_, title.c_str(), &lv_font_montserrat_16, kTitleYellow);
    for (const auto& line : lines) modal_label(box_, line.c_str(), &lv_font_montserrat_12, kTextWhite);

    if (password_field) {
        field_ = modal_label(box_, "", &lv_font_montserrat_14, kTextWhite);
        refresh_field();
    }

    status_ = modal_label(box_, "", &lv_font_montserrat_10, kTextGrey);

    // The hint sits at the bottom of the box, out of the flex flow, like the launcher's footers.
    auto* hint_label = modal_label(box_, "", &lv_font_montserrat_10, kTextGrey);
    lv_label_set_recolor(hint_label, true);  // before the text, or the markup is shown as-is
    lv_label_set_text(hint_label, hint.c_str());
    lv_obj_add_flag(hint_label, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align(hint_label, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

void Modal::close() {
    password_.assign(password_.size(), '\0');  // don't leave it lying in the heap
    password_.clear();
    if (overlay_) lv_obj_delete(overlay_);
    overlay_ = nullptr;
    box_ = nullptr;
    status_ = nullptr;
    field_ = nullptr;
}

void Modal::set_status(const std::string& text, uint32_t color) {
    if (!status_) return;
    lv_label_set_text(status_, text.c_str());
    lv_obj_set_style_text_color(status_, lv_color_hex(color), 0);
}

void Modal::type(char character) {
    if (!field_ || static_cast<unsigned char>(character) < 0x20) return;
    password_.push_back(character);
    refresh_field();
}

void Modal::backspace() {
    if (!field_ || password_.empty()) return;
    password_.pop_back();
    refresh_field();
}

void Modal::refresh_field() {
    if (!field_) return;
    if (password_.empty()) {
        lv_label_set_text(field_, "_");
        lv_obj_set_style_text_color(field_, lv_color_hex(kTextGrey), 0);
        return;
    }
    const size_t shown = password_.size() > kMaxBullets ? kMaxBullets : password_.size();
    std::string bullets(shown, '*');
    if (password_.size() > kMaxBullets) bullets += "...";
    lv_label_set_text(field_, bullets.c_str());
    lv_obj_set_style_text_color(field_, lv_color_hex(kTextWhite), 0);
}

} // namespace view
