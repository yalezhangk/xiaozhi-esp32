#pragma once

#include <lvgl.h>
#include <array>
#include <vector>
#include "device_state.h"
#include "lvgl_image.h"
#include "rma_ui_model.h"

namespace rma_demo {

// All methods are called while the owning display lock is held. No file or network I/O.
class UiView {
public:
    void Create(lv_obj_t* parent);
    void Show(const UiModel& model, const cJSON* result, const lv_font_t* text_font);
    void Hide(bool hidden);
    void ShowStandby(bool listening, bool online, bool english, const lv_font_t* text_font,
                     const lv_font_t* icon_font);
    void UpdateStandbyFonts(const lv_font_t* text_font, const lv_font_t* icon_font);
    void HideStandby();
    void ShowPermission(const lv_font_t* text_font);
    void SetPermissionResult(bool camera_unavailable);
    void SetPermissionCameraUnavailable();
    void SetPermissionFrame(std::unique_ptr<LvglImage> image);
    void HidePermission();
    void UpdateHeader(DeviceState state, bool thinking, const char* network_icon,
                      const lv_font_t* icon_font, const lv_font_t* text_font,
                      bool listening_ready_hint = false);
    bool Created() const { return root_ != nullptr; }

private:
    lv_obj_t* Label(int x, int y, int width, const std::string& text,
                    const lv_font_t* font = nullptr, uint32_t color = 0xF4F7F6);
    lv_obj_t* CompactLabel(int x, int y, int width, const std::string& text,
                           uint32_t color = 0xF4F7F6);
    void Overview(const cJSON* data, bool fallback);
    void CreateOverview();
    void SetOverviewLabel(size_t index, const std::string& text, uint32_t color);
    void Thermal(const cJSON* data, bool fallback = false);
    void Environment(const cJSON* data);
    void Gas(const cJSON* data);
    void Mechanics(const cJSON* data);
    void MechanicsEvents(const cJSON* data);
    void Coils(const cJSON* data);
    void DrawPreview(const cJSON* preview, const char* key, int slot, int y,
                     uint32_t color);
    void Protection(const cJSON* data);
    void PartialDischarge(const cJSON* data);
    void Detail(const cJSON* data);
    void History(const UiModel& model, const cJSON* data);
    void Passport(const UiModel& model, const cJSON* result);
    void Summary(const cJSON* data);
    void Business(Page page, const cJSON* data);
    void Row(int row, const std::string& name, const std::string& value, uint32_t color = 0xF4F7F6);
    lv_obj_t* root_ = nullptr;
    lv_obj_t* standby_ = nullptr;
    lv_obj_t* permission_ = nullptr;
    lv_obj_t* permission_image_object_ = nullptr;
    lv_obj_t* permission_status_ = nullptr;
    std::unique_ptr<LvglImage> permission_image_;
    lv_obj_t* standby_status_ = nullptr;
    lv_obj_t* standby_hint_ = nullptr;
    lv_obj_t* standby_title_ = nullptr;
    lv_obj_t* standby_tagline_ = nullptr;
    lv_obj_t* standby_footer_ = nullptr;
    const lv_font_t* standby_text_font_ = nullptr;
    const lv_font_t* standby_icon_font_ = nullptr;
    lv_obj_t* title_ = nullptr;
    lv_obj_t* unit_label_ = nullptr;
    lv_obj_t* body_ = nullptr;
    lv_obj_t* header_ = nullptr;
    lv_obj_t* brand_label_ = nullptr;
    lv_obj_t* ai_label_ = nullptr;
    lv_obj_t* wifi_label_ = nullptr;
    lv_obj_t* overview_ = nullptr;
    lv_obj_t* health_arc_ = nullptr;
    lv_obj_t* gas_unit_label_ = nullptr;
    lv_obj_t* gas_status_label_ = nullptr;
    std::array<lv_obj_t*, 20> overview_labels_{};
    std::array<uint32_t, 20> overview_colors_{};
    uint32_t arc_color_ = 0;
    uint32_t ai_color_ = 0;
    const lv_font_t* header_text_font_ = nullptr;
    const lv_font_t* header_icon_font_ = nullptr;
    std::array<lv_obj_t*, 10> page_dots_{};
    const lv_font_t* font_ = nullptr;
    bool en_ = false;
    Page rendered_page_ = Page::Count;
    std::string rendered_result_;
    std::string rendered_language_;
    const lv_font_t* rendered_font_ = nullptr;
    bool rendered_loading_ = false;
    std::array<std::array<lv_point_precise_t, 32>, 3> curves_{};
    std::array<std::array<lv_point_precise_t, 2>, 4> grid_{};
    std::vector<uint8_t> qr_pixels_;
    lv_image_dsc_t qr_image_{};
};
}  // namespace rma_demo
