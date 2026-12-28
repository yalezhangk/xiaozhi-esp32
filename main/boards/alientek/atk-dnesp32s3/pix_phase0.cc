#include "pix_phase0.h"

#include <esp_log.h>
#include <esp_heap_caps.h>
#include <cstring>
#include <new>
#include <string_view>
#include "application.h"
#include "board.h"
#include "esp_video.h"
#include "lvgl_font.h"
#include "lvgl_theme.h"

extern const char permission_checking_start[] asm("_binary_permission_checking_ogg_start");
extern const char permission_checking_end[] asm("_binary_permission_checking_ogg_end");
extern const char permission_unregistered_start[] asm("_binary_permission_unregistered_ogg_start");
extern const char permission_unregistered_end[] asm("_binary_permission_unregistered_ogg_end");
extern const char nameplate_auto_start[] asm("_binary_nameplate_auto_ogg_start");
extern const char nameplate_auto_end[] asm("_binary_nameplate_auto_ogg_end");

namespace {
// Normal transitions follow playback completion; only stalled flows use this timeout.
constexpr int64_t kPermissionTimeoutUs = 15000000;
constexpr int kPreviewFramePeriodMs = 100;
struct PermissionAudioContext {
    PixPhase0Display* display;
    bool result;
};
}

PixPhase0Display::~PixPhase0Display() {
    if (state_listener_id_ >= 0)
        Application::GetInstance().RemoveDeviceStateListener(state_listener_id_);
    CancelBusinessTimer();
    if (business_timer_)
        esp_timer_delete(business_timer_);
    if (permission_timer_) {
        esp_timer_stop(permission_timer_);
        esp_timer_delete(permission_timer_);
    }
}

bool PixPhase0Display::BusinessAllowed() const {
    auto state = Application::GetInstance().GetDeviceState();
    return state == kDeviceStateIdle || state == kDeviceStateListening ||
           state == kDeviceStateSpeaking || state == kDeviceStateConnecting ||
           state == kDeviceStateNotifying;
}

void PixPhase0Display::SetupUI() {
    if (IsSetupUICalled())
        return;
    SpiLcdDisplay::SetupUI();
    {
        DisplayLockGuard lock(this);
        if (lock) {
            if (top_bar_) {
                lv_obj_set_height(top_bar_, 24);
                lv_obj_set_style_pad_top(top_bar_, 0, 0);
                lv_obj_set_style_pad_bottom(top_bar_, 0, 0);
            }
            if (status_bar_) {
                lv_obj_set_height(status_bar_, 24);
                lv_obj_set_style_pad_top(status_bar_, 0, 0);
                lv_obj_set_style_pad_bottom(status_bar_, 0, 0);
            }
            view_.Create(lv_screen_active());
            view_.Show(model_, nullptr, current_theme_->GetTextFont()->font());
            view_.ShowStandby(false, Application::GetInstance().IsVoiceServiceConnected(),
                              model_.language == "en",
                              current_theme_->GetTextFont()->font(),
                              static_cast<LvglTheme*>(current_theme_)->icon_font()->font());
            if (top_bar_)
                lv_obj_add_flag(top_bar_, LV_OBJ_FLAG_HIDDEN);
            if (status_bar_)
                lv_obj_add_flag(status_bar_, LV_OBJ_FLAG_HIDDEN);
            if (content_)
                lv_obj_add_flag(content_, LV_OBJ_FLAG_HIDDEN);
            if (emoji_label_)
                lv_obj_add_flag(emoji_label_, LV_OBJ_FLAG_HIDDEN);
            if (emoji_image_)
                lv_obj_add_flag(emoji_image_, LV_OBJ_FLAG_HIDDEN);
            view_.UpdateHeader(Application::GetInstance().GetDeviceState(), false,
                               Board::GetInstance().GetNetworkStateIcon(),
                               static_cast<LvglTheme*>(current_theme_)->icon_font()->font(),
                               current_theme_->GetTextFont()->font());
        }
    }
    SetHideSubtitle(true);
    runtime_ = std::make_unique<pix_demo::Runtime>(
        [this](const std::string& result, const std::string& language, bool business_query) {
            Render(result, language, business_query);
        });
    runtime_->Start();
    esp_timer_create_args_t business_timer{};
    business_timer.callback = [](void* context) {
        auto display = static_cast<PixPhase0Display*>(context);
        if (display->business_tick_pending_.exchange(true))
            return;
        const auto generation = display->business_timer_generation_.load();
        const auto deadline = display->business_deadline_us_.load();
        Application::GetInstance().Schedule([display, generation, deadline]() {
            display->business_tick_pending_ = false;
            if (generation != display->business_timer_generation_.load() ||
                deadline != display->business_deadline_us_.load() ||
                (!display->nameplate_audio_active_ &&
                 (deadline == 0 || esp_timer_get_time() < deadline)))
                return;
            display->BusinessTimerTick();
        });
    };
    business_timer.arg = this;
    business_timer.name = "pix_business";
    if (esp_timer_create(&business_timer, &business_timer_) != ESP_OK)
        ESP_LOGE("PixUI", "Business page timer unavailable");
    esp_timer_create_args_t permission_timer{};
    permission_timer.callback = [](void* context) {
        auto* display = static_cast<PixPhase0Display*>(context);
        if (display->permission_tick_pending_.exchange(true))
            return;
        const auto generation = display->permission_generation_.load();
        Application::GetInstance().Schedule([display, generation]() {
            display->permission_tick_pending_ = false;
            if (display->permission_active_ && generation == display->permission_generation_)
                display->PermissionTick();
        });
    };
    permission_timer.arg = this;
    permission_timer.name = "pix_permission";
    if (esp_timer_create(&permission_timer, &permission_timer_) != ESP_OK)
        ESP_LOGE("PIX_PERMISSION", "Permission timer unavailable");
    state_listener_id_ = Application::GetInstance().AddDeviceStateListener(
        [this](DeviceState, DeviceState state) {
            if (state == kDeviceStateIdle || state == kDeviceStateListening)
                Application::GetInstance().Schedule(
                    [this, state]() {
                        if (!nameplate_audio_active_)
                            HandleVoiceState(state);
                    });
        });
}

