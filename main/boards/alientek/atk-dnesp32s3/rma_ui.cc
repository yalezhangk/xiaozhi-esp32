#include "rma_ui.h"

#include "qrcodegen.h"
#include "src/misc/cache/instance/lv_image_cache.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <material_symbols.h>

LV_FONT_DECLARE(font_noto_sans_basic_30_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);

namespace rma_demo {
namespace {
enum class Word {
    Overview,
    Thermal,
    Detail,
    History,
    Passport,
    Summary,
    Loading,
    Unavailable,
    Fallback,
    Brand
};
const char* Tr(Word word, bool en) {
    constexpr const char* zh[] = {"RM AirSet 概览",  "电缆三相测温",       "测点详情",
                                  "历史趋势",        "电子二维码",         "业务摘要",
                                  "正在加载数据…",   "数据不可用，请重试", "备用数据 / 历史不可用",
                                  "数字化中压开关柜"};
    constexpr const char* english[] = {"Operating overview",
                                       "Cable temperatures",
                                       "Point detail",
                                       "History",
                                       "Passport QR",
                                       "Business summary",
                                       "Loading data...",
                                       "Data unavailable. Retry.",
                                       "Fallback / history unavailable",
                                       "Digital MV switchgear"};
    return (en ? english : zh)[static_cast<size_t>(word)];
}
std::string Value(const cJSON* object, const char* key, const char* suffix = "", int decimals = 1) {
    const auto item = Item(object, key);
    if (!cJSON_IsNumber(item) || !std::isfinite(item->valuedouble))
        return "--";
    char text[64];
    std::snprintf(text, sizeof(text), "%.*f%s", decimals, item->valuedouble, suffix);
    return text;
}
void Plain(lv_obj_t* object) {
    lv_obj_remove_style_all(object);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
}
}  // namespace

void UiView::Create(lv_obj_t* parent) {
    root_ = lv_obj_create(parent);
    Plain(root_);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_size(root_, 320, 240);
    lv_obj_set_style_bg_color(root_, lv_color_hex(0x080F13), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    header_ = lv_obj_create(root_);
    Plain(header_);
    lv_obj_set_size(header_, 320, 24);
    lv_obj_set_style_bg_color(header_, lv_color_hex(0x080F13), 0);
    lv_obj_set_style_bg_opa(header_, LV_OPA_COVER, 0);
    brand_label_ = lv_label_create(header_);
    lv_obj_set_pos(brand_label_, 8, 2);
    lv_obj_set_width(brand_label_, 155);
    lv_obj_set_style_transform_pivot_x(brand_label_, 0, 0);
    lv_obj_set_style_transform_pivot_y(brand_label_, 0, 0);
    lv_obj_set_style_transform_scale(brand_label_, 180, 0);
    lv_obj_set_style_text_color(brand_label_, lv_color_hex(0xF4F7F6), 0);
    lv_label_set_text(brand_label_, "RM AirSet");
    ai_label_ = lv_label_create(root_);
    lv_obj_set_pos(ai_label_, 170, 3);
    lv_obj_set_width(ai_label_, 110);
    lv_label_set_long_mode(ai_label_, LV_LABEL_LONG_CLIP);
    wifi_label_ = lv_label_create(header_);
    lv_obj_set_pos(wifi_label_, 286, 1);
    lv_obj_set_style_text_color(wifi_label_, lv_color_hex(0xA9B9BE), 0);
    auto rule = lv_obj_create(header_);
    Plain(rule);
    lv_obj_set_pos(rule, 0, 23);
    lv_obj_set_size(rule, 320, 1);
    lv_obj_set_style_bg_color(rule, lv_color_hex(0x304343), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    title_ = lv_label_create(root_);
    lv_obj_set_pos(title_, 10, 8);
    lv_obj_set_width(title_, 300);
    lv_label_set_long_mode(title_, LV_LABEL_LONG_CLIP);
    unit_label_ = lv_label_create(root_);
    lv_obj_set_pos(unit_label_, 278, 8);
    lv_obj_set_width(unit_label_, 35);
    lv_obj_set_style_text_font(unit_label_, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(unit_label_, lv_color_hex(0xA9B9BE), 0);
    lv_label_set_text(unit_label_, "°C");
    lv_obj_add_flag(unit_label_, LV_OBJ_FLAG_HIDDEN);
    body_ = lv_obj_create(root_);
    Plain(body_);
    lv_obj_set_pos(body_, 8, 35);
    lv_obj_set_size(body_, 304, 190);
    lv_obj_set_style_bg_color(body_, lv_color_hex(0x080F13), 0);
    lv_obj_set_style_bg_opa(body_, LV_OPA_COVER, 0);
    CreateOverview();
    for (size_t i = 0; i < page_dots_.size(); ++i) {
        page_dots_[i] = lv_obj_create(root_);
        Plain(page_dots_[i]);
        lv_obj_set_pos(page_dots_[i], 111 + static_cast<int>(i) * 11, 233);
        lv_obj_set_size(page_dots_[i], 4, 4);
        lv_obj_set_style_radius(page_dots_[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(page_dots_[i], LV_OPA_COVER, 0);
    }
    lv_obj_move_foreground(ai_label_);
    qr_pixels_.resize(185 * 185 * 2);
    standby_ = lv_obj_create(parent);
    Plain(standby_);
    lv_obj_set_size(standby_, 320, 240);
    lv_obj_set_style_bg_color(standby_, lv_color_hex(0x080F13), 0);
    lv_obj_set_style_bg_opa(standby_, LV_OPA_COVER, 0);
    auto label = [this](const char* value, int x, int y, int width, uint32_t color) {
        auto object = lv_label_create(standby_);
        lv_obj_set_pos(object, x, y);
        lv_obj_set_width(object, width);
        lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
        lv_label_set_text(object, value);
        return object;
    };
    label("RM AirSet", 8, 6, 110, 0xF4F7F6);
    standby_status_ = label("AI 离线", 214, 6, 98, 0xA9B9BE);
    auto ring = lv_obj_create(standby_);
    Plain(ring);
    lv_obj_set_pos(ring, 120, 30);
    lv_obj_set_size(ring, 80, 80);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(0x3DCD58), 0);
    // Draw at native size: font bearings must not shift the microphone off-center.
    auto mic = lv_obj_create(standby_);
    Plain(mic);
    lv_obj_set_pos(mic, 141, 46);
    lv_obj_set_size(mic, 38, 48);
    auto capsule = lv_obj_create(mic);
    Plain(capsule);
    lv_obj_set_pos(capsule, 9, 0);
    lv_obj_set_size(capsule, 20, 32);
    lv_obj_set_style_radius(capsule, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(capsule, 3, 0);
    lv_obj_set_style_border_color(capsule, lv_color_hex(0x3DCD58), 0);
    auto cradle = lv_arc_create(mic);
    lv_obj_remove_style_all(cradle);
    lv_obj_remove_flag(cradle, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(cradle, 0, 3);
    lv_obj_set_size(cradle, 38, 38);
    lv_arc_set_bg_angles(cradle, 0, 180);
    lv_obj_set_style_arc_width(cradle, 3, LV_PART_MAIN);
    lv_obj_set_style_arc_color(cradle, lv_color_hex(0x3DCD58), LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(cradle, true, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(cradle, LV_OPA_TRANSP, LV_PART_INDICATOR);
    for (int i = 0; i < 2; ++i) {
        auto support = lv_obj_create(mic);
        Plain(support);
        lv_obj_set_pos(support, i == 0 ? 17 : 9, i == 0 ? 39 : 45);
        lv_obj_set_size(support, i == 0 ? 4 : 20, i == 0 ? 8 : 3);
        lv_obj_set_style_radius(support, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(support, lv_color_hex(0x3DCD58), 0);
        lv_obj_set_style_bg_opa(support, LV_OPA_COVER, 0);
    }
    standby_hint_ = label("请说唤醒词", 8, 118, 304, 0xA9B9BE);
    standby_title_ = label("Hi, 百应", 20, 142, 280, 0xF4F7F6);
    standby_tagline_ = label("AI 智能运维助手", 20, 184, 280, 0x3DCD58);
    standby_footer_ = label("等待唤醒", 85, 213, 150, 0xA9B9BE);
    lv_obj_add_flag(standby_, LV_OBJ_FLAG_HIDDEN);

    // Local demonstration only; this page never grants device operation authority.
    permission_ = lv_obj_create(root_);
    Plain(permission_);
    lv_obj_set_pos(permission_, 0, 24);
    lv_obj_set_size(permission_, 320, 216);
    lv_obj_set_style_bg_color(permission_, lv_color_hex(0x080F13), 0);
    lv_obj_set_style_bg_opa(permission_, LV_OPA_COVER, 0);
    auto frame = lv_obj_create(permission_);
    Plain(frame);
    lv_obj_set_pos(frame, 46, 2);
    lv_obj_set_size(frame, 228, 172);
    lv_obj_set_style_bg_color(frame, lv_color_hex(0x102023), 0);
    lv_obj_set_style_bg_opa(frame, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(frame, 2, 0);
    lv_obj_set_style_border_color(frame, lv_color_hex(0x3DCD58), 0);
    permission_image_object_ = lv_image_create(frame);
    lv_obj_set_pos(permission_image_object_, 2, 2);
    lv_obj_add_flag(permission_image_object_, LV_OBJ_FLAG_HIDDEN);
    permission_status_ = lv_label_create(permission_);
    lv_obj_set_pos(permission_status_, 8, 174);
    lv_obj_set_width(permission_status_, 304);
    lv_label_set_long_mode(permission_status_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(permission_status_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_recolor(permission_status_, true);
    lv_obj_set_style_text_color(permission_status_, lv_color_hex(0x3DCD58), 0);
    lv_label_set_text(permission_status_, "权限识别中...");
    lv_obj_add_flag(permission_, LV_OBJ_FLAG_HIDDEN);
}

void UiView::ShowPermission(const lv_font_t* text_font) {
    HideStandby();
    Hide(false);
    // Camera preview owns the complete business area below the brand/status header.
    lv_obj_add_flag(title_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(unit_label_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(body_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(overview_, LV_OBJ_FLAG_HIDDEN);
    for (auto dot : page_dots_)
        lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(ai_label_, 170, 3);
    lv_obj_set_width(ai_label_, 110);
    lv_obj_remove_flag(header_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_font(permission_status_, text_font, 0);
    lv_obj_set_style_transform_pivot_x(permission_status_, 152, 0);
    lv_obj_set_style_transform_scale(permission_status_, 190, 0);
    lv_label_set_text(permission_status_, "权限识别中...");
    lv_obj_set_style_text_color(permission_status_, lv_color_hex(0x3DCD58), 0);
    lv_obj_remove_flag(permission_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(permission_);
    UpdateHeader(kDeviceStateIdle, false, nullptr, nullptr, text_font);
}

void UiView::SetPermissionResult(bool camera_unavailable) {
    lv_label_set_text(permission_status_, camera_unavailable
                                              ? "摄像头不可用，即将跳转首页！"
                                              : "已识别，该用户#FF0000 未注册#，\n即将跳转首页！");
    lv_obj_set_style_text_color(permission_status_,
                                lv_color_hex(camera_unavailable ? 0xEFC35A : 0x3DCD58), 0);
}

void UiView::SetPermissionCameraUnavailable() {
    lv_label_set_text(permission_status_, "摄像头不可用，正在等待跳转...");
    lv_obj_set_style_text_color(permission_status_, lv_color_hex(0xEFC35A), 0);
}

void UiView::SetPermissionFrame(std::unique_ptr<LvglImage> image) {
    if (!image || !permission_image_object_)
        return;
    lv_image_set_src(permission_image_object_, image->image_dsc());
    permission_image_ = std::move(image);
    lv_obj_remove_flag(permission_image_object_, LV_OBJ_FLAG_HIDDEN);
}

void UiView::HidePermission() {
    lv_obj_add_flag(permission_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(permission_image_object_, LV_OBJ_FLAG_HIDDEN);
    lv_image_set_src(permission_image_object_, nullptr);
    permission_image_.reset();
}

void UiView::ShowStandby(bool listening, bool online, bool english, const lv_font_t* text_font,
                         const lv_font_t* icon_font) {
    if (!standby_)
        return;
    if (lv_obj_has_flag(standby_, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_remove_flag(standby_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(standby_);
        lv_obj_invalidate(standby_);
    }
    UpdateStandbyFonts(text_font, icon_font);
    lv_obj_set_style_text_font(standby_tagline_, english ? &lv_font_montserrat_14 : text_font, 0);
    lv_obj_set_style_text_font(standby_footer_, english ? &lv_font_montserrat_14 : text_font, 0);
    auto set_text = [](lv_obj_t* label, const char* value) {
        if (std::strcmp(lv_label_get_text(label), value) != 0)
            lv_label_set_text(label, value);
    };
    set_text(standby_status_, online ? (english ? "ONLINE" : "AI 在线")
                                     : (english ? "OFFLINE" : "AI 离线"));
#if CONFIG_SR_WN_WN9_NIHAOBAIYING_TTS2
    const char* wake_hint_en = "Say “Ni hao, Baiying”";
    const char* wake_title_zh = "你好，百应";
#else
    const char* wake_hint_en = "Say “Hi, Baiying”";
    const char* wake_title_zh = "Hi, 百应";
#endif
    set_text(standby_hint_,
             listening ? (english ? "AWAKE" : "已唤醒") : (english ? wake_hint_en : "请说唤醒词"));
    set_text(standby_title_, listening ? (english ? "I'm here. Go ahead." : "我在，请讲")
                                       : (english ? "" : wake_title_zh));
    set_text(standby_tagline_, english ? "Smart RM AirSet assistant" : "AI 智能运维助手");
    set_text(standby_footer_, listening ? (english ? "Listening" : "正在聆听")
                                        : (english ? "Waiting to wake" : "等待唤醒"));
}

void UiView::UpdateStandbyFonts(const lv_font_t* text_font, const lv_font_t*) {
    if (!standby_)
        return;
    if (standby_text_font_ != text_font) {
        for (int index : {0, 1, 4, 5, 6, 7})
            lv_obj_set_style_text_font(lv_obj_get_child(standby_, index), text_font, 0);
        lv_obj_set_style_transform_pivot_x(standby_title_, 140, 0);
        lv_obj_set_style_transform_scale(standby_title_, 384, 0);
        standby_text_font_ = text_font;
    }
}

void UiView::HideStandby() {
    if (standby_)
        lv_obj_add_flag(standby_, LV_OBJ_FLAG_HIDDEN);
}

void UiView::UpdateHeader(DeviceState state, bool thinking, const char* network_icon,
                          const lv_font_t* icon_font, const lv_font_t* text_font,
                          bool listening_ready_hint) {
    if (!header_)
        return;
    const char* text = en_ ? "OFFLINE" : "离线";
    switch (state) {
        case kDeviceStateIdle:
            text = permission_ && !lv_obj_has_flag(permission_, LV_OBJ_FLAG_HIDDEN)
                       ? (en_ ? "AI ONLINE" : "AI在线")
                       : (en_ ? "WAITING" : "待唤醒");
            break;
        case kDeviceStateListening: text = en_ ? "LISTENING" : "聆听中"; break;
        case kDeviceStateConnecting:
        case kDeviceStateActivating: text = en_ ? "CONNECTING" : "连接中"; break;
        case kDeviceStateSpeaking: text = en_ ? "SPEAKING" : "回答中"; break;
        case kDeviceStateNotifying: text = en_ ? "NOTICE" : "提示中"; break;
        default: break;
    }
    if (network_icon && std::strcmp(network_icon, MATERIAL_SYMBOLS_WIFI_OFF) == 0)
        text = en_ ? "OFFLINE" : "离线";
    else if (listening_ready_hint && state == kDeviceStateListening)
        text = en_ ? "GO AHEAD" : "我在，请讲";
    else if (thinking && state == kDeviceStateListening)
        text = en_ ? "THINKING" : "思考中";
    if (std::strcmp(lv_label_get_text(ai_label_), text) != 0)
        lv_label_set_text(ai_label_, text);
    const lv_font_t* header_font = en_ ? &lv_font_montserrat_14 : text_font;
    if (header_font && header_text_font_ != header_font) {
        lv_obj_set_style_text_font(ai_label_, header_font, 0);
        lv_obj_set_style_text_font(brand_label_, header_font, 0);
        header_text_font_ = header_font;
    }
    const char* brand = "RM AirSet";
    if (std::strcmp(lv_label_get_text(brand_label_), brand) != 0)
        lv_label_set_text(brand_label_, brand);
    const uint32_t color = std::strcmp(text, en_ ? "OFFLINE" : "离线") != 0 &&
        (state == kDeviceStateIdle || state == kDeviceStateListening ||
         state == kDeviceStateSpeaking) ? 0x3DCD58 : 0xA9B9BE;
    if (ai_color_ != color) {
        lv_obj_set_style_text_color(ai_label_, lv_color_hex(color), 0);
        ai_color_ = color;
    }
    if (network_icon && std::strcmp(lv_label_get_text(wifi_label_), network_icon) != 0)
        lv_label_set_text(wifi_label_, network_icon);
    if (icon_font && header_icon_font_ != icon_font) {
        lv_obj_set_style_text_font(wifi_label_, icon_font, 0);
        header_icon_font_ = icon_font;
    }
}

void UiView::CreateOverview() {
    overview_ = lv_obj_create(root_);
    Plain(overview_);
    lv_obj_set_pos(overview_, 0, 24);
    lv_obj_set_size(overview_, 320, 204);
    lv_obj_set_style_bg_color(overview_, lv_color_hex(0x080F13), 0);
    lv_obj_set_style_bg_opa(overview_, LV_OPA_COVER, 0);
    for (int x : {8, 220}) {
        for (int y : {8, 86}) {
            auto card = lv_obj_create(overview_);
            Plain(card);
            lv_obj_set_pos(card, x, y);
            lv_obj_set_size(card, 92, 72);
            lv_obj_set_style_radius(card, 5, 0);
            lv_obj_set_style_bg_color(card, lv_color_hex(0x142127), 0);
            lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        }
    }
    health_arc_ = lv_arc_create(overview_);
    lv_obj_set_pos(health_arc_, 106, 35);
    lv_obj_set_size(health_arc_, 108, 108);
    lv_arc_set_rotation(health_arc_, 135);
    lv_arc_set_bg_angles(health_arc_, 0, 270);
    lv_arc_set_range(health_arc_, 0, 100);
    lv_obj_remove_style(health_arc_, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(health_arc_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(health_arc_, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(health_arc_, lv_color_hex(0x304343), LV_PART_MAIN);
    lv_obj_set_style_arc_width(health_arc_, 8, LV_PART_INDICATOR);
    const int x[] = {16, 16, 16, 16, 16, 16, 115, 119, 112, 106,
                     228, 228, 228, 228, 11, 11, 114, 114, 218, 218};
    const int y[] = {14, 34, 59, 92, 111, 138, 64, 48, 105, 146,
                     14, 36, 92, 111, 164, 183, 164, 183, 164, 183};
    const int w[] = {82, 86, 84, 82, 86, 84, 90, 82, 96, 108,
                     84, 84, 84, 84, 90, 90, 90, 90, 90, 90};
    for (size_t i = 0; i < overview_labels_.size(); ++i) {
        auto label = lv_label_create(overview_);
        overview_labels_[i] = label;
        lv_obj_set_pos(label, x[i], y[i]);
        lv_obj_set_width(label, w[i]);
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_color(label, lv_color_hex(0xA9B9BE), 0);
        if (i == 1 || i == 4 || i == 6 || i == 13)
            lv_obj_set_style_text_font(label, &font_noto_sans_basic_30_4, 0);
        if (i == 1 || i == 4 || i == 13) {
            lv_obj_set_width(label, 128);
            lv_obj_set_style_transform_pivot_x(label, 0, 0);
            lv_obj_set_style_transform_pivot_y(label, 0, 0);
            lv_obj_set_style_transform_scale(label, 188, 0);
        }
        if (i != 1 && i != 4 && i != 6 && i != 13) {
            lv_obj_set_width(label, 120);
            lv_obj_set_style_transform_pivot_x(label, 0, 0);
            lv_obj_set_style_transform_pivot_y(label, 0, 0);
            lv_obj_set_style_transform_scale(label, i == 11 ? 245 : 180, 0);
        }
        if (i == 6 || i == 7 || i == 8 || i == 9)
            lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    }
    gas_unit_label_ = lv_label_create(overview_);
    lv_obj_set_pos(gas_unit_label_, 228, 133);
    lv_obj_set_width(gas_unit_label_, 75);
    lv_obj_set_style_text_font(gas_unit_label_, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(gas_unit_label_, lv_color_hex(0xA9B9BE), 0);
    lv_obj_set_style_transform_pivot_x(gas_unit_label_, 0, 0);
    lv_obj_set_style_transform_scale(gas_unit_label_, 180, 0);
    lv_label_set_text(gas_unit_label_, "bar abs.");
    gas_status_label_ = lv_label_create(overview_);
    lv_obj_set_pos(gas_status_label_, 278, 134);
    lv_obj_set_width(gas_status_label_, 46);
    lv_label_set_long_mode(gas_status_label_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_transform_pivot_x(gas_status_label_, 0, 0);
    lv_obj_set_style_transform_scale(gas_status_label_, 180, 0);
    for (int x : {106, 212}) {
        auto separator = lv_obj_create(overview_);
        Plain(separator);
        lv_obj_set_pos(separator, x, 165);
        lv_obj_set_size(separator, 1, 38);
        lv_obj_set_style_bg_color(separator, lv_color_hex(0x304343), 0);
        lv_obj_set_style_bg_opa(separator, LV_OPA_COVER, 0);
    }
}

void UiView::SetOverviewLabel(size_t index, const std::string& value, uint32_t color) {
    auto label = overview_labels_[index];
    if (std::strcmp(lv_label_get_text(label), value.c_str()) != 0)
        lv_label_set_text(label, value.c_str());
    if (overview_colors_[index] != color) {
        lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
        overview_colors_[index] = color;
    }
}

lv_obj_t* UiView::Label(int x, int y, int width, const std::string& text, const lv_font_t* font,
                        uint32_t color) {
    auto label = lv_label_create(body_);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_font(label, font ? font : font_, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_label_set_text(label, text.c_str());
    return label;
}

lv_obj_t* UiView::CompactLabel(int x, int y, int width, const std::string& text,
                                uint32_t color) {
    auto label = Label(x, y, en_ ? width : width * 256 / 180, text, font_, color);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    if (!en_) {
        lv_obj_set_style_transform_pivot_x(label, 0, 0);
        lv_obj_set_style_transform_pivot_y(label, 0, 0);
        lv_obj_set_style_transform_scale(label, 180, 0);
    }
    return label;
}

void UiView::Hide(bool hidden) {
    if (!root_)
        return;
    if (hidden)
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void UiView::Show(const UiModel& model, const cJSON* result, const lv_font_t* text_font) {
    HideStandby();
    en_ = model.language == "en";
    font_ = en_ ? &lv_font_montserrat_14 : text_font;
    lv_obj_set_style_text_font(title_, font_, 0);
    const bool passport = model.page == Page::Passport;
    lv_obj_set_pos(ai_label_, passport ? 216 : 170, 3);
    lv_obj_set_width(ai_label_, passport ? 100 : 110);
    lv_obj_set_style_bg_color(root_, lv_color_hex(passport ? 0x0C1921 : 0x080F13), 0);
    lv_obj_set_pos(title_, passport ? 0 : 10, passport ? 0 : 8);
    lv_obj_set_size(title_, passport ? 320 : 300, passport ? 24 : LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(title_, lv_color_hex(0x14262E), 0);
    lv_obj_set_style_bg_opa(title_, passport ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_left(title_, passport ? 8 : 0, 0);
    lv_obj_set_style_pad_top(title_, passport ? 2 : 0, 0);
    lv_obj_set_pos(body_, passport ? 0 : 8, passport ? 25 : 35);
    lv_obj_set_size(body_, passport ? 320 : 304, passport ? 206 : 190);
    lv_obj_set_style_bg_color(body_, lv_color_hex(passport ? 0x0C1921 : 0x080F13), 0);
    const bool home = model.page == Page::Overview;
    if (model.page == Page::Thermal || model.page == Page::Detail)
        lv_obj_remove_flag(unit_label_, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(unit_label_, LV_OBJ_FLAG_HIDDEN);
    if (home || model.page == Page::Gas)
        lv_obj_remove_flag(header_, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(header_, LV_OBJ_FLAG_HIDDEN);
    if (home) {
        // Previous detail/brand labels can still participate in LVGL layout while hidden.
        // Drop them before the old CBin font owner is released by SetTheme().
        if (lv_obj_get_child_count(body_))
            lv_obj_clean(body_);
        rendered_page_ = Page::Count;
        rendered_result_.clear();
        lv_obj_add_flag(title_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(body_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(overview_, LV_OBJ_FLAG_HIDDEN);
        for (size_t i = 0; i < overview_labels_.size(); ++i)
            if (i != 1 && i != 4 && i != 6 && i != 13)
                lv_obj_set_style_text_font(overview_labels_[i], font_, 0);
        const auto data = Item(result, "data") ? Item(result, "data") : result;
        Overview(Text(result, "status") == "ok" || Text(result, "status") == "fallback"
                     ? data : nullptr, Text(result, "status") == "fallback");
        Hide(false);
    } else {
        if (model.page == Page::Gas)
            lv_obj_add_flag(title_, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_remove_flag(title_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(body_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(overview_, LV_OBJ_FLAG_HIDDEN);
    }
    const Page page = model.page == Page::Detail ? Page::Thermal
                    : model.page == Page::BreakerGeometry || model.page == Page::BreakerEvent
                        ? Page::Breaker
                    : model.page == Page::PdDetail ? Page::Pd
                    : model.page == Page::ElectricalDetail ? Page::Protection
                    : model.page == Page::AlarmDetail ? Page::Alarms
                    : model.page == Page::Asset || model.page == Page::AssetRatings ||
                              model.page == Page::AssetSafety || model.page == Page::Inventory
                        ? Page::Passport
                    : model.page == Page::History
                        ? (model.history_module == "environment" ? Page::Environment
                           : model.history_module == "breaker_state" ? Page::BreakerLife
                           : model.history_module == "pd" ? Page::Pd
                           : model.history_module == "electrical" ? Page::Protection
                           : model.history_module == "gas" ? Page::Gas
                           : Page::Thermal)
                    : model.page == Page::Brand ? Page::Overview : model.page;
    constexpr Page pages[] = {Page::Overview, Page::Thermal, Page::Environment, Page::Gas,
                              Page::Breaker, Page::BreakerLife, Page::Protection,
                              Page::Pd, Page::Alarms, Page::Passport};
    for (size_t i = 0; i < page_dots_.size(); ++i) {
        if (model.page == Page::Brand || model.page == Page::Summary)
            lv_obj_add_flag(page_dots_[i], LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_remove_flag(page_dots_[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(page_dots_[i],
            lv_color_hex(page == pages[i] ? 0x3DCD58 : 0x45545B), 0);
    }
    if (home) return;
    if (rendered_page_ == model.page && rendered_result_ == model.Result() &&
        rendered_language_ == model.language && rendered_font_ == text_font &&
        rendered_loading_ == model.loading)
        return;
    rendered_page_ = model.page;
    rendered_result_ = model.Result();
    rendered_language_ = model.language;
    rendered_font_ = text_font;
    rendered_loading_ = model.loading;
    lv_obj_clean(body_);
    lv_obj_set_style_text_font(title_, font_, 0);
    lv_obj_set_style_text_color(title_, lv_color_hex(0xF4F7F6), 0);
    Word heading = model.page == Page::Overview   ? Word::Overview
                   : model.page == Page::Thermal  ? Word::Thermal
                   : model.page == Page::Detail   ? Word::Thermal
                   : model.page == Page::History  ? Word::Thermal
                   : model.page == Page::Passport ? Word::Passport
                                                  : Word::Summary;
    lv_label_set_text(
        title_, passport ? (en_ ? "Nameplate & QR Code" : "铭牌及二维码") : Tr(heading, en_));
    const char* business_title = nullptr;
    switch (model.page) {
        case Page::Environment:
            business_title = en_ ? "Environment" : "环境温湿度";
            break;
        case Page::Gas:
            business_title = en_ ? "Gas pressure" : "气压监测";
            break;
        case Page::History:
            business_title = model.history_module == "environment"
                                 ? (en_ ? "Environment" : "环境温湿度")
                             : model.history_module == "breaker_state"
                                 ? (en_ ? "Breaker actions" : "断路器动作")
                             : model.history_module == "pd"
                                 ? (en_ ? "Partial discharge" : "局放监测")
                             : model.history_module == "electrical"
                                 ? (en_ ? "Protection" : "保护监测")
                             : model.history_module == "gas"
                                 ? (en_ ? "Gas pressure" : "气压监测")
                                 : (en_ ? "Cable temperatures" : "电缆三相测温");
            break;
        case Page::Breaker:
        case Page::BreakerEvent:
            business_title = en_ ? "Mechanics" : "机械特性";
            break;
        case Page::BreakerGeometry:
            business_title = en_ ? "Mechanics" : "机械特性";
            break;
        case Page::BreakerLife:
            business_title = en_ ? "Coils and charging" : "线圈及储能";
            break;
        case Page::Pd:
            business_title = en_ ? "Partial discharge" : "局放监测";
            break;
        case Page::PdDetail:
            business_title = en_ ? "Partial discharge" : "局放监测";
            break;
        case Page::Protection:
            business_title = en_ ? "Protection" : "保护监测";
            break;
        case Page::ElectricalDetail:
            business_title = en_ ? "Protection" : "保护监测";
            break;
        case Page::Alarms:
            business_title = en_ ? "Alarm events" : "告警事件";
            break;
        case Page::AlarmDetail:
            business_title = en_ ? "Alarm events" : "告警事件";
            break;
        case Page::Asset:
            business_title = en_ ? "Nameplate 1/4" : "电子铭牌 1/4";
            break;
        case Page::AssetRatings:
            business_title = en_ ? "Nameplate ratings 2/4" : "铭牌额定参数 2/4";
            break;
        case Page::AssetSafety:
            business_title = en_ ? "Nameplate classes 3/4" : "铭牌分类信息 3/4";
            break;
        case Page::Inventory:
            business_title = en_ ? "Digital configuration 4/4" : "数字化配置 4/4";
            break;
        default:
            break;
    }
    if (business_title)
        lv_label_set_text(title_, business_title);
    if (model.loading && result &&
        (Text(result, "status") == "ok" || Text(result, "status") == "fallback")) {
        std::string title = lv_label_get_text(title_);
        title += " ...";
        lv_label_set_text(title_, title.c_str());
    }
    Hide(false);
    if (model.page == Page::Brand) {
        lv_label_set_text(title_, "Schneider Electric");
        Label(18, 28, 280, "Smart RM AirSet", &font_noto_sans_basic_30_4);
        Label(18, 82, 280, Tr(Word::Brand, en_));
        Label(18, 126, 280, "RM AirSet · 12 kV", &lv_font_montserrat_14);
        return;
    }
    if (model.page == Page::Passport) {
        Passport(model, result);
        return;
    }
    if (model.loading &&
        (!result || (Text(result, "status") != "ok" && Text(result, "status") != "fallback"))) {
        Label(8, 32, 290, Tr(Word::Loading, en_));
        Label(8, 80, 290,
              en_ ? "TF reads run in the background.\nVoice and navigation remain available."
                  : "后台读取TF卡\n可继续语音或切换页面");
        return;
    }
    auto status = Text(result, "status");
    const auto data = Item(result, "data") ? Item(result, "data") : result;
    if (!result || (status != "ok" && status != "fallback")) {
        Label(8, 22, 290, Tr(Word::Unavailable, en_));
        Label(8, 64, 290, Text(result, "error"), &lv_font_montserrat_14);
        return;
    }
    if (status == "fallback") {
        if (model.page == Page::Thermal || model.page == Page::Detail) {
            lv_label_set_text(title_, en_ ? "Cable temperatures / backup"
                                          : "电缆三相测温 / 备用");
            Thermal(data, true);
            return;
        }
        Label(0, 137, 304, Tr(Word::Fallback, en_), nullptr, 0xB34C22);
        if (model.page == Page::Asset) {
            auto fields = Item(Item(result, "nameplate"), "fields");
            Row(0, en_ ? "Cabinet" : "柜型", Text(Item(fields, "cabinet_type"), "value", "--"));
            Row(1, en_ ? "Serial" : "编号", "--");
            Row(2, en_ ? "Rated voltage" : "额定电压",
                Value(Item(fields, "rated_voltage_kv"), "value", " kV", 0));
            Row(3, en_ ? "Rated current" : "额定电流",
                Value(Item(fields, "rated_current_a"), "value", " A", 0));
            return;
        }
        if (model.page != Page::Overview && model.page != Page::Thermal &&
            model.page != Page::Detail)
            return;
    }
    switch (model.page) {
        case Page::Overview: break;
        case Page::Gas:
            Gas(data);
            break;
        case Page::Thermal:
            Thermal(data);
            break;
        case Page::Detail:
            Detail(data);
            break;
        case Page::History:
            History(model, data);
            break;
        default:
            if (business_title)
                Business(model.page, data);
            else
                Summary(data);
            break;
    }
}

void UiView::Overview(const cJSON* data, bool fallback) {
    auto health = Item(data, "health");
    auto score = Item(health, "index");
    auto alarms = Item(data, "active_alarm_count");
    const int alarm_count = cJSON_IsNumber(alarms) ? alarms->valueint : -1;
    const auto warnings = Item(data, "active_warning_count");
    const int warning_count = cJSON_IsNumber(warnings) ? warnings->valueint : -1;
    const std::string health_status = Text(health, "status");
    const bool known_health = health_status == "normal" || health_status == "warning" ||
                              health_status == "severe" || health_status == "alarm";
    const uint32_t condition = !cJSON_IsNumber(score) || !known_health
                                   ? 0x687780
                               : health_status == "normal" ? 0x3DCD58 : 0xFFB547;
    SetOverviewLabel(0, en_ ? "MAX TEMP" : "最高温度", 0xA9B9BE);
    SetOverviewLabel(1, Value(data, "highest_temperature_c", "°C"),
                     cJSON_IsNumber(Item(data, "highest_temperature_c")) &&
                     cJSON_IsNumber(Item(data, "highest_threshold_c")) &&
                     Item(data, "highest_temperature_c")->valuedouble >
                     Item(data, "highest_threshold_c")->valuedouble ? 0xFF4D4F : 0xF4F7F6);
    const std::string hottest = Text(data, "highest_point_id");
    std::string location = "--";
    if (hottest.size() == 3 && hottest[0] == 'T' && hottest[1] >= '0' &&
        hottest[1] <= '1' && hottest[2] >= '0' && hottest[2] <= '9') {
        const int point = (hottest[1] - '0') * 10 + hottest[2] - '0';
        if (point >= 1 && point <= 3) {
            location = std::string(1, "ABC"[point - 1]) +
                       (en_ ? " cable" : "相电缆头");
        }
    }
    SetOverviewLabel(2, location, 0xA9B9BE);
    SetOverviewLabel(3, en_ ? "MAX RISE" : "动态温升", 0xA9B9BE);
    const auto rise_temp = Item(data, "highest_rise_temperature_c");
    const auto rise_limit = Item(data, "highest_rise_threshold_c");
    const bool rise_valid = cJSON_IsNumber(rise_temp) && cJSON_IsNumber(rise_limit);
    const bool rise_high = rise_valid && rise_temp->valuedouble > rise_limit->valuedouble;
    SetOverviewLabel(4, Value(data, "highest_rise_k", " K"),
                     !rise_valid ? 0x687780
                     : rise_high ? 0xFF4D4F
                                 : 0xF4F7F6);
    SetOverviewLabel(5,
                     !rise_valid ? (en_ ? "Unknown" : "未知")
                     : rise_high ? (en_ ? "Alarm" : "告警")
                                 : (en_ ? "Normal" : "正常"),
                     !rise_valid ? 0x687780
                     : rise_high ? 0xFF4D4F
                                 : 0x3DCD58);
    const bool score_valid =
        cJSON_IsNumber(score) && score->valuedouble >= 0 && score->valuedouble <= 100;
    const int health_value = score_valid ? static_cast<int>(score->valuedouble) : 0;
    if (lv_arc_get_value(health_arc_) != health_value)
        lv_arc_set_value(health_arc_, health_value);
    if (arc_color_ != condition) {
        lv_obj_set_style_arc_color(health_arc_, lv_color_hex(condition), LV_PART_INDICATOR);
        arc_color_ = condition;
    }
    SetOverviewLabel(6, score_valid ? Value(health, "index", "", 0) : "--", condition);
    SetOverviewLabel(7, en_ ? "HEALTH" : "健康指数", 0xA9B9BE);
    SetOverviewLabel(8,
                     fallback                     ? (en_ ? "Limited data" : "数据受限")
                     : !score_valid               ? (en_ ? "Unknown" : "未知")
                     : score->valuedouble < 80    ? (en_ ? "Alarm" : "健康告警")
                     : health_status == "normal"  ? (en_ ? "Healthy" : "健康")
                     : health_status == "warning" ? (en_ ? "Warning" : "预警")
                     : health_status == "severe" || health_status == "alarm"
                         ? (en_ ? "Alarm" : "告警")
                         : (en_ ? "Unknown" : "未知"),
                     condition);
    auto environment = Item(data, "environment");
    auto environment_online = Item(environment, "online");
    SetOverviewLabel(9, cJSON_IsNumber(environment_online) &&
                        environment_online->valuedouble == 1
                            ? Value(environment, "ambient_c", "°C") + " / " +
                                  Value(environment, "humidity_pct", "%")
                            : "-- / --", 0xA9B9BE);
    auto positions = Item(data, "positions");
    const auto breaker = Text(positions, "breaker");
    SetOverviewLabel(10, en_ ? "BREAKER" : "断路器", 0xA9B9BE);
    SetOverviewLabel(11, breaker == "closed" ? (en_ ? "Closed" : "合闸")
                         : breaker == "open" ? (en_ ? "Open" : "分闸")
                         : (en_ ? "Unknown" : "未知"), 0xF4F7F6);
    auto gas = Item(data, "gas");
    const bool gas_valid = cJSON_IsNumber(Item(gas, "gas_pressure_p20"));
    SetOverviewLabel(12, en_ ? "GAS PRESSURE" : "气压", 0xA9B9BE);
    SetOverviewLabel(13, gas_valid ? Value(gas, "gas_pressure_p20", "", 3) : "--",
                     gas_valid ? 0x3DCD58 : 0x687780);
    lv_label_set_text(gas_status_label_,
                      Text(gas, "gas_status") == "normal" ? (en_ ? "OK" : "正常") : "--");
    lv_obj_set_style_text_font(gas_status_label_, font_, 0);
    lv_obj_set_style_text_color(gas_status_label_, lv_color_hex(0x3DCD58), 0);
    auto electrical = Item(data, "electrical");
    const auto protection = Item(electrical, "protection_active");
    const auto self_test = Item(electrical, "self_test_ok");
    const auto electrical_online = Item(electrical, "online");
    const bool protection_valid = cJSON_IsNumber(protection) && cJSON_IsNumber(self_test) &&
                                  cJSON_IsNumber(electrical_online) &&
                                  electrical_online->valuedouble == 1;
    const bool protection_action = protection_valid && protection->valuedouble != 0;
    const bool protection_error = protection_valid && self_test->valuedouble == 0;
    SetOverviewLabel(14, en_ ? "PROTECTION" : "保护", 0xA9B9BE);
    SetOverviewLabel(15,
                     !protection_valid   ? (en_ ? "Unknown" : "未知")
                     : protection_action ? (en_ ? "Tripped" : "动作")
                     : protection_error  ? (en_ ? "Fault" : "异常")
                                         : (en_ ? "Normal" : "正常"),
                     !protection_valid                       ? 0x687780
                     : protection_action || protection_error ? 0xFF4D4F
                                                             : 0x3DCD58);
    const auto pd = Item(data, "pd");
    const auto pd_limit = Item(pd, "mean_warning_threshold_pc");
    bool pd_valid = cJSON_IsNumber(pd_limit), pd_warning = false, pd_alarm = false;
    for (char phase : std::string("ABC")) {
        const std::string prefix(1, phase);
        auto mean = Item(pd, (prefix + ".mean_24h_pc").c_str());
        pd_valid &= cJSON_IsNumber(mean);
        pd_warning |= cJSON_IsNumber(mean) && cJSON_IsNumber(pd_limit) &&
                      mean->valuedouble > pd_limit->valuedouble;
    }
    const auto pd_amplitude = Item(pd, "B.amplitude_pc");
    pd_alarm = cJSON_IsNumber(pd_amplitude) && pd_amplitude->valuedouble > 100;
    SetOverviewLabel(16, en_ ? "PD" : "局放", 0xA9B9BE);
    SetOverviewLabel(17,
                     !pd_valid                ? (en_ ? "Unknown" : "未知")
                     : pd_alarm || pd_warning ? (en_ ? "Warning" : "预警")
                                              : (en_ ? "Normal" : "正常"),
                     !pd_valid                ? 0x687780
                     : pd_alarm || pd_warning ? 0xFFB547
                                              : 0x3DCD58);
    SetOverviewLabel(18, en_ ? "ALARMS" : "告警", 0xA9B9BE);
    SetOverviewLabel(
        19,
        alarm_count < 0 || warning_count < 0 ? "--" : std::to_string(warning_count + alarm_count),
        alarm_count < 0 || warning_count < 0 ? 0x687780
        : alarm_count                        ? 0xFF4D4F
        : warning_count > 0                  ? 0xFFB547
                                             : 0x3DCD58);
}

void UiView::Thermal(const cJSON* data, bool fallback) {
    auto points = Item(data, "points");
    auto backup = Item(data, "temperatures_c_x10");
    for (int phase = 0; phase < 3; ++phase) {
        char id[4];
        std::snprintf(id, sizeof(id), "T%02d", phase + 1);
        const cJSON* point = nullptr;
        for (int i = 0; i < cJSON_GetArraySize(points); ++i) {
            auto item = cJSON_GetArrayItem(points, i);
            if (Text(item, "point_id") == id)
                point = item;
        }
        const int x = 4;
        const int y = 26 + phase * 54;
        auto card = lv_obj_create(body_);
        Plain(card);
        lv_obj_set_pos(card, x, y);
        lv_obj_set_size(card, 300, 50);
        lv_obj_set_style_radius(card, 4, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x142127), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        const auto temperature = Item(point, "temperature_c");
        const auto threshold = Item(point, "threshold_c");
        const auto online = Item(point, "online");
        const bool valid = cJSON_IsNumber(online) && online->valueint == 1 &&
                           cJSON_IsNumber(temperature) && std::isfinite(temperature->valuedouble);
        const auto backup_value = cJSON_GetArrayItem(backup, phase);
        const bool backup_valid = fallback && cJSON_IsNumber(backup_value) &&
                                  backup_value->valuedouble >= -500 &&
                                  backup_value->valuedouble <= 2000;
        const bool high =
            valid && cJSON_IsNumber(threshold) && temperature->valuedouble > threshold->valuedouble;
        const std::string title = std::string(1, "ABC"[phase]) + (en_ ? " CABLE" : " 相电缆头");
        auto id_label =
            Label(x + 8, y + 3, 170, title, nullptr, high ? 0xFF4D4F : 0xA9B9BE);
        lv_label_set_long_mode(id_label, LV_LABEL_LONG_CLIP);
        char backup_text[16];
        if (backup_valid)
            std::snprintf(backup_text, sizeof(backup_text), "%.1f",
                          backup_value->valuedouble / 10.0);
        auto value = Label(x + 8, y + 23, 92,
                           fallback ? (backup_valid ? backup_text : "--")
                                    : (valid ? Value(point, "temperature_c") : "--"),
                           &font_noto_sans_basic_20_4,
                           fallback ? 0xA9B9BE
                           : !valid ? 0x687780
                           : high   ? 0xFF4D4F
                                    : 0xF4F7F6);
        lv_label_set_long_mode(value, LV_LABEL_LONG_CLIP);
        Label(x + 112, y + 26, 98,
              fallback ? "--" : (en_ ? "Rise " : "温升 ") + Value(point, "rise_k", " K"), nullptr,
              high ? 0xFF4D4F : 0xF4F7F6);
        Label(x + 222, y + 25, 73,
              fallback ? "--"
              : high   ? (en_ ? "ALARM" : "告警")
                       : (en_ ? "NORMAL" : "正常"),
              nullptr, high ? 0xFF4D4F : 0x3DCD58);
    }
}

void UiView::Environment(const cJSON* data) {
    const auto online = Item(data, "online");
    const bool valid = cJSON_IsNumber(online) && online->valueint == 1;
    for (int i = 0; i < 2; ++i) {
        const int x = i * 156;
        auto card = lv_obj_create(body_);
        Plain(card);
        lv_obj_set_pos(card, x, 8);
        lv_obj_set_size(card, 148, 88);
        lv_obj_set_style_radius(card, 5, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x142127), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        Label(x + 10, 16, 130,
              i ? (en_ ? "HUMIDITY" : "相对湿度")
                : (en_ ? "TEMPERATURE" : "环境温度"),
              nullptr, 0xA9B9BE);
        const auto reading = Item(data, i ? "humidity_pct" : "ambient_c");
        const bool reading_valid = valid && cJSON_IsNumber(reading) &&
                                   std::isfinite(reading->valuedouble);
        auto value = Label(x + 10, 42, 125,
                           reading_valid ? Value(data, i ? "humidity_pct" : "ambient_c", "", 1)
                                         : "--",
                           &font_noto_sans_basic_30_4,
                           reading_valid ? 0xF4F7F6 : 0x687780);
        lv_label_set_long_mode(value, LV_LABEL_LONG_CLIP);
        Label(x + 105, 65, 38, i ? "%RH" : "°C", &lv_font_montserrat_14, 0xA9B9BE);
    }
    const auto risk = Item(data, "condensation_risk");
    const char* risk_text = "--";
    if (valid && cJSON_IsNumber(risk)) {
        if (risk->valueint == 0) risk_text = en_ ? "Low" : "低";
        if (risk->valueint == 1) risk_text = en_ ? "Medium" : "中";
        if (risk->valueint == 2) risk_text = en_ ? "High" : "高";
    }
    Label(2, 108, 290,
          std::string(en_ ? "Dew point  " : "露点温度  ") +
              (valid ? Value(data, "dew_point_c", " °C") : "--"));
    Label(2, 134, 290,
          std::string(en_ ? "Dew margin  " : "露点裕度  ") +
              (valid ? Value(data, "dew_margin_k", " K") : "--"));
    Label(2, 160, 290,
          std::string(en_ ? "Condensation risk  " : "凝露风险  ") + risk_text,
          nullptr, valid && cJSON_IsNumber(risk) && risk->valueint == 2
                       ? 0xFF4D4F : 0xF4F7F6);
}

void UiView::Mechanics(const cJSON* data) {
    if (cJSON_IsArray(data)) {
        Label(2, 6, 300, en_ ? "Action waveform records" : "动作波形记录", nullptr,
              0xA9B9BE);
        for (int i = 0; i < std::min(3, cJSON_GetArraySize(data)); ++i) {
            const auto item = cJSON_GetArrayItem(data, i);
            Label(2, 43 + i * 43, 300, Text(item, "id"));
            Label(2, 63 + i * 43, 300,
                  std::string(en_ ? "Samples " : "采样点 ") +
                      Value(item, "sample_count", "", 0),
                  nullptr, 0xA9B9BE);
        }
        return;
    }
    if (Item(data, "breaker")) {
        const auto breaker = Text(data, "breaker");
        const auto truck = Text(data, "truck");
        const auto earth = Text(data, "earth_switch");
        Label(2, 10, 300, en_ ? "Breaker and interlock" : "断路器与联锁状态", nullptr,
              0xA9B9BE);
        Label(2, 48, 300, std::string(en_ ? "Breaker  " : "断路器  ") +
              (en_ ? breaker : breaker == "closed" ? "合闸" : breaker == "open" ? "分闸" : "--"));
        Label(2, 82, 300, std::string(en_ ? "Truck  " : "手车  ") +
              (en_ ? truck : truck == "service" ? "工作位" : truck == "test" ? "试验位" : "--"));
        Label(2, 116, 300, std::string(en_ ? "Earth switch  " : "接地开关  ") +
              (en_ ? earth : earth == "open" ? "分闸" : earth == "closed" ? "合闸" : "--"));
        const auto interlock = Item(data, "interlock_ok");
        Label(2, 150, 300,
              std::string(en_ ? "Interlock  " : "联锁  ") +
                  (cJSON_IsBool(interlock)
                       ? (cJSON_IsTrue(interlock) ? (en_ ? "OK" : "正常")
                                                : (en_ ? "Fault" : "异常"))
                       : "--"));
        return;
    }
    for (int i = 0; i < 2; ++i) {
        const int x = i * 156;
        auto card = lv_obj_create(body_);
        Plain(card);
        lv_obj_set_pos(card, x, 8);
        lv_obj_set_size(card, 148, 80);
        lv_obj_set_style_radius(card, 5, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x142127), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        Label(x + 8, 15, 132,
              i ? (en_ ? "OPENING" : "分闸时间") : (en_ ? "CLOSING" : "合闸时间"),
              nullptr, 0xA9B9BE);
        const auto reading = Item(data, i ? "opening_time_ms" : "closing_time_ms");
        const bool reading_valid = cJSON_IsNumber(reading) &&
                                   std::isfinite(reading->valuedouble);
        auto value = Label(x + 8, 39, 105,
                           reading_valid
                               ? Value(data, i ? "opening_time_ms" : "closing_time_ms") : "--",
                           &font_noto_sans_basic_30_4,
                           reading_valid ? 0xF4F7F6 : 0x687780);
        lv_label_set_long_mode(value, LV_LABEL_LONG_CLIP);
        Label(x + 108, 62, 35, "ms", &lv_font_montserrat_14, 0xA9B9BE);
    }
    auto preview = Item(Item(data, "bmm_rm"), "curve_preview");
    Label(0, 91, 150, en_ ? "OPEN ANGLE" : "分闸角位移", nullptr, 0xA9B9BE);
    Label(157, 91, 147, en_ ? "CLOSE ANGLE" : "合闸角位移", nullptr, 0xA9B9BE);
    DrawPreview(preview, "opening_angle_deg", 0, 113, 0x3DCD58);
    DrawPreview(preview, "closing_angle_deg", 1, 113, 0x27BFCB);
    Label(0, 147, 304,
          std::string(en_ ? "Gap / travel " : "开距 / 总行程 ") +
              Value(data, "gap_deg", "°") + " / " + Value(data, "total_travel_deg", "°"));
    Label(0, 168, 304,
          std::string(en_ ? "Overshoot / rebound " : "过冲 / 反弹 ") +
              Value(data, "opening_overshoot_deg", "°") + " / " +
              Value(data, "opening_rebound_deg", "°"));
}

void UiView::DrawPreview(const cJSON* preview, const char* key, int slot, int y,
                         uint32_t color) {
    const auto samples = Item(preview, key);
    if (cJSON_GetArraySize(samples) != 32 || slot < 0 || slot >= 3)
        return;
    double maximum = 1;
    for (int i = 0; i < 32; ++i) {
        const auto value = cJSON_GetArrayItem(samples, i);
        if (!cJSON_IsNumber(value))
            return;
        maximum = std::max(maximum, value->valuedouble);
    }
    const int left = slot * 157;
    for (int i = 0; i < 32; ++i) {
        const auto value = cJSON_GetArrayItem(samples, i);
        curves_[slot][i] = {
            static_cast<lv_value_precise_t>(left + i * 148 / 31),
            static_cast<lv_value_precise_t>(y + 30 - 28 * value->valuedouble / maximum)};
    }
    auto line = lv_line_create(body_);
    lv_line_set_points(line, curves_[slot].data(), 32);
    lv_obj_set_style_line_color(line, lv_color_hex(color), 0);
    lv_obj_set_style_line_width(line, 2, 0);
}

void UiView::MechanicsEvents(const cJSON* data) {
    auto events = Item(data, "events");
    const int count = std::min(3, cJSON_GetArraySize(events));
    if (!count) {
        Label(4, 30, 290, en_ ? "No mechanical events" : "无机械事件记录");
        return;
    }
    Label(4, 0, 290, en_ ? "MECHANICAL EVENTS" : "机械事件", nullptr, 0xA9B9BE);
    for (int i = 0; i < count; ++i) {
        auto event = cJSON_GetArrayItem(events, i);
        auto details = Item(event, "data");
        const auto action = Text(details, "action");
        const auto label = action == "open" ? (en_ ? "Open" : "分闸")
                         : action == "close" ? (en_ ? "Close" : "合闸")
                         : (en_ ? "Event" : "事件");
        const int y = 28 + i * 50;
        auto card = lv_obj_create(body_);
        Plain(card);
        lv_obj_set_pos(card, 0, y);
        lv_obj_set_size(card, 304, 46);
        lv_obj_set_style_radius(card, 4, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x142127), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        auto heading = Label(8, y + 3, 290, std::string(label) + "  " + Text(event, "id"));
        lv_label_set_long_mode(heading, LV_LABEL_LONG_CLIP);
        auto mechanical = Item(details, "mechanical");
        Label(8, y + 25, 290,
              Value(mechanical, "closing_time_ms") + " / " +
                  Value(mechanical, "opening_time_ms") + " ms",
              &lv_font_montserrat_14, 0xA9B9BE);
    }
}

void UiView::Coils(const cJSON* data) {
    const auto charged = Item(data, "charged");
    Label(0, 3, 304, std::string(en_ ? "CHARGED  " : "储能状态  ") +
                          (cJSON_IsTrue(charged) ? (en_ ? "Yes" : "已储能")
                                                 : (en_ ? "No" : "未储能")),
          font_, 0x3DCD58);
    Label(0, 27, 304,
          std::string(en_ ? "Open / close / charge  " : "分 / 合 / 储能次数  ") +
              Value(data, "opening_count", "", 0) + " / " +
              Value(data, "closing_count", "", 0) + " / " +
              Value(data, "charging_count", "", 0));
    auto preview = Item(data, "curve_preview");
    Label(0, 53, 150, en_ ? "OPEN COIL" : "分闸线圈", nullptr, 0xA9B9BE);
    Label(157, 53, 147, en_ ? "CLOSE COIL" : "合闸线圈", nullptr, 0xA9B9BE);
    DrawPreview(preview, "opening_coil_current_ma", 0, 75, 0x3DCD58);
    DrawPreview(preview, "closing_coil_current_ma", 1, 75, 0x27BFCB);
    auto currents = Item(data, "currents");
    const auto open = Item(currents, "opening_coil");
    const auto close = Item(currents, "closing_coil");
    const auto motor = Item(currents, "motor");
    auto amp = [](const cJSON* item) {
        const auto value = Item(item, "maximum_ma");
        if (!cJSON_IsNumber(value))
            return std::string("--");
        char buffer[24];
        std::snprintf(buffer, sizeof(buffer), "%.1f", value->valuedouble / 1000);
        return std::string(buffer);
    };
    Label(0, 121, 304, std::string(en_ ? "Peak O/C  " : "线圈峰值 分/合  ") +
                           amp(open) + " / " + amp(close) + " A");
    Label(0, 145, 304, std::string(en_ ? "Motor peak  " : "储能电机峰值  ") +
                           amp(motor) + " A");
    Label(0, 169, 304, std::string(en_ ? "Motor duration  " : "电机持续时间  ") +
                           Value(motor, "duration_ms", " ms", 0));
}

void UiView::Protection(const cJSON* data) {
    if (const auto events = Item(data, "events")) {
        Label(2, 3, 300, en_ ? "Protection events" : "保护事件", nullptr, 0xA9B9BE);
        const auto event = cJSON_GetArrayItem(events, 0);
        if (!event) {
            Label(2, 45, 300, en_ ? "No event record" : "无事件记录");
            return;
        }
        Label(2, 38, 300, Text(event, "id"));
        const auto detail = Item(event, "data");
        Label(2, 72, 300,
              std::string(en_ ? "Function  " : "保护功能  ") + Text(detail, "function"));
        Label(2, 106, 300,
              std::string(en_ ? "Fault current  " : "故障电流  ") +
                  Value(detail, "fault_current_a", " A", 0));
        Label(2, 140, 300, en_ ? "Latest returned event" : "最近返回的事件", nullptr,
              0xA9B9BE);
        return;
    }
    const auto online = Item(data, "online");
    const bool valid = cJSON_IsNumber(online) && online->valueint == 1;
    auto card = lv_obj_create(body_);
    Plain(card);
    lv_obj_set_pos(card, 0, 4);
    lv_obj_set_size(card, 304, 56);
    lv_obj_set_style_radius(card, 5, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x142127), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    const auto self_test = Item(data, "self_test_ok");
    const auto active = Item(data, "protection_active");
    Label(8, 9, 145, valid ? (en_ ? "Data online" : "数据在线")
                         : (en_ ? "Data unavailable" : "数据不可用"),
          nullptr, valid ? 0x3DCD58 : 0x687780);
    Label(155, 9, 145,
          !valid || !cJSON_IsNumber(self_test) ? "--"
          : self_test->valueint == 1 ? (en_ ? "Self-test OK" : "自检正常")
                                     : (en_ ? "Self-test fault" : "自检异常"),
          nullptr, !valid || !cJSON_IsNumber(self_test) ? 0x687780
                   : self_test->valueint == 1 ? 0x3DCD58 : 0xFF4D4F);
    Label(8, 34, 286,
          !valid || !cJSON_IsNumber(active) ? (en_ ? "Protection action: --" : "保护动作：--")
          : active->valueint ? (en_ ? "Protection active" : "保护已动作")
                             : (en_ ? "No current action" : "当前未动作"),
          nullptr, !valid || !cJSON_IsNumber(active) ? 0x687780
                   : active->valueint ? 0xFF4D4F : 0xF4F7F6);
    Label(2, 69, 300, en_ ? "PHASE CURRENT / A" : "三相电流 / A", nullptr, 0xA9B9BE);
    for (int i = 0; i < 3; ++i) {
        const std::string phase(1, "ABC"[i]);
        Label(7 + i * 101, 93, 92,
              phase + "  " + (valid ? Value(data, ("current_" + phase + "_a").c_str()) : "--"),
              &lv_font_montserrat_14);
    }
    CompactLabel(2, 126, 300,
          std::string(en_ ? "Voltage AB/BC/CA  " : "线电压 AB/BC/CA  ") +
              (valid ? Value(data, "voltage_AB_kv", "", 2) + "/" +
                           Value(data, "voltage_BC_kv", "", 2) + "/" +
                           Value(data, "voltage_CA_kv", " kV", 2)
                     : "--"));
    Label(2, 153, 300,
          std::string(en_ ? "Frequency  " : "频率  ") +
              (valid ? Value(data, "frequency_hz", " Hz", 2) : "--"));
}

void UiView::PartialDischarge(const cJSON* data) {
    if (cJSON_IsArray(data)) {
        Label(2, 6, 300, en_ ? "PRPD summary" : "PRPD 摘要", nullptr, 0xA9B9BE);
        for (int i = 0; i < 3; ++i) {
            const auto item = cJSON_GetArrayItem(data, i);
            if (!item)
                break;
            Label(2, 43 + i * 40, 300,
                  Text(item, "phase") + "  " +
                      Value(item, "point_count", en_ ? " points" : " 点", 0));
        }
        Label(2, 169, 300,
              en_ ? "Full PRPD is unavailable on this screen" : "本机屏幕无完整 PRPD 图谱",
              nullptr, 0xA9B9BE);
        return;
    }
    Label(0, 0, 300, en_ ? "HIST. 24h AVG / MAX  pC" : "三相局放 历史24h平均/最大  pC",
          nullptr, 0xA9B9BE);
    for (int i = 0; i < 3; ++i) {
        const int x = i * 103;
        const std::string phase(1, "ABC"[i]);
        auto card = lv_obj_create(body_);
        Plain(card);
        lv_obj_set_pos(card, x, 29);
        lv_obj_set_size(card, 98, 121);
        lv_obj_set_style_radius(card, 5, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x142127), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        Label(x + 7, 34, 85, phase, &lv_font_montserrat_14, 0xA9B9BE);
        const bool warning = Text(data, (phase + ".mean_status").c_str()) == "warning";
        if (warning)
            CompactLabel(x + 27, 34, 68, en_ ? "Warning" : "预警", 0xFFB547);
        auto value = Label(x + 7, 57, 86, Value(data, (phase + ".mean_24h_pc").c_str()),
                           &font_noto_sans_basic_30_4,
                           cJSON_IsNumber(Item(data, (phase + ".mean_24h_pc").c_str()))
                               ? (warning ? 0xFFB547 : 0xF4F7F6)
                               : 0x687780);
        lv_label_set_long_mode(value, LV_LABEL_LONG_CLIP);
        CompactLabel(x + 7, 96, 87, en_ ? "24h avg" : "24h 平均", 0xA9B9BE);
        CompactLabel(x + 7, 115, 87,
              std::string(en_ ? "Max " : "最大 ") +
                  Value(data, (phase + ".peak_24h_pc").c_str()), 0xA9B9BE);
    }
    CompactLabel(2, 150, 300,
          std::string(en_ ? "Current / pC  " : "当前幅值 / pC  ") +
              Value(data, "A.amplitude_pc") + "/" + Value(data, "B.amplitude_pc") +
              "/" + Value(data, "C.amplitude_pc"));
    CompactLabel(2, 174, 300,
          std::string(en_ ? "Rate / Hz  " : "频次 / Hz  ") +
              Value(data, "A.repetition_hz") + "/" + Value(data, "B.repetition_hz") +
              "/" + Value(data, "C.repetition_hz"));
}

void UiView::Detail(const cJSON* data) {
    const auto point = cJSON_GetArrayItem(Item(data, "points"), 0);
    Label(0, 0, 70, Text(point, "point_id"), &font_noto_sans_basic_30_4);
    Label(85, 0, 215, Value(point, "temperature_c", " °C"), &font_noto_sans_basic_30_4);
    const char* keys[] = {"rise_k", "expected_c", "threshold_c", "threshold_excess_k"};
    const char* zh[] = {"实际温升", "预期温度", "动态阈值", "超阈值"};
    const char* english[] = {"Temperature rise", "Expected temperature", "Dynamic threshold",
                             "Above threshold"};
    for (int i = 0; i < 4; ++i) {
        Label(0, 43 + i * 28, 200, (en_ ? english : zh)[i]);
        Label(207, 43 + i * 28, 95, Value(point, keys[i], i == 0 || i == 3 ? " K" : " °C"),
              &lv_font_montserrat_14);
    }
}

void UiView::History(const UiModel& model, const cJSON* data) {
    auto series = Item(data, "series");
    const int count = std::min(3, cJSON_GetArraySize(series));
    double low = INFINITY, high = -INFINITY;
    for (int i = 0; i < count; ++i) {
        const auto s = cJSON_GetArrayItem(series, i);
        auto minimum = Item(s, "min"), maximum = Item(s, "max");
        if (cJSON_IsNumber(minimum) && cJSON_IsNumber(maximum)) {
            low = std::min(low, minimum->valuedouble);
            high = std::max(high, maximum->valuedouble);
        }
    }
    if (!std::isfinite(low) || !std::isfinite(high)) {
        Label(0, 35, 300, Tr(Word::Unavailable, en_));
        return;
    }
    const bool gas_pressure = model.history_module == "gas" &&
                              (model.history_metric == "gas_pressure_p20" ||
                               model.history_metric == "gas_pressure");
    const bool gas_density = model.history_module == "gas" &&
                             model.history_metric == "gas_density";
    if (gas_pressure) {
        low = std::floor(low * 1000) / 1000;
        high = std::max(low + 0.01, std::ceil(high * 1000) / 1000);
    } else if (gas_density) {
        low = std::floor(low * 10) / 10;
        high = std::max(low + 0.1, std::ceil(high * 10) / 10);
    } else if (model.history_module == "gas" && model.history_metric == "gas_status") {
        low = 0;
        high = 1;
    } else if (model.history_module == "breaker_state") {
        low = std::floor(low * 100) / 100;
        high = std::max(low + 0.01, std::ceil(high * 100) / 100);
    } else {
        low = std::floor(low / 5) * 5;
        high = std::max(low + 5, std::ceil(high / 5) * 5);
    }
    auto first = cJSON_GetArrayItem(series, 0);
    const auto unit = Text(first, "unit");
    const auto metric = Text(first, "metric");
    const std::string metric_name = model.history_module == "environment"
                                        ? (model.history_metric == "humidity_pct"
                                               ? (en_ ? "Humidity" : "湿度")
                                               : (en_ ? "Temperature" : "温度"))
                                    : model.history_module == "breaker_state"
                                        ? (en_ ? "Opening count" : "分闸次数")
                                    : model.history_module == "pd"
                                        ? (en_ ? "PD amplitude" : "局放幅值")
                                    : model.history_module == "electrical"
                                        ? (en_ ? "Active power" : "有功功率")
                                    : model.history_module == "gas"
                                        ? (model.history_metric == "gas_pressure"
                                               ? (en_ ? "Gas pressure" : "实时压力")
                                           : model.history_metric == "gas_temperature"
                                               ? (en_ ? "Gas temperature" : "气体温度")
                                           : model.history_metric == "gas_density"
                                               ? (en_ ? "Gas density" : "气体密度")
                                           : model.history_metric == "gas_status"
                                               ? (en_ ? "Gas status" : "气压状态")
                                               : (en_ ? "P20 pressure" : "P20压力"))
                                        : metric.substr(0, std::min<size_t>(3, metric.size()));
    Label(0, 0, 300, metric_name + "  " + model.period + "  " + unit, font_);
    const int left = model.history_module == "breaker_state" || gas_pressure ? 54 : 32;
    const int top = 27, width = 299 - left, height = 120;
    const int date_y = top + height + 6;
    for (int i = 0; i < 4; ++i) {
        grid_[i] = {{{static_cast<lv_value_precise_t>(left),
                      static_cast<lv_value_precise_t>(top + i * height / 3)},
                     {static_cast<lv_value_precise_t>(left + width),
                      static_cast<lv_value_precise_t>(top + i * height / 3)}}};
        auto line = lv_line_create(body_);
        lv_line_set_points(line, grid_[i].data(), 2);
        lv_obj_set_style_line_color(line, lv_color_hex(0xC9DCD3), 0);
        lv_obj_set_style_line_width(line, 1, 0);
        char tick[16];
        std::snprintf(tick, sizeof(tick), gas_pressure ? "%.3f"
                                           : gas_density || model.history_metric == "gas_status"
                                               ? "%.1f" : "%.0f",
                      high - i * (high - low) / 3);
        Label(0, top - 7 + i * height / 3, left - 3, tick, &lv_font_montserrat_14);
    }
    const auto start = Item(data, "start"), end = Item(data, "end");
    if (!cJSON_IsNumber(start) || !cJSON_IsNumber(end) || end->valuedouble <= start->valuedouble)
        return;
    constexpr uint32_t colors[] = {0x159657, 0xCB6526, 0x346EC2};
    for (int i = 0; i < count; ++i) {
        const uint32_t color = model.history_module == "environment" &&
                                       model.history_metric == "humidity_pct"
                                   ? 0x27BFCB : colors[i];
        auto s = cJSON_GetArrayItem(series, i);
        auto trend = Item(s, "trend");
        int n = 0;
        for (int j = 0; j < cJSON_GetArraySize(trend) && n < 32; ++j) {
            auto item = cJSON_GetArrayItem(trend, j);
            auto x = cJSON_GetArrayItem(item, 0), y = cJSON_GetArrayItem(item, 1);
            if (!cJSON_IsNumber(x) || !cJSON_IsNumber(y))
                continue;
            curves_[i][n++] = {
                static_cast<lv_value_precise_t>(
                    left + width * std::clamp((x->valuedouble - start->valuedouble) /
                                                  (end->valuedouble - start->valuedouble),
                                              0.0, 1.0)),
                static_cast<lv_value_precise_t>(top +
                                                height * (high - y->valuedouble) / (high - low))};
        }
        if (n >= 2) {
            auto line = lv_line_create(body_);
            lv_line_set_points(line, curves_[i].data(), n);
            lv_obj_set_style_line_color(line, lv_color_hex(color), 0);
            lv_obj_set_style_line_width(line, 2, 0);
        } else if (n == 1) {
            auto dot = lv_obj_create(body_);
            Plain(dot);
            lv_obj_set_pos(dot, curves_[i][0].x - 3, curves_[i][0].y - 3);
            lv_obj_set_size(dot, 6, 6);
            lv_obj_set_style_radius(dot, 3, 0);
            lv_obj_set_style_bg_color(dot, lv_color_hex(color), 0);
            lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        }
        if (count > 1)
            Label(i * 100, date_y + 20, 98, Text(s, "metric").substr(0, 3),
                  &lv_font_montserrat_14, color);
    }
    for (int i = 0; i < 2; ++i) {
        const std::time_t epoch =
            static_cast<std::time_t>((i ? end : start)->valuedouble + 8 * 3600 - (i ? 1 : 0));
        std::tm date{};
#ifdef _WIN32
        gmtime_s(&date, &epoch);
#else
        gmtime_r(&epoch, &date);
#endif
        char text[20];
        std::strftime(text, sizeof(text),
                      end->valuedouble - start->valuedouble <= 86400 ? "%m/%d %H:%M" : "%Y-%m-%d",
                      &date);
        Label(i ? 215 : left, date_y, 90, text, &lv_font_montserrat_14);
    }
}

void UiView::Passport(const UiModel& model, const cJSON* result) {
    const auto data = Item(result, "data");
    const auto nameplate = Item(data, "nameplate") ? Item(data, "nameplate")
                           : Item(data, "fields")  ? data
                                                    : Item(result, "nameplate");
    const auto fields = Item(nameplate, "fields");
    const auto device_id = Text(nameplate, "device_id", "--");
    auto small = [this](int x, int y, int width, const char* text, const lv_font_t* font,
                        uint32_t color, int scale, bool right = false) {
        auto label = Label(x, y, width, text, font, color);
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        lv_obj_set_height(label, 22);
        lv_obj_set_style_transform_pivot_x(label, 0, 0);
        lv_obj_set_style_transform_pivot_y(label, 0, 0);
        lv_obj_set_style_transform_scale(label, scale, 0);
        if (right)
            lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_RIGHT, 0);
        return label;
    };
    auto brand = Label(8, 10, 160, "RM AirSet", &font_noto_sans_basic_30_4, 0xEDF6F8);
    lv_obj_set_style_transform_pivot_x(brand, 0, 0);
    lv_obj_set_style_transform_pivot_y(brand, 0, 0);
    lv_obj_set_style_transform_scale(brand, 190, 0);
    small(8, 45, 220, "Gas-Insulated Ring Main Unit", &lv_font_montserrat_14, 0xA6BBC2, 145);
    constexpr const char* names_zh[] = {"额定电压", "额定电流", "短路开断电流", "额定频率",
                                        "设备编号"};
    constexpr const char* names_en[] = {"Voltage", "Current", "Breaking", "Frequency", "Device ID"};
    const std::string values[] = {
        Value(Item(fields, "rated_voltage_kv"), "value", " kV", 0),
        Value(Item(fields, "rated_current_a"), "value", " A", 0),
        Value(Item(fields, "short_circuit_breaking_current_ka"), "value", " kA"),
        Value(Item(fields, "rated_frequency_hz"), "value", " Hz", 0),
        device_id};
    for (int i = 0; i < 5; ++i) {
        const int y = 76 + i * 23;
        small(8, y, 112, en_ ? names_en[i] : names_zh[i], font_, 0xA6BBC2, en_ ? 186 : 146);
        small(72, y, 78, values[i].c_str(), &lv_font_montserrat_14, 0xEDF6F8, 190, true);
    }
    const auto status = Text(result, "status");
    const auto url = model.PassportUrl();
    if (status != "ok" && url.empty()) {
        Label(0, 25, 300,
              en_ ? "No completed snapshot.\nReturn to a business page."
                  : "尚无完成的查询快照\n请返回业务页加载");
        return;
    }
    if (url.empty()) {
        Label(0, 18, 300, en_ ? "Link not configured" : "档案链接未配置");
        Label(0, 62, 300,
              en_ ? "Configure the passport site\nbefore scanning. No QR is shown."
                  : "配置档案网站后\n才能生成可扫描二维码");
        return;
    }
    std::array<uint8_t, qrcodegen_BUFFER_LEN_FOR_VERSION(7)> temp{}, qr{};
    if (!qrcodegen_encodeText(url.c_str(), temp.data(), qr.data(), qrcodegen_Ecc_LOW, 1, 7,
                              qrcodegen_Mask_AUTO, true)) {
        Label(0, 25, 300, en_ ? "Link too long for this screen" : "链接过长，请配置短地址");
        return;
    }
    const int modules = qrcodegen_getSize(qr.data()), scale = 185 / (modules + 8);
    const int side = (modules + 8) * scale;
    std::fill(qr_pixels_.begin(), qr_pixels_.end(), 255);
    for (int y = 0; y < modules; ++y)
        for (int x = 0; x < modules; ++x)
            if (qrcodegen_getModule(qr.data(), x, y))
                for (int dy = 0; dy < scale; ++dy)
                    for (int dx = 0; dx < scale; ++dx) {
                        size_t index = ((y + 4) * scale + dy) * side + (x + 4) * scale + dx;
                        qr_pixels_[2 * index] = qr_pixels_[2 * index + 1] = 0;
                    }
    if (qr_image_.data)
        lv_image_cache_drop(&qr_image_);
    qr_image_ = {};
    qr_image_.header.magic = LV_IMAGE_HEADER_MAGIC;
    qr_image_.header.cf = LV_COLOR_FORMAT_RGB565;
    qr_image_.header.w = side;
    qr_image_.header.h = side;
    qr_image_.header.stride = side * 2;
    qr_image_.data_size = side * side * 2;
    qr_image_.data = qr_pixels_.data();
    auto image = lv_image_create(body_);
    lv_obj_set_pos(image, 134 + (185 - side) / 2, 2);
    lv_image_set_src(image, &qr_image_);
    auto hint = small(134, 190, en_ ? 263 : 296, en_ ? "Scan for details" : "扫码获取更多信息",
                      en_ ? &lv_font_montserrat_14 : font_, 0xA6BBC2, en_ ? 180 : 160);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
}

void UiView::Row(int row, const std::string& name, const std::string& value, uint32_t color) {
    auto label = Label(0, row * 21, en_ ? 304 : 430, name + "  " + value, font_, color);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_height(label, 21);
    if (!en_) {
        lv_obj_set_style_transform_pivot_x(label, 0, 0);
        lv_obj_set_style_transform_pivot_y(label, 0, 0);
        lv_obj_set_style_transform_scale(label, 180, 0);
    }
}

void UiView::Gas(const cJSON* data) {
    CompactLabel(0, 0, 304, en_ ? "Gas pressure monitoring" : "气压监测", 0xA9B9BE);
    const char* keys[] = {"gas_pressure_p20", "gas_pressure", "gas_temperature", "gas_density"};
    const char* zh[] = {"P20压力", "实时压力", "气体温度", "气体密度"};
    const char* english[] = {"P20 pressure", "Current pressure", "Gas temperature", "Gas density"};
    for (int index = 0; index < 4; ++index) {
        const int x = (index % 2) * 154;
        const int y = 24 + (index / 2) * 82;
        auto card = lv_obj_create(body_);
        Plain(card);
        lv_obj_set_pos(card, x, y);
        lv_obj_set_size(card, 150, 78);
        lv_obj_set_style_radius(card, 5, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x142127), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        auto heading = lv_label_create(card);
        lv_obj_set_pos(heading, 8, 5);
        lv_obj_set_width(heading, en_ ? 134 : 190);
        lv_obj_set_style_text_font(heading, font_, 0);
        lv_obj_set_style_text_color(heading, lv_color_hex(0xA9B9BE), 0);
        lv_label_set_long_mode(heading, LV_LABEL_LONG_CLIP);
        if (!en_) {
            lv_obj_set_style_transform_pivot_x(heading, 0, 0);
            lv_obj_set_style_transform_scale(heading, 180, 0);
        }
        lv_label_set_text(heading, en_ ? english[index] : zh[index]);
        auto number = lv_label_create(card);
        lv_obj_set_pos(number, 8, 27);
        lv_obj_set_width(number, 134);
        lv_obj_set_style_text_font(number, &font_noto_sans_basic_20_4, 0);
        lv_obj_set_style_text_color(number, lv_color_hex(index == 0 ? 0x3DCD58 : 0xF4F7F6), 0);
        const int decimals = index < 2 ? 3 : index == 2 ? 1 : 2;
        lv_label_set_text(number, Value(data, keys[index], "", decimals).c_str());
        auto unit = lv_label_create(card);
        lv_obj_set_pos(unit, 8, 56);
        lv_obj_set_width(unit, 134);
        lv_obj_set_style_text_font(unit, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(unit, lv_color_hex(0xA9B9BE), 0);
        lv_label_set_text(unit, index < 2 ? "bar abs." : index == 2 ? "°C" : "kg/m³");
    }
}

void UiView::Business(Page page, const cJSON* data) {
    auto row = [this, data](int n, const char* zh, const char* en, const char* key,
                            const char* unit = "", int decimals = 1) {
        Row(n, en_ ? en : zh, Value(data, key, unit, decimals));
    };
    if (page == Page::Environment) {
        Environment(data);
    } else if (page == Page::Breaker) {
        Mechanics(data);
    } else if (page == Page::BreakerEvent) {
        MechanicsEvents(data);
    } else if (page == Page::BreakerGeometry) {
        row(0, "开距", "Gap", "gap_deg", "°");
        row(1, "总行程", "Total travel", "total_travel_deg", "°");
        row(2, "分闸过冲", "Open overshoot", "opening_overshoot_deg", "°");
        row(3, "分闸反弹", "Open rebound", "opening_rebound_deg", "°");
        row(4, "分闸速度", "Open speed", "opening_speed_deg_ms", "°/ms");
        row(5, "合闸速度", "Close speed", "closing_speed_deg_ms", "°/ms");
    } else if (page == Page::BreakerLife) {
        Coils(data);
    } else if (page == Page::Pd) {
        PartialDischarge(data);
    } else if (page == Page::PdDetail) {
        Row(0, "",
            en_ ? "Phase: hist. 24h avg / max (pC)" : "相别：历史24h平均 / 最大(pC)");
        for (int p = 0; p < 3; ++p) {
            std::string phase(1, "ABC"[p]);
            Row(p + 1, phase,
                Value(data, (phase + ".mean_24h_pc").c_str()) +
                    " / " +
                    Value(data, (phase + ".peak_24h_pc").c_str()));
            Row(p + 4, phase + (en_ ? " type code" : "类型代码"),
                Value(data, (phase + ".type").c_str(), "", 0));
        }
    } else if (page == Page::Protection) {
        Protection(data);
    } else if (page == Page::ElectricalDetail) {
        row(0, "有功功率", "Active power", "active_kw", " kW");
        row(1, "无功功率", "Reactive power", "reactive_kvar", " kvar");
        row(2, "视在功率", "Apparent power", "apparent_kva", " kVA");
        row(3, "功率因数", "Power factor", "power_factor", "", 3);
        row(4, "有功电能", "Active energy", "active_kwh", " kWh");
        row(5, "无功电能", "Reactive energy", "reactive_kvarh", " kvarh");
        Row(6, "", en_ ? "Read only / no setting changes" : "只读展示，不修改保护定值");
    } else if (page == Page::Alarms || page == Page::AlarmDetail) {
        auto events = Item(data, "events");
        if (page == Page::Alarms) {
            const int count = cJSON_GetArraySize(events);
            const int shown = std::min(2, count);
            const bool more = cJSON_IsNumber(Item(data, "next_cursor"));
            auto when = [](const cJSON* event) {
                const auto details = Item(event, "data");
                const auto timestamp =
                    Text(details, "status") == "active"      ? Item(details, "last_observed_at")
                    : Text(details, "status") == "recovered" ? Item(details, "recovered_at")
                                                             : Item(event, "timestamp");
                if (!cJSON_IsNumber(timestamp) || timestamp->valuedouble < 0 ||
                    timestamp->valuedouble >= 4102444800.0)
                    return std::string("--");
                const std::time_t epoch =
                    static_cast<std::time_t>(timestamp->valuedouble + 8 * 3600);
                std::tm date{};
#ifdef _WIN32
                gmtime_s(&date, &epoch);
#else
                gmtime_r(&epoch, &date);
#endif
                char text[16];
                std::strftime(text, sizeof(text), "%m/%d %H:%M", &date);
                return std::string(text);
            };
            Label(2, 2, 155, en_ ? "ALARM RECORDS" : "告警记录", nullptr, 0xA9B9BE);
            auto count_label = Label(177, 2, 126, std::to_string(count) + (more ? "+" : ""),
                                     &lv_font_montserrat_14, count ? 0xFF8B5C : 0x3DCD58);
            lv_obj_set_style_text_align(count_label, LV_TEXT_ALIGN_RIGHT, 0);
            for (int i = 0; i < shown; ++i) {
                auto event = cJSON_GetArrayItem(events, i);
                auto evidence = Item(event, "data");
                const auto severity = Text(evidence, "severity");
                const bool recovered = Text(evidence, "status") == "recovered";
                const int y = 27 + i * 38;
                const auto point = Text(evidence, "point_id", Text(evidence, "module"));
                const bool cable_rise = Text(evidence, "field") == "T03.rise_k";
                const bool pd_mean =
                    Text(evidence, "module") == "pd" &&
                    Text(evidence, "field").find(".mean_24h_pc") != std::string::npos;
                CompactLabel(5, y, 165,
                             pd_mean ? point + (en_ ? " mean PD" : "相平均局放")
                             : point == "T03"
                                 ? (cable_rise ? (en_ ? "C cable rise" : "C相电缆头温升")
                                               : (en_ ? "C cable temp" : "C相电缆头温度"))
                                 : point,
                             0xF4F7F6);
                CompactLabel(5, y + 19, 164,
                             Value(evidence, "value") + "/" + Value(evidence, "threshold") + " " +
                                 Text(evidence, "unit"),
                             0xA9B9BE);
                auto badge = CompactLabel(207, y + 5, 95,
                                          recovered                ? (en_ ? "Recovered" : "已恢复")
                                          : severity == "critical" ? (en_ ? "Critical" : "严重")
                                          : severity == "alarm"    ? (en_ ? "Alarm" : "告警")
                                          : severity == "warning"  ? (en_ ? "Warning" : "预警")
                                                                   : "--",
                                          recovered                                       ? 0xA9B9BE
                                          : severity == "critical" || severity == "alarm" ? 0xFF4D4F
                                          : severity == "warning"                         ? 0xFFB547
                                                                  : 0x687780);
                lv_obj_set_style_text_align(badge, LV_TEXT_ALIGN_RIGHT, 0);
                auto time_label = CompactLabel(207, y + 21, 95, when(event), 0xA9B9BE);
                lv_obj_set_style_text_align(time_label, LV_TEXT_ALIGN_RIGHT, 0);
            }
            if (!count)
                CompactLabel(5, 32, 250, en_ ? "No alarm records" : "无告警记录", 0x3DCD58);
            const int section_y = count ? 112 : 70;
            Label(2, section_y, 220, en_ ? "RECENT OPERATIONS" : "最近操作事件", nullptr, 0xA9B9BE);
            auto operations = Item(data, "operation_events");
            const int operation_count = std::min(2, cJSON_GetArraySize(operations));
            for (int i = 0; i < operation_count; ++i) {
                auto operation = cJSON_GetArrayItem(operations, i);
                const auto action = Text(Item(operation, "data"), "action");
                const int y = section_y + 26 + i * 26;
                CompactLabel(5, y, 148,
                             action == "open"    ? (en_ ? "Breaker open" : "断路器分闸")
                             : action == "close" ? (en_ ? "Breaker close" : "断路器合闸")
                                                 : (en_ ? "Breaker event" : "断路器事件"));
                auto time_label = CompactLabel(179, y, 123, when(operation), 0xA9B9BE);
                lv_obj_set_style_text_align(time_label, LV_TEXT_ALIGN_RIGHT, 0);
            }
            if (!operation_count)
                CompactLabel(5, section_y + 27, 250, en_ ? "No operation events" : "无操作事件",
                             0xA9B9BE);
        } else {
            auto event = cJSON_GetArrayItem(events, 0);
            auto evidence = Item(event, "data");
            Row(0, en_ ? "Event detail" : "事件详情", "");
            Row(1, "", Text(event, "id", "--"));
            if (Text(event, "kind") == "maintenance") {
                Row(2, en_ ? "Status" : "状态",
                    Text(evidence, "status") == "completed" ? (en_ ? "Completed" : "已完成")
                                                            : "--");
                return;
            }
            Row(2, Text(evidence, "field"),
                Value(evidence, "value") + " / " + Value(evidence, "threshold") + " " +
                    Text(evidence, "unit"));
            auto text = Label(0, 66, en_ ? 304 : 430,
                              std::string(en_ ? "Cause requires on-site confirmation"
                                              : "原因需现场核查确认") + "\n" +
                                  Text(evidence, "recommendation", "--"));
            if (!en_) {
                lv_obj_set_style_transform_pivot_x(text, 0, 0);
                lv_obj_set_style_transform_pivot_y(text, 0, 0);
                lv_obj_set_style_transform_scale(text, 180, 0);
            }
        }
    } else if (page == Page::Inventory) {
        auto modules = Item(data, "modules");
        for (int i = 0; i < std::min(5, cJSON_GetArraySize(modules)); ++i) {
            auto module = cJSON_GetArrayItem(modules, i);
            if (Text(module, "id") == "breaker") {
                const auto model = Text(module, "suggested_model");
                const auto separator = model.find(" / ");
                Row(2, "breaker", model.substr(0, separator));
                Row(3, "", separator == std::string::npos ? "" : model.substr(separator + 3));
            } else
                Row(i > 2 ? i + 1 : i, Text(module, "id"), Text(module, "suggested_model"));
        }
        Row(6, "", en_ ? "Selection unverified" : "选型未经核准", 0xB34C22);
    } else {
        auto fields = Item(data, "fields");
        auto field = [this, fields](int n, const char* zh, const char* en, const char* key,
                                    const char* unit = "") {
            auto value = Item(Item(fields, key), "value");
            std::string text = cJSON_IsString(value)   ? value->valuestring
                               : cJSON_IsNumber(value) ? Value(Item(fields, key), "value", "", 0)
                                                       : "--";
            Row(n, en_ ? en : zh, text + unit);
        };
        if (page == Page::Asset) {
            field(0, "柜型", "Cabinet", "cabinet_type");
            field(1, "编号", "Serial", "serial_number");
            const auto manufacturer = Text(Item(fields, "manufacturer"), "value");
            Row(2, en_ ? "Manufacturer" : "制造商",
                manufacturer.substr(0, manufacturer.find(" (")));
            field(3, "生产日期", "Manufactured", "manufactured_on");
            field(4, "投运日期", "Commissioned", "commissioned_on");
            field(5, "外形尺寸", "Dimensions", "dimensions_mm", " mm");
        } else if (page == Page::AssetRatings) {
            field(0, "额定电压", "Rated voltage", "rated_voltage_kv", " kV");
            field(1, "额定电流", "Rated current", "rated_current_a", " A");
            field(2, "额定频率", "Rated frequency", "rated_frequency_hz", " Hz");
            field(3, "短时耐受电流", "Short-time current", "short_time_withstand_ka", " kA");
            field(4, "短时持续时间", "Duration", "short_time_duration_s", " s");
            // Both values come from the same nameplate envelope.
            Row(5, en_ ? "PF / impulse (kV)" : "工频 / 雷电耐压(kV)",
                Value(Item(fields, "power_frequency_withstand_kv"), "value", "", 0) + " / " +
                    Value(Item(fields, "lightning_impulse_withstand_kv"), "value", "", 0));
        } else {
            field(0, "内部电弧等级", "IAC", "iac");
            field(1, "运行连续性", "LSC", "lsc");
            field(2, "隔板类别", "Partition", "partition_class");
            field(3, "防护等级", "IP", "ip");
            Row(4, "",
                en_ ? "Approved documents: " +
                          std::to_string(cJSON_GetArraySize(Item(data, "approved_documents")))
                    : "批准资料数：" +
                          std::to_string(cJSON_GetArraySize(Item(data, "approved_documents"))));
            Row(5, "", en_ ? "Real equipment control: disabled" : "不支持真实设备控制");
        }
    }
}

void UiView::Summary(const cJSON* data) {
    if (Item(data, "breaker")) {
        Row(0, en_ ? "Breaker" : "断路器", Text(data, "breaker", "--"));
        Row(1, en_ ? "Truck" : "手车", Text(data, "truck", "--"));
        Row(2, en_ ? "Earth switch" : "接地开关", Text(data, "earth_switch", "--"));
        auto interlock = Item(data, "interlock_ok");
        Row(3, en_ ? "Interlock" : "联锁",
            cJSON_IsBool(interlock) ? (cJSON_IsTrue(interlock) ? "OK" : "FAULT") : "--");
        return;
    }
    const char* keys[] = {"humidity_pct", "closing_time_ms", "opening_count", "B.amplitude_pc",
                          "active_kw"};
    for (const char* key : keys) {
        if (cJSON_IsNumber(Item(data, key))) {
            Label(0, 14, 300, key, &lv_font_montserrat_14);
            Label(0, 55, 300, Value(data, key), &font_noto_sans_basic_30_4);
            return;
        }
    }
    Label(0, 35, 300, en_ ? "Query result ready" : "查询结果已就绪");
}
}  // namespace rma_demo
