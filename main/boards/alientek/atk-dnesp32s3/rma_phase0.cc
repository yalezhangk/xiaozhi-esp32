#include "rma_phase0.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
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
constexpr int kPreviewFramePeriodMs = 100;
struct PermissionAudioContext {
    RmaPhase0Display* display;
    bool result;
    uint32_t generation;
};
}  // namespace

RmaPhase0Display::~RmaPhase0Display() {
    *permission_alive_ = false;
    permission_active_ = false;
    preview_stop_ = true;
    ++permission_generation_;
    if (state_listener_id_ >= 0)
        Application::GetInstance().RemoveDeviceStateListener(state_listener_id_);
    CancelBusinessTimer();
    if (business_timer_)
        esp_timer_delete(business_timer_);
    if (permission_timer_) {
        esp_timer_stop(permission_timer_);
        esp_timer_delete(permission_timer_);
    }
    // Board displays live for the firmware lifetime; synchronize teardown for owned tasks.
    if (audio_task_running_ || nameplate_audio_task_running_)
        Application::GetInstance().GetAudioService().ResetDecoder();
    while (preview_running_ || audio_task_running_ || nameplate_audio_task_running_)
        vTaskDelay(pdMS_TO_TICKS(10));
}

bool RmaPhase0Display::BusinessAllowed() const {
    auto state = Application::GetInstance().GetDeviceState();
    return state == kDeviceStateIdle || state == kDeviceStateListening ||
           state == kDeviceStateSpeaking || state == kDeviceStateConnecting ||
           state == kDeviceStateNotifying;
}

