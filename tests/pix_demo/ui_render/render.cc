// Render the production LVGL widgets using the exact 32-bit CBin font layout.
#include "cbin_font.h"
#include "material_symbols.h"
#include "pix_ui.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_material_symbols_20_4);

namespace {
std::vector<uint8_t> Read(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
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
    pix_demo::UiModel model;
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
    pix_demo::Page selected;
    const bool standby = page_name == "standby" || page_name == "standby-listening";
    const bool permission = page_name.starts_with("permission");
    if (!standby && !permission && !pix_demo::ParsePage(page_name, selected))
        return 6;
    if (!standby && !permission && model.page != selected)
        model.Select(selected);
    pix_demo::UiView view;
    view.Create(lv_screen_active());
    auto root = lv_obj_get_child(lv_screen_active(), 1);
    auto standby_panel = lv_obj_get_child(lv_screen_active(), 2);
    if (page_name == "alarms") {
        struct AlarmCase {
            const char* module;
            const char* severity;
            const char* status;
            double value;
            const char* zh;
            const char* en;
            uint32_t color;
        };
        const AlarmCase cases[] = {
            {"thermal", "warning", "active", 61.0, "预警", "Warning", 0xFFB547},
            {"thermal", "warning", "active", 48.3, "预警", "Warning", 0xFFB547},
            {"thermal", "warning", "active", 48.2, "预警", "Warning", 0xFFB547},
            {"environment", "warning", "active", 61.0, "预警", "Warning", 0xFFB547},
            {"thermal", "alarm", "active", 61.0, "告警", "Alarm", 0xFF4D4F},
            {"thermal", "critical", "active", 61.0, "告警", "Alarm", 0xFF4D4F},
            {"thermal", "normal", "active", 48.2, "正常", "Normal", 0x3DCD58},
            {"thermal", "warning", "recovered", 61.0, "已恢复", "Recovered", 0xA9B9BE},
        };
        for (const auto& test : cases) {
            CJsonUniquePtr fixture(cJSON_Parse(
                R"({"status":"ok","ui_page":"alarms","data":{"events":[{"data":{"point_id":"T08","field":"T08.temperature_c","threshold":48.3}}]}})"));
            auto evidence = cJSON_GetObjectItem(
                cJSON_GetArrayItem(
                    cJSON_GetObjectItem(cJSON_GetObjectItem(fixture.get(), "data"), "events"), 0),
                "data");
            cJSON_AddStringToObject(evidence, "module", test.module);
            cJSON_AddStringToObject(evidence, "severity", test.severity);
            cJSON_AddStringToObject(evidence, "status", test.status);
            cJSON_AddNumberToObject(evidence, "value", test.value);
            char* encoded = cJSON_PrintUnformatted(fixture.get());
            pix_demo::UiModel test_model;
            test_model.Accept(encoded, argv[4]);
            cJSON_free(encoded);
            view.Show(test_model, fixture.get(), &font);
            auto body = lv_obj_get_child(root, 3);
            const char* expected = std::string(argv[4]) == "en" ? test.en : test.zh;
            bool found = false;
            for (uint32_t i = 0; i < lv_obj_get_child_count(body); ++i) {
                auto child = lv_obj_get_child(body, i);
                if (lv_obj_check_type(child, &lv_label_class) &&
                    std::string(lv_label_get_text(child)) == expected &&
                    (lv_color_to_u32(lv_obj_get_style_text_color(child, LV_PART_MAIN)) &
                     0xFFFFFF) == test.color)
                    found = true;
            }
            if (!found) {
                std::cerr << "FAIL: alarm badge " << test.module << '/' << test.severity << '/'
                          << test.status << '/' << test.value << " expected " << expected
                          << std::endl;
                return 17;
            }
        }
    }
    CJsonUniquePtr payload(cJSON_Parse(model.Result().c_str()));
    if (after_standby) {
        view.ShowStandby(false, true, model.language == "en", &font);
        lv_refr_now(display);
    }
    view.Show(model, payload.get(), &font);
    view.UpdateHeader(kDeviceStateIdle, false, MATERIAL_SYMBOLS_WIFI,
                      &font_material_symbols_20_4, &font);
    auto brand = lv_obj_get_child(lv_obj_get_child(root, 0), 0);
    if (std::string(lv_label_get_text(brand)) != "PIX" ||
        std::string(lv_label_get_text(lv_obj_get_child(standby_panel, 0))) != "PIX") {
        std::cerr << "FAIL: header and standby branding must be PIX" << std::endl;
        return 10;
    }
    if (standby)
        view.ShowStandby(page_name == "standby-listening", true, model.language == "en", &font);
    if (permission) {
        // Replay the previous business page -> standby -> wake transition.
        lv_refr_now(display);
        view.ShowStandby(false, true, model.language == "en", &font);
        lv_refr_now(display);
        view.ShowPermission(&font);
        view.UpdateHeader(kDeviceStateIdle, false, MATERIAL_SYMBOLS_WIFI,
                          &font_material_symbols_20_4, &font);
        auto ai_status = lv_obj_get_child(root, -2);
        if (std::string(lv_label_get_text(ai_status)) !=
            (model.language == "en" ? "AI ONLINE" : "AI在线")) {
            std::cerr << "FAIL: permission header must remain AI online after refresh" << std::endl;
            return 15;
        }
        auto title = lv_obj_get_child(root, 1);
        if (lv_obj_is_visible(title)) {
            std::cerr << "FAIL: previous business title remains visible over permission header: "
                      << lv_label_get_text(title) << std::endl;
            return 13;
        }
        if (lv_obj_is_visible(lv_obj_get_child(root, 2)) || !lv_obj_is_visible(brand)) {
            std::cerr << "FAIL: permission header must show PIX without the business unit"
                      << std::endl;
            return 14;
        }
        if (page_name == "permission-result")
            view.SetPermissionResult(false);
        else if (page_name == "permission-unavailable")
            view.SetPermissionResult(true);
        else if (page_name == "permission-waiting")
            view.SetPermissionCameraUnavailable();
        else if (page_name == "permission-reset") {
            view.SetPermissionResult(false);
            view.ShowPermission(&font);
        }
        lv_obj_update_layout(lv_screen_active());
        auto panel = lv_obj_get_child(root, -1);
        auto label = lv_obj_get_child(panel, -1);
        lv_area_t bounds;
        lv_obj_get_coords(label, &bounds);
        lv_obj_get_transformed_area(label, &bounds, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
        if (bounds.x1 < 0 || bounds.x2 >= 320 || bounds.y1 < 198 || bounds.y2 >= 240) {
            std::cerr << "FAIL: permission text outside its screen region: " << bounds.x1 << ','
                      << bounds.y1 << " - " << bounds.x2 << ',' << bounds.y2 << std::endl;
            return 9;
        }
    }
    lv_refr_now(display);
    if (standby) {
        int leftmost = 320;
        for (int y = 6; y < 30; ++y) {
            for (int x = 0; x < 118; ++x) {
                const size_t offset = (y * 320 + x) * 4;
                if (pixels[offset] > 150 && pixels[offset + 1] > 150 && pixels[offset + 2] > 150 &&
                    x < leftmost)
                    leftmost = x;
            }
        }
        if (leftmost < 8 || leftmost > 12) {
            std::cerr << "FAIL: standby PIX must start at the left margin, x=" << leftmost
                      << std::endl;
            return 12;
        }
        // Inspect only the ring's interior, excluding its border and nearby text.
        lv_area_t mic = {320, 240, -1, -1};
        for (int y = 43; y <= 83; ++y) {
            for (int x = 142; x <= 178; ++x) {
                const size_t offset = (y * 320 + x) * 4;
                const int green = pixels[offset + 1];
                if (green > 120 && green > pixels[offset + 2] * 2) {
                    mic.x1 = std::min(mic.x1, x);
                    mic.y1 = std::min(mic.y1, y);
                    mic.x2 = std::max(mic.x2, x);
                    mic.y2 = std::max(mic.y2, y);
                }
            }
        }
        if (mic.x2 - mic.x1 < 24 || mic.y2 - mic.y1 < 34 || std::abs(mic.x1 + mic.x2 - 319) > 2 ||
            std::abs(mic.y1 + mic.y2 - 125) > 2) {
            std::cerr << "FAIL: standby microphone must be large and centered: " << mic.x1 << ','
                      << mic.y1 << " - " << mic.x2 << ',' << mic.y2 << std::endl;
            return 16;
        }
    }
    if (permission && page_name != "permission-unavailable" && page_name != "permission-waiting") {
        int red = 0;
        int green = 0;
        for (size_t i = 198 * 320 * 4; i < pixels.size(); i += 4) {
            const int blue = pixels[i];
            const int g = pixels[i + 1];
            const int r = pixels[i + 2];
            red += r > 120 && g < 60 && blue < 60;
            green += g > 100 && g > r * 2 && blue < 130;
        }
        if (!green || (page_name == "permission-result" ? red == 0 : red != 0)) {
            std::cerr << "FAIL: permission text colors: red=" << red << ", green=" << green
                      << std::endl;
            return 11;
        }
    }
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
    std::cout << "PASS: production LVGL 320x240 rendered " << argv[2] << std::endl;
    return image.good() ? 0 : 7;
}
