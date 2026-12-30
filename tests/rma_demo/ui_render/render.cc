// Render the production LVGL widgets using the exact 32-bit CBin font layout.
#include "cbin_font.h"
#include "rma_ui.h"
#include "material_symbols.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_material_symbols_20_4);

namespace {
// Host fixture only: verify LVGL detaches an image before its backing storage dies.
class PreviewImage : public LvglImage {
public:
    explicit PreviewImage(int& released) : released_(released), pixels_(224 * 168, 0x1668) {
        descriptor_.header.magic = LV_IMAGE_HEADER_MAGIC;
        descriptor_.header.cf = LV_COLOR_FORMAT_RGB565;
        descriptor_.header.w = 224;
        descriptor_.header.h = 168;
        descriptor_.header.stride = 448;
        descriptor_.data_size = pixels_.size() * sizeof(uint16_t);
        descriptor_.data = reinterpret_cast<const uint8_t*>(pixels_.data());
    }
    ~PreviewImage() override { ++released_; }
    const lv_img_dsc_t* image_dsc() const override { return &descriptor_; }

private:
    int& released_;
    std::vector<uint16_t> pixels_;
    lv_img_dsc_t descriptor_{};
};
std::vector<uint8_t> Read(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}
bool HasVisibleText(lv_obj_t* object, const char* text) {
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN))
        return false;
    if (lv_obj_check_type(object, &lv_label_class) &&
        std::string(lv_label_get_text(object)) == text)
        return true;
    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
        if (HasVisibleText(lv_obj_get_child(object, i), text))
            return true;
    return false;
}
void U32(std::ofstream& stream, uint32_t value) {
    for (int i = 0; i < 4; ++i)
        stream.put(static_cast<char>(value >> (i * 8)));
}
void U16(std::ofstream& stream, uint16_t value) {
    stream.put(static_cast<char>(value));
    stream.put(static_cast<char>(value >> 8));
}
}  // namespace

int main(int argc, char** argv) {
    if ((argc != 6 && argc != 7) || sizeof(void*) != 4)
        return 2;
    const auto bytes = Read(argv[1]);
    if (bytes.empty())
        return 3;
    const std::string json(bytes.begin(), bytes.end());
    auto font_data = Read(argv[3]);
    if (font_data.empty())
        return 4;
    lv_init();
    auto common = cbin_font_create(font_data.data());
    if (!common)
        return 5;
    auto font = font_noto_sans_basic_20_4;
    font.fallback = common;
    auto display = lv_display_create(320, 240);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_ARGB8888);
    std::vector<uint8_t> pixels(320 * 240 * 4);
    lv_display_set_buffers(display, pixels.data(), nullptr, pixels.size(),
                           LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(
        display, [](lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); });
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0xFFFFFF), 0);
    auto status = lv_label_create(lv_screen_active());
    lv_label_set_text(status, "Wi-Fi / Ready");
    lv_obj_set_style_text_font(status, &lv_font_montserrat_14, 0);
    rma_demo::UiModel model;
    model.Accept(json, argv[4]);
    if (argc == 7) {
        const auto pending_bytes = Read(argv[6]);
        if (pending_bytes.empty())
            return 8;
        model.Accept(std::string(pending_bytes.begin(), pending_bytes.end()), argv[4]);
    }
    std::string page_name(argv[5]);
    const bool after_standby = page_name.ends_with("-after-standby");
    if (after_standby)
        page_name.resize(page_name.size() - std::string("-after-standby").size());
    rma_demo::Page selected;
    const bool standby = page_name == "standby";
    const bool permission = page_name.starts_with("permission");
    if (page_name.starts_with("permission-from-")) {
        if (!rma_demo::ParsePage(page_name.substr(16), selected))
            return 11;
        model.Select(selected);
    }
    if (!standby && !permission && !rma_demo::ParsePage(page_name, selected))
        return 6;
    if (!standby && !permission && model.page != selected)
        model.Select(selected);
    int released = 0;
    rma_demo::UiView view;
    view.Create(lv_screen_active());
    CJsonUniquePtr payload(cJSON_Parse(model.Result().c_str()));
    if (after_standby) {
        view.ShowStandby(false, true, model.language == "en", &font,
                         &font_material_symbols_20_4);
        lv_refr_now(display);
    }
    view.Show(model, payload.get(), &font);
    view.UpdateHeader(kDeviceStateIdle, false, MATERIAL_SYMBOLS_WIFI,
                      &font_material_symbols_20_4, &font);
    if (!HasVisibleText(lv_screen_active(), model.language == "en" ? "WAITING" : "待唤醒"))
        return 12;
    if (standby)
        view.ShowStandby(false, true, model.language == "en", &font,
                         &font_material_symbols_20_4);
    if (permission) {
        view.ShowPermission(&font);
        if (!HasVisibleText(lv_screen_active(), model.language == "en" ? "AI ONLINE" : "AI在线"))
            return 13;
        if (HasVisibleText(lv_screen_active(), "Nameplate & QR Code") ||
            HasVisibleText(lv_screen_active(), "电子铭牌及二维码") ||
            HasVisibleText(lv_screen_active(), "°C"))
            return 14;
        view.SetPermissionFrame(std::make_unique<PreviewImage>(released));
        view.SetPermissionFrame(std::make_unique<PreviewImage>(released));
        if (released != 1)
            return 9;
        if (page_name == "permission-result")
            view.SetPermissionResult(false);
        else if (page_name == "permission-unavailable")
            view.SetPermissionResult(true);
        else if (page_name == "permission-home") {
            view.HidePermission();
            if (released != 2)
                return 10;
            model.Select(rma_demo::Page::Overview);
            view.Show(model, payload.get(), &font);
        }
    }
    lv_refr_now(display);
    // The physical panel is opaque RGB565; BMP's unused alpha byte must also be opaque.
    for (size_t i = 3; i < pixels.size(); i += 4)
        pixels[i] = 255;
    std::ofstream image(argv[2], std::ios::binary);
    image.put('B');
    image.put('M');
    U32(image, 54 + pixels.size());
    U32(image, 0);
    U32(image, 54);
    U32(image, 40);
    U32(image, 320);
    U32(image, static_cast<uint32_t>(-240));
    U16(image, 1);
    U16(image, 32);
    U32(image, 0);
    U32(image, pixels.size());
    U32(image, 2835);
    U32(image, 2835);
    U32(image, 0);
    U32(image, 0);
    image.write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
    const auto rejected = cJSON_GetObjectItemCaseSensitive(payload.get(), "render_reject_text");
    if (cJSON_IsString(rejected) && HasVisibleText(lv_screen_active(), rejected->valuestring)) {
        std::cerr << "FAIL: unexpected visible text: " << rejected->valuestring << std::endl;
        return 15;
    }
    const auto expected = cJSON_GetObjectItemCaseSensitive(payload.get(), "render_expect_text");
    if (cJSON_IsString(expected) && !HasVisibleText(lv_screen_active(), expected->valuestring)) {
        std::cerr << "FAIL: missing visible text: " << expected->valuestring << std::endl;
        return 16;
    }
    std::cout << "PASS: production LVGL 320x240 rendered " << argv[2] << std::endl;
    return image.good() ? 0 : 7;
}
