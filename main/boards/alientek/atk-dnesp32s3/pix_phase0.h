#pragma once

#include "display/lcd_display.h"
#include "pix_mcp.h"
#include "pix_ui.h"

#include <memory>
#include <string>
#include <cstdint>
#include <atomic>

inline constexpr char kPixTfMountPath[] = "/sdcard";

// Business UI stays within the existing board identity and display subclass.
class PixPhase0Display : public SpiLcdDisplay {
public:
    using SpiLcdDisplay::SpiLcdDisplay;
    ~PixPhase0Display() override;
    void SetupUI() override;
    void SetChatMessage(const char* role, const char* content) override;
    void SetStatus(const char* status) override;
    void ShowListeningReadyHint() override;
    void ShowNotification(const char* notification, int duration_ms = 3000) override;
    void UpdateStatusBar(bool update_all = false) override;
    void SetTheme(Theme* theme) override;
    void Navigate(int direction);
    void Home();

private:
    void CancelBusinessTimer();
    void RestartBusinessTimer();
    void HandleVoiceState(DeviceState state);
    void ShowStandby(bool listening);
    void Open(pix_demo::Page page);
    void Draw();
    void Render(const std::string& result, const std::string& language, bool business_query);
    bool BusinessAllowed() const;
    std::unique_ptr<pix_demo::Runtime> runtime_;
    pix_demo::UiModel model_;
    pix_demo::UiView view_;
    esp_timer_handle_t business_timer_ = nullptr;
    int state_listener_id_ = -1;
    std::atomic<uint32_t> business_timer_generation_{0};
    std::atomic<int64_t> business_deadline_us_{0};
    bool voice_session_active_ = false;
    bool manual_navigation_ = false;
    std::atomic<bool> thinking_{false};
    std::atomic<int64_t> notification_until_us_{0};
    int64_t listening_hint_until_us_ = 0;
};
