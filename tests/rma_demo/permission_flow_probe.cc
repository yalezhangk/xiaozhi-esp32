#include <atomic>
#include <cassert>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_SPIRAM 2
#define ESP_OK 0
#define pdPASS 1
using esp_timer_handle_t = void*;
int64_t now_us = 0;
int timer_starts = 0, timer_stops = 0;
int64_t esp_timer_get_time() { return now_us; }
int esp_timer_start_periodic(void*, int) {
    ++timer_starts;
    return ESP_OK;
}
void esp_timer_stop(void*) { ++timer_stops; }
template <class... T>
int xTaskCreate(T...) {
    return pdPASS;
}
enum DeviceState {
    kDeviceStateIdle,
    kDeviceStateConnecting,
    kDeviceStateListening,
    kDeviceStateSpeaking
};
struct Audio {
    bool idle = true, wake = false;
    int resets = 0;
    std::deque<int> audio_decode_queue_, audio_playback_queue_;
    bool decode_in_flight_ = false, output_in_flight_ = false;
    bool IsPlaybackDrainedLocked() const;
    bool IsPlaybackIdle() { return idle && IsPlaybackDrainedLocked(); }
    void ResetDecoder() { ++resets; }
    void EnableWakeWordDetection(bool value) { wake = value; }
};
struct Application {
    Audio audio;
    DeviceState state = kDeviceStateIdle;
    int toggles = 0;
    std::vector<std::function<void()>> scheduled;
    static Application& GetInstance() {
        static Application app;
        return app;
    }
    Audio& GetAudioService() { return audio; }
    DeviceState GetDeviceState() { return state; }
    void SetDeviceState(DeviceState value) { state = value; }
    void ToggleChatState() { ++toggles; }
    void Schedule(std::function<void()> callback) { scheduled.push_back(callback); }
};
struct Font {
    void* font() { return nullptr; }
};
struct Theme {
    std::shared_ptr<Font> GetTextFont() { return std::make_shared<Font>(); }
};
struct View {
    bool shown = false, result = false, unavailable = false;
    bool Created() { return true; }
    void ShowPermission(void*) { shown = true; }
    void HidePermission() { shown = false; }
    void SetPermissionResult(bool value) {
        result = true;
        unavailable = value;
    }
};
struct Runtime {
    int ends = 0;
    void EndSession() { ++ends; }
};
struct Model {
    bool loading = false;
};
struct DisplayLockGuard {
    template <class T>
    explicit DisplayLockGuard(T*) {}
    explicit operator bool() const { return true; }
};
constexpr int kPreviewFramePeriodMs = 100;
struct RmaPhase0Display {
    std::unique_ptr<Runtime> runtime_ = std::make_unique<Runtime>();
    Model model_;
    View view_;
    Theme theme_;
    Theme* current_theme_ = &theme_;
    int first_starts = 0, second_starts = 0, homes = 0, standby = 0;
    bool first_audio_available = true, second_audio_available = true;
    // FIELDS
    bool StartPermissionFlow();
    void PermissionTick();
    void FinishPermissionFlow();
    void HandleVoiceState(DeviceState state);
    bool IsPermissionFlowActive() const { return permission_active_ || nameplate_audio_active_; }
    void CancelBusinessTimer() { business_deadline_us_ = 0; }
    void Home() {
        ++homes;
        manual_navigation_ = true;
    }
    void ShowStandby(bool) { ++standby; }
    void CameraUnavailable() { camera_unavailable_ = true; }
    static void PreviewTask(void*) {}
    bool StartPermissionAudio(bool result) {
        result ? ++second_starts : ++first_starts;
        if (!(result ? second_audio_available : first_audio_available))
            return false;
        audio_task_running_ = true;
        return true;
    }
};
// METHODS
void reset() {
    auto& app = Application::GetInstance();
    app.audio = {};
    app.state = kDeviceStateIdle;
    app.toggles = 0;
    app.scheduled.clear();
    now_us = 0;
}
void queued(RmaPhase0Display& d, bool result) {
    if (result)
        d.second_audio_queued_ = true;
    else
        d.first_audio_queued_ = true;
    d.audio_task_running_ = false;
}
int main() {
    auto& app = Application::GetInstance();
    {
        RmaPhase0Display d;
        d.nameplate_audio_active_ = true;
        d.voice_session_active_ = true;
        assert(!d.StartPermissionFlow());
        d.HandleVoiceState(kDeviceStateIdle);
        assert(d.voice_session_active_ && d.runtime_->ends == 0);
    }
    {
        Audio audio;
        assert(audio.IsPlaybackIdle());
        audio.audio_decode_queue_.push_back(1);
        assert(!audio.IsPlaybackIdle());
        audio.audio_decode_queue_.clear();
        audio.audio_playback_queue_.push_back(1);
        assert(!audio.IsPlaybackIdle());
        audio.audio_playback_queue_.clear();
        audio.decode_in_flight_ = true;
        assert(!audio.IsPlaybackIdle());
        audio.decode_in_flight_ = false;
        audio.output_in_flight_ = true;
        assert(!audio.IsPlaybackIdle());
        audio.output_in_flight_ = false;
        assert(audio.IsPlaybackIdle());
    }
    {
        reset();
        RmaPhase0Display d;
        d.permission_timer_ = &d;
        assert(d.StartPermissionFlow());
        now_us = 1000000;
        assert(d.StartPermissionFlow());
        assert(d.permission_started_us_ == 0 && d.permission_generation_ == 1);
        d.PermissionTick();
        assert(d.first_starts == 1 && d.second_starts == 0);
        queued(d, false);
        now_us = 6540000;
        app.audio.idle = false;
        d.PermissionTick();
        assert(!d.view_.result && d.second_starts == 0);
        app.audio.idle = true;
        d.PermissionTick();
        assert(d.view_.result && d.first_audio_done_ && d.second_starts == 1);
        assert(!d.preview_stop_);
        queued(d, true);
        now_us = 11100000;
        app.audio.idle = false;
        d.PermissionTick();
        assert(!d.preview_stop_ && d.permission_active_ && d.homes == 0);
        app.audio.idle = true;
        app.audio.output_in_flight_ = true;
        d.PermissionTick();
        assert(!d.preview_stop_ && app.audio.resets == 0);
        app.audio.output_in_flight_ = false;
        d.PermissionTick();
        assert(d.preview_stop_ && d.permission_active_ && d.homes == 0);
        d.preview_running_ = false;
        d.PermissionTick();
        assert(!d.permission_active_ && !d.view_.shown && d.homes == 1);
        assert(app.audio.resets == 0);
        assert(app.audio.wake && app.toggles == 1 && d.permission_home_pending_);
        d.HandleVoiceState(kDeviceStateIdle);
        assert(d.standby == 0);
        d.HandleVoiceState(kDeviceStateListening);
        assert(d.voice_session_active_ && !d.permission_home_pending_);
        assert(d.manual_navigation_ && d.standby == 0);
        d.PermissionTick();
        assert(d.homes == 1 && app.toggles == 1);
        // A scheduled tick from the preceding generation cannot start audio again.
        assert(d.StartPermissionFlow());
        app.scheduled.front()();
        assert(d.first_starts == 1);
    }
    {
        reset();
        RmaPhase0Display d;
        d.permission_timer_ = &d;
        d.StartPermissionFlow();
        d.PermissionTick();
        queued(d, false);
        d.camera_unavailable_ = true;
        now_us = 6540000;
        d.PermissionTick();
        assert(d.view_.unavailable && d.second_starts == 0);
        assert(d.preview_stop_);
        d.preview_running_ = false;
        d.PermissionTick();
        assert(d.homes == 1 && app.toggles == 1);
    }
    {
        reset();
        RmaPhase0Display d;
        d.permission_timer_ = &d;
        d.StartPermissionFlow();
        d.PermissionTick();
        now_us = 6540000;
        d.PermissionTick();
        assert(!d.view_.result && d.second_starts == 0);
        queued(d, false);
        app.audio.idle = false;
        now_us = 16000000;
        d.PermissionTick();
        assert(!d.preview_stop_ && d.second_starts == 0);
        app.audio.idle = true;
        d.PermissionTick();
        assert(d.second_starts == 1);  // Delayed playback still gets the complete second clip.
        queued(d, true);
        app.audio.idle = false;
        now_us += 4560000;
        d.PermissionTick();
        assert(!d.preview_stop_ && app.audio.resets == 0);
        app.audio.idle = true;
        d.preview_running_ = false;
        d.PermissionTick();
        assert(d.homes == 1 && app.audio.resets == 0);
    }
    for (bool fail_first : {false, true}) {
        reset();
        RmaPhase0Display d;
        d.permission_timer_ = &d;
        d.first_audio_available = !fail_first;
        d.second_audio_available = false;
        d.StartPermissionFlow();
        d.PermissionTick();
        if (!fail_first) {
            queued(d, false);
            now_us = 6540000;
            d.PermissionTick();
        }
        assert(d.preview_stop_);  // Task creation failure cannot strand the camera page.
        d.preview_running_ = false;
        d.PermissionTick();
        assert(d.homes == 1 && app.toggles == 1);
    }
    {
        reset();
        RmaPhase0Display d;
        assert(!d.StartPermissionFlow());  // Missing timer keeps normal voice available.
    }
}