void RmaPhase0Display::SetupUI() {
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
    runtime_ = std::make_unique<rma_demo::Runtime>(
        [this](const std::string& result, const std::string& language, bool business_query) {
            Render(result, language, business_query);
        });
    runtime_->Start();
    esp_timer_create_args_t business_timer{};
    business_timer.callback = [](void* context) {
        auto display = static_cast<RmaPhase0Display*>(context);
        if (display->business_tick_pending_.exchange(true))
            return;
        const auto generation = display->business_timer_generation_.load();
        const auto deadline = display->business_deadline_us_.load();
        Application::GetInstance().Schedule(
            [display, generation, deadline, alive = display->permission_alive_]() {
                if (!*alive)
                    return;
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
    business_timer.name = "rma_business";
    if (esp_timer_create(&business_timer, &business_timer_) != ESP_OK)
        ESP_LOGE("RmaUI", "Business page timer unavailable");
    esp_timer_create_args_t permission_timer{};
    permission_timer.callback = [](void* context) {
        auto* display = static_cast<RmaPhase0Display*>(context);
        if (display->permission_tick_pending_.exchange(true))
            return;
        const auto generation = display->permission_generation_.load();
        Application::GetInstance().Schedule(
            [display, generation, alive = display->permission_alive_]() {
                if (!*alive)
                    return;
                display->permission_tick_pending_ = false;
                if (display->permission_active_ && generation == display->permission_generation_)
                    display->PermissionTick();
            });
    };
    permission_timer.arg = this;
    permission_timer.name = "rma_permission";
    if (esp_timer_create(&permission_timer, &permission_timer_) != ESP_OK)
        ESP_LOGE("RMA_PERMISSION", "Permission timer unavailable");
    state_listener_id_ = Application::GetInstance().AddDeviceStateListener(
        [this](DeviceState, DeviceState state) {
            if (state == kDeviceStateIdle || state == kDeviceStateListening)
                Application::GetInstance().Schedule([this, state, alive = permission_alive_]() {
                    if (*alive && !nameplate_audio_active_)
                        HandleVoiceState(state);
                });
        });
}

void RmaPhase0Display::HandleVoiceState(DeviceState state) {
    if (IsPermissionFlowActive())
        return;
    if (permission_home_pending_ && state == kDeviceStateIdle)
        return;
    if (state == kDeviceStateIdle && voice_session_active_) {
        ESP_LOGI("RmaUI", "Voice session ended");
        voice_session_active_ = false;
        manual_navigation_ = false;
        CancelBusinessTimer();
        if (runtime_)
            runtime_->EndSession();
        model_.loading = false;
        thinking_ = false;
        listening_hint_until_us_ = 0;
        ShowStandby(false);
    } else if (state == kDeviceStateListening && !voice_session_active_) {
        voice_session_active_ = true;
        if (!permission_home_pending_)
            manual_navigation_ = false;
        ESP_LOGI("RmaUI", "Voice session started");
        if (permission_home_pending_) {
            permission_home_pending_ = false;
            ESP_LOGI("RMA_PERMISSION", "Normal listening restored");
        } else {
            ShowStandby(true);
        }
    }
}

void RmaPhase0Display::SetStatus(const char* status) {
    if (IsPermissionFlowActive())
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

void RmaPhase0Display::ShowListeningReadyHint() {
    if (IsPermissionFlowActive())
        return;
    if (business_deadline_us_.load() != 0)
        RestartBusinessTimer();
    listening_hint_until_us_ = esp_timer_get_time() + 2000000;
    ESP_LOGI("RmaUI", "Listening ready after wake-word interrupt");
    UpdateStatusBar(true);
}

void RmaPhase0Display::ShowNotification(const char* notification, int duration_ms) {
    if (IsPermissionFlowActive())
        return;
    SpiLcdDisplay::ShowNotification(notification, duration_ms);
    notification_until_us_ = esp_timer_get_time() + static_cast<int64_t>(duration_ms) * 1000;
    DisplayLockGuard lock(this);
    if (lock && status_bar_) {
        lv_obj_remove_flag(status_bar_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(status_bar_);
    }
}

void RmaPhase0Display::UpdateStatusBar(bool update_all) {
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
    if (!permission_active_ && state == kDeviceStateIdle && !manual_navigation_ &&
        !model_.loading && business_deadline_us_.load() == 0)
        view_.ShowStandby(false, Application::GetInstance().IsVoiceServiceConnected(),
                          model_.language == "en",
                          current_theme_->GetTextFont()->font(),
                          static_cast<LvglTheme*>(current_theme_)->icon_font()->font());
    if (top_bar_)
        lv_obj_add_flag(top_bar_, LV_OBJ_FLAG_HIDDEN);
    if (status_bar_ && BusinessAllowed() && esp_timer_get_time() >= notification_until_us_)
        lv_obj_add_flag(status_bar_, LV_OBJ_FLAG_HIDDEN);
}

void RmaPhase0Display::SetTheme(Theme* theme) {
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

void RmaPhase0Display::SetChatMessage(const char* role, const char* content) {
    if (IsPermissionFlowActive())
        return;
    if (runtime_ && role && content) {
        if (std::strcmp(role, "user") == 0 && content[0])
            manual_navigation_ = false;
        if (std::strcmp(role, "user") == 0 && content[0]) {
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

void RmaPhase0Display::Draw() {
    if (permission_active_)
        return;
    CJsonUniquePtr result(cJSON_Parse(model_.Result().c_str()));
    DisplayLockGuard lock(this);
    if (!lock)
        return;
    view_.Show(model_, result.get(), current_theme_->GetTextFont()->font());
    view_.Hide(!BusinessAllowed() && model_.page != rma_demo::Page::Brand);
    if (voice_session_active_ || manual_navigation_ || business_deadline_us_.load() != 0)
        view_.HideStandby();
}

void RmaPhase0Display::Render(const std::string& result, const std::string& language,
                              bool business_query) {
    if (permission_active_)
        return;
    CJsonUniquePtr parsed(cJSON_Parse(result.c_str()));
    // Allow only the nameplate navigation result during the exclusive guide.
    const auto page = rma_demo::Text(parsed.get(), "ui_page");
    if (nameplate_audio_active_ && page != "passport" && page != "passport_fixed")
        return;
    const bool business_result = business_query && rma_demo::Text(parsed.get(), "status") == "ok" &&
                                 !rma_demo::Text(parsed.get(), "ui_page").empty();
    const auto previous_page = model_.page;
    const auto previous_language = model_.language;
    model_.Accept(result, language);
    const bool language_refresh = model_.page == previous_page &&
                                  model_.language != previous_language;
    // Startup/background queries update the model without opening business UI.
    if (manual_navigation_ || (voice_session_active_ && (business_result || language_refresh))) {
        if (business_result && !manual_navigation_)
            RestartBusinessTimer();
        Draw();
    } else if (!voice_session_active_) {
        ShowStandby(false);
    }
    ESP_LOGI("RmaUI", "page=%s language=%s loading=%d", rma_demo::PageName(model_.page),
             model_.language.c_str(), model_.loading);
}

void RmaPhase0Display::Open(rma_demo::Page page) {
    if (!runtime_ || IsPermissionFlowActive())
        return;
    CancelBusinessTimer();
    manual_navigation_ = true;
    model_.Select(page);
    model_.loading = true;
    Draw();
    runtime_->Navigate(model_.Query());
}

void RmaPhase0Display::Navigate(int direction) {
    if (BusinessAllowed() && !IsPermissionFlowActive())
        Open(model_.Step(direction));
}

void RmaPhase0Display::Home() { Open(rma_demo::Page::Overview); }

void RmaPhase0Display::ShowStandby(bool listening) {
    DisplayLockGuard lock(this);
    if (!lock || !view_.Created() || IsPermissionFlowActive() || permission_home_pending_)
        return;
    view_.ShowStandby(listening, Application::GetInstance().IsVoiceServiceConnected(),
                      model_.language == "en",
                      current_theme_->GetTextFont()->font(),
                      static_cast<LvglTheme*>(current_theme_)->icon_font()->font());
    ESP_LOGI("RmaUI", "Show standby page: %s", listening ? "listening" : "waiting");
}

void RmaPhase0Display::CancelBusinessTimer() {
    ++business_timer_generation_;
    business_deadline_us_ = 0;
    if (business_timer_ && esp_timer_is_active(business_timer_)) {
        esp_timer_stop(business_timer_);
        ESP_LOGI("RmaUI", "Business page timer cancelled");
    }
}

void RmaPhase0Display::RestartBusinessTimer() {
    if (!business_timer_)
        return;
    const bool active = esp_timer_is_active(business_timer_);
    CancelBusinessTimer();
    business_deadline_us_ = esp_timer_get_time() + 30000000;
    if (esp_timer_start_once(business_timer_, 30000000) == ESP_OK)
        ESP_LOGI("RmaUI", "Business page timer %s: 30000ms", active ? "restarted" : "started");
    else
        business_deadline_us_ = 0;
}

void RmaPhase0Display::BusinessTimerTick() {
    auto& app = Application::GetInstance();
    auto& audio = app.GetAudioService();
    const auto state = app.GetDeviceState();
    if (nameplate_audio_active_) {
        if (nameplate_audio_task_running_ || !audio.IsPlaybackIdle())
            return;
        nameplate_audio_active_ = false;
        CancelBusinessTimer();
        ESP_LOGI("RmaUI", "Nameplate local guide drained");
        if (state == kDeviceStateSpeaking && app.IsVoiceServiceConnected()) {
            if (app.SetDeviceState(kDeviceStateListening))
                return;
            ESP_LOGW("RmaUI", "Could not restore listening after local guide");
        }
        // Never reopen an ended/disconnected voice session.
        audio.EnableVoiceProcessing(false);
        if (app.GetDeviceState() != kDeviceStateIdle)
            app.SetDeviceState(kDeviceStateIdle);
        audio.EnableWakeWordDetection(true);
        HandleVoiceState(kDeviceStateIdle);
        return;
    }
    if (permission_active_ || !voice_session_active_ ||
        (state != kDeviceStateSpeaking && state != kDeviceStateListening)) {
        CancelBusinessTimer();
        return;
    }
    if (state == kDeviceStateSpeaking || !audio.IsPlaybackIdle() || app.IsVoiceDetected()) {
        // Poll only until activity drains; do not add another full 30 seconds.
        if (!esp_timer_is_active(business_timer_) &&
            esp_timer_start_periodic(business_timer_, 20000) != ESP_OK) {
            ESP_LOGE("RmaUI", "Business playback wait timer unavailable");
            CancelBusinessTimer();
        }
        return;
    }
    CancelBusinessTimer();
    if (model_.page == rma_demo::Page::Passport)
        return;
    ESP_LOGI("RmaUI", "Business page expired; open RMA nameplate");
    Open(rma_demo::Page::Passport);
    StartNameplateAudio();
}

void RmaPhase0Display::StartNameplateAudio() {
    if (!business_timer_ || IsPermissionFlowActive() || nameplate_audio_task_running_ ||
        esp_timer_start_periodic(business_timer_, 20000) != ESP_OK) {
        ESP_LOGE("RmaUI", "Nameplate guide unavailable; page remains visible");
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
    audio.EnableVoiceProcessing(false);
    audio.EnableWakeWordDetection(false);
    nameplate_audio_task_running_ = true;
    if (xTaskCreate(NameplateAudioTask, "RMA_NAMEPLATE_AUDIO", 6144, this, 4, nullptr) != pdPASS) {
        nameplate_audio_task_running_ = false;
        ESP_LOGE("RmaUI", "Nameplate audio task creation failed");
        BusinessTimerTick();
    }
}

void RmaPhase0Display::NameplateAudioTask(void* context) {
    auto* display = static_cast<RmaPhase0Display*>(context);
    Application::GetInstance().PlaySound(
        std::string_view(nameplate_auto_start, nameplate_auto_end - nameplate_auto_start));
    display->nameplate_audio_task_running_ = false;
    vTaskDelete(nullptr);
}

bool RmaPhase0Display::StartPermissionFlow() {
    if (nameplate_audio_active_)
        return false;
    if (permission_active_)
        return true;
    if (!permission_timer_ || !view_.Created())
        return false;

    CancelBusinessTimer();
    if (runtime_)
        runtime_->EndSession();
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
    ESP_LOGI("RMA_PERMISSION", "Permission page shown at %lld us, heap=%u, psram=%u, tasks=%u",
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
    if (xTaskCreate(PreviewTask, "RMA_CAM_PREVIEW", 6144, this, 4, nullptr) != pdPASS) {
        preview_running_ = false;
        CameraUnavailable();
        ESP_LOGE("RMA_CAMERA_PREVIEW", "Failed to create preview task");
    }
    Application::GetInstance().Schedule(
        [this, generation = permission_generation_.load(), alive = permission_alive_]() {
            if (*alive && permission_active_ && generation == permission_generation_)
                PermissionTick();
        });
    return true;
}

void RmaPhase0Display::SetPermissionFrame(std::unique_ptr<LvglImage> image) {
    if (!permission_active_ || preview_stop_ || !image)
        return;
    DisplayLockGuard lock(this);
    if (lock && permission_active_ && !preview_stop_)
        view_.SetPermissionFrame(std::move(image));
}

void RmaPhase0Display::CameraUnavailable() {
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

void RmaPhase0Display::PreviewTask(void* context) {
    auto* display = static_cast<RmaPhase0Display*>(context);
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
                ESP_LOGI("RMA_CAMERA_PREVIEW", "First real frame displayed");
            failures = 0;
        } else if (++failures >= 25) {
            ESP_LOGE("RMA_CAMERA_PREVIEW", "Camera preview unavailable after %d attempts",
                     failures);
            display->CameraUnavailable();
            break;
        }
        vTaskDelayUntil(&next_frame, pdMS_TO_TICKS(kPreviewFramePeriodMs));
    }
    const int64_t elapsed_us = esp_timer_get_time() - display->permission_started_us_;
    ESP_LOGI("RMA_CAMERA_PREVIEW", "Task exit: frames=%lu, fps=%.1f, elapsed=%lld ms, psram=%u",
             static_cast<unsigned long>(frames),
             elapsed_us > 0 ? frames * 1000000.0 / elapsed_us : 0.0,
             static_cast<long long>(elapsed_us / 1000),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    Application::GetInstance().Schedule([display, alive = display->permission_alive_,
                                         generation = display->permission_generation_.load()]() {
        if (*alive && generation == display->permission_generation_ &&
            display->permission_active_ && display->permission_exit_started_)
            display->FinishPermissionFlow();
    });
    display->preview_running_ = false;
    vTaskDelete(nullptr);
}

bool RmaPhase0Display::StartPermissionAudio(bool result) {
    auto* context =
        new (std::nothrow) PermissionAudioContext{this, result, permission_generation_.load()};
    if (!context) {
        ESP_LOGE("RMA_PERMISSION_AUDIO", "Audio task allocation failed");
        return false;
    }
    audio_task_running_ = true;
    if (xTaskCreate(PermissionAudioTask, "RMA_PERMISSION_AUDIO", 6144, context, 4, nullptr) !=
        pdPASS) {
        audio_task_running_ = false;
        delete context;
        ESP_LOGE("RMA_PERMISSION_AUDIO", "Audio task creation failed");
        return false;
    }
    return true;
}

void RmaPhase0Display::PermissionAudioTask(void* argument) {
    auto* context = static_cast<PermissionAudioContext*>(argument);
    auto* display = context->display;
    const bool result = context->result;
    const auto generation = context->generation;
    delete context;
    const char* start = result ? permission_unregistered_start : permission_checking_start;
    const char* end = result ? permission_unregistered_end : permission_checking_end;
    Application::GetInstance().PlaySound(std::string_view(start, end - start));
    if (result)
        display->second_audio_queued_ = true;
    else
        display->first_audio_queued_ = true;
    ESP_LOGI("RMA_PERMISSION_AUDIO", "%s local clip queued", result ? "Second" : "First");
    Application::GetInstance().Schedule(
        [display, generation, alive = display->permission_alive_]() {
            if (*alive && generation == display->permission_generation_ &&
                display->permission_active_ && display->permission_exit_started_)
                display->FinishPermissionFlow();
        });
    display->audio_task_running_ = false;
    vTaskDelete(nullptr);
}

void RmaPhase0Display::PermissionTick() {
    if (permission_exit_started_) {
        FinishPermissionFlow();
        return;
    }
    const int64_t elapsed = esp_timer_get_time() - permission_started_us_;
    auto& audio = Application::GetInstance().GetAudioService();
    if (!first_audio_started_) {
        first_audio_started_ = true;
        ESP_LOGI("RMA_PERMISSION_AUDIO", "First local clip start at %lld ms",
                 static_cast<long long>(elapsed / 1000));
        first_audio_done_ = !StartPermissionAudio(false);
    }
    if (first_audio_queued_ && !first_audio_done_ && !audio_task_running_ &&
        audio.IsPlaybackIdle()) {
        first_audio_done_ = true;
        ESP_LOGI("RMA_PERMISSION_AUDIO", "First local clip drained at %lld ms",
                 static_cast<long long>(elapsed / 1000));
    }
    if (!permission_result_shown_ && first_audio_done_) {
        permission_result_shown_ = true;
        {
            DisplayLockGuard lock(this);
            if (lock)
                view_.SetPermissionResult(camera_unavailable_);
        }
        ESP_LOGI("RMA_PERMISSION", "Result stage at %lld ms, camera_unavailable=%d",
                 static_cast<long long>(elapsed / 1000), camera_unavailable_.load());
    }
    if (permission_result_shown_ && !second_audio_started_ && !camera_unavailable_ &&
        !audio_task_running_ && audio.IsPlaybackIdle()) {
        second_audio_started_ = true;
        ESP_LOGI("RMA_PERMISSION_AUDIO", "Second local clip start at %lld ms",
                 static_cast<long long>(elapsed / 1000));
        second_audio_done_ = !StartPermissionAudio(true);
    }
    if (second_audio_queued_ && !second_audio_done_ && !audio_task_running_ &&
        audio.IsPlaybackIdle()) {
        second_audio_done_ = true;
        ESP_LOGI("RMA_PERMISSION_AUDIO", "Second local clip drained at %lld ms",
                 static_cast<long long>(elapsed / 1000));
    }
    if (first_audio_done_ && (second_audio_done_ || camera_unavailable_) && !audio_task_running_ &&
        audio.IsPlaybackIdle()) {
        permission_exit_started_ = true;
        preview_stop_ = true;
        ESP_LOGI("RMA_PERMISSION", "Local audio flow ended at %lld ms",
                 static_cast<long long>(elapsed / 1000));
        if (!preview_running_ && !audio_task_running_)
            FinishPermissionFlow();
    }
}

void RmaPhase0Display::FinishPermissionFlow() {
    if (!permission_active_ || !permission_exit_started_ || preview_running_ || audio_task_running_)
        return;
    auto& audio = Application::GetInstance().GetAudioService();
    if (!audio.IsPlaybackIdle()) {
        audio.ResetDecoder();
        return;
    }
    esp_timer_stop(permission_timer_);
    {
        DisplayLockGuard lock(this);
        if (lock)
            view_.HidePermission();
    }
    ESP_LOGI("RMA_CAMERA_PREVIEW", "Frame buffer released, heap=%u, psram=%u, tasks=%u",
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
             static_cast<unsigned>(uxTaskGetNumberOfTasks()));
    permission_active_ = false;
    permission_home_pending_ = true;
    Home();
    ESP_LOGI("RMA_PERMISSION", "RMA home shown, restoring voice session");
    const auto state = Application::GetInstance().GetDeviceState();
    if (state == kDeviceStateConnecting || state == kDeviceStateListening ||
        state == kDeviceStateSpeaking)
        Application::GetInstance().SetDeviceState(kDeviceStateIdle);
    audio.EnableWakeWordDetection(true);
    Application::GetInstance().ToggleChatState();
}
