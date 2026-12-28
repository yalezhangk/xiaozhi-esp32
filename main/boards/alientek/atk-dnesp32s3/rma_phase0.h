#pragma once

#include "display/lcd_display.h"
#include "rma_mcp.h"
#include "rma_ui.h"

#include <memory>
#include <string>
#include <cstdint>
#include <atomic>

inline constexpr char kRmaTfMountPath[] = "/sdcard";

// Business UI stays within the existing board identity and display subclass.
class RmaPhase0Display : public SpiLcdDisplay {
public:
    using SpiLcdDisplay::SpiLcdDisplay;
    ~RmaPhase0Display() override;
    void SetupUI() override;
    void SetChatMessage(const char* role, const char* content) override;
    void SetStatus(const char* status) override;
    void ShowListeningReadyHint() override;
    void ShowNotification(const char* notification, int duration_ms = 3000) override;
    void UpdateStatusBar(bool update_all = false) override;
    void SetTheme(Theme* theme) override;
    void Navigate(int direction);
    void Home();
    bool StartPermissionFlow() override;
    // Reuse the application guard for exclusive local playback.
    bool IsPermissionFlowActive() const override {
        return permission_active_.load() || nameplate_audio_active_.load();
    }
    void SetPermissionFrame(std::unique_ptr<LvglImage> image);

private:
    void CancelBusinessTimer();
    void RestartBusinessTimer();
    void BusinessTimerTick();
    void StartNameplateAudio();
    static void NameplateAudioTask(void* context);
    void HandleVoiceState(DeviceState state);
    void ShowStandby(bool listening);
    void Open(rma_demo::Page page);
    void Draw();
    void Render(const std::string& result, const std::string& language, bool business_query);
    void PermissionTick();
    void FinishPermissionFlow();
    void CameraUnavailable();
    static void PreviewTask(void* context);
    bool StartPermissionAudio(bool result);
    static void PermissionAudioTask(void* context);
    bool BusinessAllowed() const;
    std::unique_ptr<rma_demo::Runtime> runtime_;
    rma_demo::UiModel model_;
    rma_demo::UiView view_;
    esp_timer_handle_t business_timer_ = nullptr;
    esp_timer_handle_t permission_timer_ = nullptr;
    std::shared_ptr<std::atomic<bool>> permission_alive_ =
        std::make_shared<std::atomic<bool>>(true);
    std::atomic<bool> permission_active_{false};
    std::atomic<bool> permission_tick_pending_{false};
    std::atomic<bool> preview_stop_{false};
    std::atomic<bool> preview_running_{false};
    std::atomic<bool> audio_task_running_{false};
    std::atomic<bool> first_audio_queued_{false};
    std::atomic<bool> second_audio_queued_{false};
    std::atomic<bool> camera_unavailable_{false};
    std::atomic<uint32_t> permission_generation_{0};
    int64_t permission_started_us_ = 0;
    std::atomic<bool> permission_result_shown_{false};
    bool permission_exit_started_ = false;
    bool first_audio_done_ = false;
    bool first_audio_started_ = false;
    bool second_audio_done_ = false;
    bool second_audio_started_ = false;
    bool permission_home_pending_ = false;
    int state_listener_id_ = -1;
    std::atomic<uint32_t> business_timer_generation_{0};
    std::atomic<bool> business_tick_pending_{false};
    std::atomic<int64_t> business_deadline_us_{0};
    std::atomic<bool> nameplate_audio_active_{false};
    std::atomic<bool> nameplate_audio_task_running_{false};
    bool voice_session_active_ = false;
    bool manual_navigation_ = false;
    std::atomic<bool> thinking_{false};
    std::atomic<int64_t> notification_until_us_{0};
    int64_t listening_hint_until_us_ = 0;
};