void PixPhase0Display::HandleVoiceState(DeviceState state) {
    if (permission_active_)
        return;
    if (state == kDeviceStateIdle && voice_session_active_) {
        ESP_LOGI("PixUI", "Voice session ended");
        voice_session_active_ = false;
        manual_navigation_ = false;
        CancelBusinessTimer();
        // Session exit takes priority over page retention and unfinished queries.
        if (runtime_)
            runtime_->EndSession();
        model_.loading = false;
        ShowStandby(false);
    } else if (state == kDeviceStateListening && !voice_session_active_) {
        voice_session_active_ = true;
        if (!permission_home_pending_)
            manual_navigation_ = false;
        ESP_LOGI("PixUI", "Voice session started");
        if (permission_home_pending_) {
            permission_home_pending_ = false;
            ESP_LOGI("PIX_PERMISSION", "Normal listening restored");
        } else {
            ShowStandby(true);
        }
    }
}

void PixPhase0Display::SetStatus(const char* status) {
    if (permission_active_)
        return;
    const auto state = Application::GetInstance().GetDeviceState();
    if (!BusinessAllowed())
        SpiLcdDisplay::SetStatus(status);
    DisplayLockGuard lock(this);
    if (lock) {
        const bool allowed = BusinessAllowed();
        view_.Hide(!allowed);
        if (!allowed)
            view_.HideStandby();
        else if (state == kDeviceStateIdle && !manual_navigation_ && !model_.loading &&
                 business_deadline_us_.load() == 0)
            view_.ShowStandby(false, Application::GetInstance().IsVoiceServiceConnected(),
                              model_.language == "en",
                              current_theme_->GetTextFont()->font(),
                              static_cast<LvglTheme*>(current_theme_)->icon_font()->font());
        if (view_.Created())
            view_.UpdateHeader(Application::GetInstance().GetDeviceState(), thinking_,
                               Board::GetInstance().GetNetworkStateIcon(),
                               static_cast<LvglTheme*>(current_theme_)->icon_font()->font(),
                               current_theme_->GetTextFont()->font(),
                               state == kDeviceStateListening &&
                                   esp_timer_get_time() < listening_hint_until_us_);
        if (top_bar_)
            lv_obj_add_flag(top_bar_, LV_OBJ_FLAG_HIDDEN);
        if (status_bar_) {
            if (allowed && esp_timer_get_time() >= notification_until_us_)
                lv_obj_add_flag(status_bar_, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(status_bar_, LV_OBJ_FLAG_HIDDEN);
        }
        if (content_) {
            if (allowed) lv_obj_add_flag(content_, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(content_, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void PixPhase0Display::ShowListeningReadyHint() {
    if (business_deadline_us_.load() != 0)
        RestartBusinessTimer();
    listening_hint_until_us_ = esp_timer_get_time() + 2000000;
    ESP_LOGI("PixUI", "Listening ready after wake-word interrupt");
    UpdateStatusBar(true);
}

void PixPhase0Display::ShowNotification(const char* notification, int duration_ms) {
    if (permission_active_)
        return;
    SpiLcdDisplay::ShowNotification(notification, duration_ms);
    notification_until_us_ = esp_timer_get_time() + static_cast<int64_t>(duration_ms) * 1000;
    DisplayLockGuard lock(this);
    if (lock && status_bar_) {
        lv_obj_remove_flag(status_bar_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(status_bar_);
    }
}

void PixPhase0Display::UpdateStatusBar(bool update_all) {
    SpiLcdDisplay::UpdateStatusBar(update_all);
    DisplayLockGuard lock(this);
    if (!lock || !view_.Created())
        return;
    const auto state = Application::GetInstance().GetDeviceState();
    if (state != kDeviceStateListening)
        thinking_ = false;
    view_.UpdateHeader(state, thinking_, Board::GetInstance().GetNetworkStateIcon(),
                       static_cast<LvglTheme*>(current_theme_)->icon_font()->font(),
                       current_theme_->GetTextFont()->font(),
                       state == kDeviceStateListening &&
                           esp_timer_get_time() < listening_hint_until_us_);
    if (!permission_active_ && state == kDeviceStateIdle && !manual_navigation_ && !model_.loading &&
        business_deadline_us_.load() == 0)
        view_.ShowStandby(false, Application::GetInstance().IsVoiceServiceConnected(),
                          model_.language == "en",
                          current_theme_->GetTextFont()->font(),
                          static_cast<LvglTheme*>(current_theme_)->icon_font()->font());
    if (top_bar_)
        lv_obj_add_flag(top_bar_, LV_OBJ_FLAG_HIDDEN);
    if (status_bar_ && BusinessAllowed() && esp_timer_get_time() >= notification_until_us_)
        lv_obj_add_flag(status_bar_, LV_OBJ_FLAG_HIDDEN);
}

void PixPhase0Display::SetTheme(Theme* theme) {
    SpiLcdDisplay::SetTheme(theme);
    // SetTextFont retains the previous font owners only until this virtual call returns.
    // Rebind every business label before those owners (and their lv_font_t) are released.
    if (view_.Created())
        Draw();
    {
        DisplayLockGuard lock(this);
        if (lock)
            view_.UpdateStandbyFonts(current_theme_->GetTextFont()->font(),
                                     static_cast<LvglTheme*>(current_theme_)->icon_font()->font());
        if (lock && permission_active_) {
            view_.ShowPermission(current_theme_->GetTextFont()->font());
            if (permission_result_shown_)
                view_.SetPermissionResult(camera_unavailable_);
            else if (camera_unavailable_)
                view_.SetPermissionCameraUnavailable();
        }
    }
    UpdateStatusBar(true);
}

void PixPhase0Display::SetChatMessage(const char* role, const char* content) {
    if (IsPermissionFlowActive())
        return;
    if (runtime_ && role && content) {
        if (std::strcmp(role, "user") == 0 && content[0])
            manual_navigation_ = false;
        if (std::strcmp(role, "user") == 0 && content[0]) {
            // Follow-up replies may reuse the current page without another business result.
            if (business_deadline_us_.load() != 0)
                RestartBusinessTimer();
            listening_hint_until_us_ = 0;
            runtime_->BeginTurn();
            runtime_->ObserveUserSpeech(content);
        }
        if (std::strcmp(role, "assistant") == 0)
            runtime_->ObserveReply(content);
    }
    const bool system = role && std::strcmp(role, "system") == 0 && content && content[0];
    const bool caption = role && content && content[0] &&
                         (std::strcmp(role, "user") == 0 || std::strcmp(role, "assistant") == 0);
    if (system || !BusinessAllowed())
        SpiLcdDisplay::SetChatMessage(role, content);
    if (caption && role && std::strcmp(role, "user") == 0)
        thinking_ = true;
    if (role && std::strcmp(role, "assistant") == 0)
        thinking_ = false;
    if (caption)
        UpdateStatusBar(true);
    if (system || (role && std::strcmp(role, "assistant") == 0 && !caption)) {
        DisplayLockGuard lock(this);
        if (lock) {
            if (system && !BusinessAllowed())
                view_.Hide(true);
        }
    }
}

void PixPhase0Display::Draw() {
    if (permission_active_)
        return;
    CJsonUniquePtr result(cJSON_Parse(model_.Result().c_str()));
    DisplayLockGuard lock(this);
    if (!lock)
        return;
    view_.Show(model_, result.get(), current_theme_->GetTextFont()->font());
    view_.Hide(!BusinessAllowed() && model_.page != pix_demo::Page::Brand);
    if (voice_session_active_ || manual_navigation_ || business_deadline_us_.load() != 0)
        view_.HideStandby();
}

void PixPhase0Display::Render(const std::string& result, const std::string& language,
                              bool business_query) {
    if (permission_active_)
        return;
    CJsonUniquePtr parsed(cJSON_Parse(result.c_str()));
    const bool business_result = business_query && pix_demo::Text(parsed.get(), "status") == "ok" &&
                                 !pix_demo::Text(parsed.get(), "ui_page").empty();
    const auto previous_page = model_.page;
    const auto previous_language = model_.language;
    model_.Accept(result, language);
    const bool language_refresh =
        model_.page == previous_page && model_.language != previous_language;
    // Background startup queries must not open a business page or start its timer.
    if (manual_navigation_ || (voice_session_active_ && (business_result || language_refresh))) {
        if (business_result && !manual_navigation_)
            RestartBusinessTimer();
        Draw();
    } else if (!voice_session_active_) {
        ShowStandby(false);
    }
    ESP_LOGI("PixUI", "page=%s language=%s loading=%d", pix_demo::PageName(model_.page),
             model_.language.c_str(), model_.loading);
}

void PixPhase0Display::Open(pix_demo::Page page) {
    if (!runtime_ || IsPermissionFlowActive())
        return;
    CancelBusinessTimer();
    manual_navigation_ = true;
    model_.Select(page);
    model_.loading = true;
    Draw();
    runtime_->Navigate(model_.Query());
}

void PixPhase0Display::Navigate(int direction) {
    if (BusinessAllowed())
        Open(model_.Step(direction));
}

void PixPhase0Display::Home() { Open(pix_demo::Page::Overview); }

void PixPhase0Display::ShowStandby(bool listening) {
    DisplayLockGuard lock(this);
    if (!lock || !view_.Created())
        return;
    view_.ShowStandby(listening, Application::GetInstance().IsVoiceServiceConnected(),
                      model_.language == "en",
                      current_theme_->GetTextFont()->font(),
                      static_cast<LvglTheme*>(current_theme_)->icon_font()->font());
    ESP_LOGI("PixUI", "Show standby page: %s", listening ? "listening" : "waiting");
}

void PixPhase0Display::CancelBusinessTimer() {
    ++business_timer_generation_;
    business_deadline_us_ = 0;
    if (business_timer_ && esp_timer_is_active(business_timer_)) {
        esp_timer_stop(business_timer_);
        ESP_LOGI("PixUI", "Business page timer cancelled");
    }
}

void PixPhase0Display::RestartBusinessTimer() {
    if (!business_timer_)
        return;
    const bool active = esp_timer_is_active(business_timer_);
    CancelBusinessTimer();
    business_deadline_us_ = esp_timer_get_time() + 30000000;
    if (esp_timer_start_once(business_timer_, 30000000) == ESP_OK)
        ESP_LOGI("PixUI", "Business page timer %s: 30000ms", active ? "restarted" : "started");
    else
        business_deadline_us_ = 0;
}

void PixPhase0Display::BusinessTimerTick() {
    auto& app = Application::GetInstance();
    auto& audio = app.GetAudioService();
    const auto state = app.GetDeviceState();
    if (nameplate_audio_active_) {
        if (nameplate_audio_task_running_ || !audio.IsPlaybackIdle())
            return;
        nameplate_audio_active_ = false;
        CancelBusinessTimer();
        ESP_LOGI("PixUI", "Nameplate local guide drained");
        if (state == kDeviceStateSpeaking) {
            app.SetDeviceState(kDeviceStateListening);
        } else if (state == kDeviceStateIdle) {
            // A disconnected session stays idle after the complete local clip.
            audio.EnableWakeWordDetection(true);
            HandleVoiceState(state);
        }
        return;
    }
    if (permission_active_ || !voice_session_active_ ||
        (state != kDeviceStateSpeaking && state != kDeviceStateListening)) {
        CancelBusinessTimer();
        return;
    }
    if (state == kDeviceStateSpeaking || !audio.IsPlaybackIdle() || app.IsVoiceDetected()) {
        // VAD can briefly remain set as playback ends. Wait without adding another 30 seconds;
        // recognized user speech and successful business results rearm the timer separately.
        if (!esp_timer_is_active(business_timer_) &&
            esp_timer_start_periodic(business_timer_, 20000) != ESP_OK) {
            ESP_LOGE("PixUI", "Business playback wait timer unavailable");
            CancelBusinessTimer();
        }
        return;
    }
    CancelBusinessTimer();
    manual_navigation_ = true;
    if (model_.page == pix_demo::Page::Passport)
        return;
    ESP_LOGI("PixUI", "Business page expired and playback drained; return to passport");
    Open(pix_demo::Page::Passport);
    StartNameplateAudio();
}

void PixPhase0Display::StartNameplateAudio() {
    if (nameplate_audio_task_running_ ||
        esp_timer_start_periodic(business_timer_, 20000) != ESP_OK) {
        ESP_LOGE("PixUI", "Nameplate local guide unavailable; passport remains visible");
        return;
    }
    auto& app = Application::GetInstance();
    auto& audio = app.GetAudioService();
    nameplate_audio_active_ = true;
    if (!app.SetDeviceState(kDeviceStateSpeaking)) {
        nameplate_audio_active_ = false;
        CancelBusinessTimer();
        return;
    }
    // Like permission audio, the complete local clip owns playback until it drains.
    audio.EnableVoiceProcessing(false);
    audio.EnableWakeWordDetection(false);
    nameplate_audio_task_running_ = true;
    if (xTaskCreate(NameplateAudioTask, "PIX_NAMEPLATE_AUDIO", 6144, this, 4, nullptr) != pdPASS) {
        nameplate_audio_task_running_ = false;
        ESP_LOGE("PixUI", "Nameplate local audio task creation failed");
    }
}

void PixPhase0Display::NameplateAudioTask(void* context) {
    auto* display = static_cast<PixPhase0Display*>(context);
    Application::GetInstance().PlaySound(
        std::string_view(nameplate_auto_start, nameplate_auto_end - nameplate_auto_start));
    display->nameplate_audio_task_running_ = false;
    vTaskDelete(nullptr);
}

bool PixPhase0Display::StartPermissionFlow() {
    if (nameplate_audio_active_)
        return false;
    if (permission_active_)
        return true;
    if (!permission_timer_ || !view_.Created())
        return false;

    CancelBusinessTimer();
    permission_generation_++;
    permission_active_ = true;
    permission_home_pending_ = false;
    permission_result_shown_ = false;
    permission_exit_started_ = false;
    first_audio_started_ = false;
    first_audio_queued_ = false;
    second_audio_queued_ = false;
    first_audio_done_ = false;
    second_audio_done_ = false;
    second_audio_started_ = false;
    camera_unavailable_ = false;
    preview_stop_ = false;
    permission_started_us_ = esp_timer_get_time();
    {
        DisplayLockGuard lock(this);
        if (lock)
            view_.ShowPermission(current_theme_->GetTextFont()->font());
    }
    ESP_LOGI("PIX_PERMISSION", "Permission page shown at %lld us, heap=%u, psram=%u, tasks=%u",
             static_cast<long long>(permission_started_us_),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
             static_cast<unsigned>(uxTaskGetNumberOfTasks()));
    if (esp_timer_start_periodic(permission_timer_, kPreviewFramePeriodMs * 1000) != ESP_OK) {
        permission_active_ = false;
        DisplayLockGuard lock(this);
        if (lock)
            view_.HidePermission();
        return false;
    }

    preview_running_ = true;
    if (xTaskCreate(PreviewTask, "PIX_CAM_PREVIEW", 6144, this, 4, nullptr) != pdPASS) {
        preview_running_ = false;
        CameraUnavailable();
        ESP_LOGE("PIX_CAMERA_PREVIEW", "Failed to create preview task");
    }
    Application::GetInstance().Schedule([this, generation = permission_generation_.load()]() {
        if (permission_active_ && generation == permission_generation_)
            PermissionTick();
    });
    return true;
}

void PixPhase0Display::SetPermissionFrame(std::unique_ptr<LvglImage> image) {
    if (!permission_active_ || preview_stop_ || !image)
        return;
    DisplayLockGuard lock(this);
    if (lock && permission_active_ && !preview_stop_)
        view_.SetPermissionFrame(std::move(image));
}

void PixPhase0Display::CameraUnavailable() {
    camera_unavailable_ = true;
    if (!permission_active_)
        return;
    DisplayLockGuard lock(this);
    if (lock) {
        if (permission_result_shown_)
            view_.SetPermissionResult(true);
        else
            view_.SetPermissionCameraUnavailable();
    }
}

void PixPhase0Display::PreviewTask(void* context) {
    auto* display = static_cast<PixPhase0Display*>(context);
    auto* camera = static_cast<EspVideo*>(Board::GetInstance().GetCamera());
    uint32_t frames = 0;
    int failures = 0;
    TickType_t next_frame = xTaskGetTickCount();
    if (!camera)
        display->CameraUnavailable();
    while (camera && !display->preview_stop_) {
        auto image = camera->CapturePreviewFrame();
        if (image) {
            display->SetPermissionFrame(std::move(image));
            if (frames++ == 0)
                ESP_LOGI("PIX_CAMERA_PREVIEW", "First real frame displayed");
            failures = 0;
        } else if (++failures >= 25) {
            ESP_LOGE("PIX_CAMERA_PREVIEW", "Camera preview unavailable after %d attempts", failures);
            display->CameraUnavailable();
            break;
        }
        vTaskDelayUntil(&next_frame, pdMS_TO_TICKS(kPreviewFramePeriodMs));
    }
    const int64_t elapsed_us = esp_timer_get_time() - display->permission_started_us_;
    ESP_LOGI("PIX_CAMERA_PREVIEW", "Task exit: frames=%lu, fps=%.1f, elapsed=%lld ms, psram=%u",
             static_cast<unsigned long>(frames),
             elapsed_us > 0 ? frames * 1000000.0 / elapsed_us : 0.0,
             static_cast<long long>(elapsed_us / 1000),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    display->preview_running_ = false;
    Application::GetInstance().Schedule([display]() {
        if (display->permission_active_ && display->permission_exit_started_)
            display->FinishPermissionFlow();
    });
    vTaskDelete(nullptr);
}

void PixPhase0Display::StartPermissionAudio(bool result) {
    auto* context = new (std::nothrow) PermissionAudioContext{this, result};
    if (!context) {
        ESP_LOGE("PIX_PERMISSION_AUDIO", "Audio task allocation failed");
        return;
    }
    audio_task_running_ = true;
    if (xTaskCreate(PermissionAudioTask, "PIX_PERMISSION_AUDIO", 6144, context, 4,
                    nullptr) != pdPASS) {
        audio_task_running_ = false;
        delete context;
        ESP_LOGE("PIX_PERMISSION_AUDIO", "Audio task creation failed");
    }
}

void PixPhase0Display::PermissionAudioTask(void* argument) {
    auto* context = static_cast<PermissionAudioContext*>(argument);
    auto* display = context->display;
    const bool result = context->result;
    delete context;
    const char* start = result ? permission_unregistered_start : permission_checking_start;
    const char* end = result ? permission_unregistered_end : permission_checking_end;
    Application::GetInstance().PlaySound(std::string_view(start, end - start));
    if (result)
        display->second_audio_queued_ = true;
    else
        display->first_audio_queued_ = true;
    ESP_LOGI("PIX_PERMISSION_AUDIO", "%s local clip queued",
             result ? "Second" : "First");
    display->audio_task_running_ = false;
    Application::GetInstance().Schedule([display]() {
        if (display->permission_active_ && display->permission_exit_started_)
            display->FinishPermissionFlow();
    });
    vTaskDelete(nullptr);
}

void PixPhase0Display::PermissionTick() {
    const int64_t elapsed = esp_timer_get_time() - permission_started_us_;
    auto& audio = Application::GetInstance().GetAudioService();
    if (!first_audio_started_) {
        first_audio_started_ = true;
        ESP_LOGI("PIX_PERMISSION_AUDIO", "First local clip start at %lld ms",
                 static_cast<long long>(elapsed / 1000));
        StartPermissionAudio(false);
    }
    if (first_audio_queued_ && !first_audio_done_ && audio.IsPlaybackIdle()) {
        first_audio_done_ = true;
        ESP_LOGI("PIX_PERMISSION_AUDIO", "First local clip drained at %lld ms",
                 static_cast<long long>(elapsed / 1000));
    }
    if (!permission_result_shown_ && first_audio_done_) {
        permission_result_shown_ = true;
        {
            DisplayLockGuard lock(this);
            if (lock)
                view_.SetPermissionResult(camera_unavailable_);
        }
        ESP_LOGI("PIX_PERMISSION", "Result stage at %lld ms, camera_unavailable=%d",
                 static_cast<long long>(elapsed / 1000), camera_unavailable_.load());
    }
    if (permission_result_shown_ && !second_audio_started_ && !camera_unavailable_ &&
        !audio_task_running_ && audio.IsPlaybackIdle() && elapsed < kPermissionTimeoutUs) {
        second_audio_started_ = true;
        ESP_LOGI("PIX_PERMISSION_AUDIO", "Second local clip start at %lld ms",
                 static_cast<long long>(elapsed / 1000));
        StartPermissionAudio(true);
    }
    if (second_audio_queued_ && !second_audio_done_ && audio.IsPlaybackIdle()) {
        second_audio_done_ = true;
        ESP_LOGI("PIX_PERMISSION_AUDIO", "Second local clip drained at %lld ms",
                 static_cast<long long>(elapsed / 1000));
    }
    const bool playback_finished =
        second_audio_done_ || (camera_unavailable_ && first_audio_done_ && !second_audio_started_);
    if (!permission_exit_started_ && (playback_finished || elapsed >= kPermissionTimeoutUs)) {
        if (!camera_unavailable_ && !second_audio_started_)
            ESP_LOGW("PIX_PERMISSION_AUDIO",
                     "Second clip skipped: first clip did not drain in time");
        permission_exit_started_ = true;
        preview_stop_ = true;
        esp_timer_stop(permission_timer_);
        if (!audio.IsPlaybackIdle())
            audio.ResetDecoder();
        ESP_LOGI("PIX_PERMISSION", "Permission flow ended at %lld ms",
                 static_cast<long long>(elapsed / 1000));
        if (!preview_running_ && !audio_task_running_)
            FinishPermissionFlow();
    }
}

void PixPhase0Display::FinishPermissionFlow() {
    if (!permission_active_ || !permission_exit_started_ || preview_running_ ||
        audio_task_running_)
        return;
    auto& audio = Application::GetInstance().GetAudioService();
    if (!audio.IsPlaybackIdle())
        audio.ResetDecoder();
    {
        DisplayLockGuard lock(this);
        if (lock)
            view_.HidePermission();
    }
    ESP_LOGI("PIX_CAMERA_PREVIEW", "Frame buffer released, heap=%u, psram=%u, tasks=%u",
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
             static_cast<unsigned>(uxTaskGetNumberOfTasks()));
    permission_active_ = false;
    permission_home_pending_ = true;
    Home();
    ESP_LOGI("PIX_PERMISSION", "PIX home shown, restoring voice session");
    const auto state = Application::GetInstance().GetDeviceState();
    if (state == kDeviceStateConnecting || state == kDeviceStateListening ||
        state == kDeviceStateSpeaking)
        Application::GetInstance().SetDeviceState(kDeviceStateIdle);
    audio.EnableWakeWordDetection(true);
    Application::GetInstance().ToggleChatState();
}
