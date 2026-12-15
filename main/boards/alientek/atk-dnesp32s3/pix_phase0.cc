#include "pix_phase0.h"

#include <esp_log.h>
#include <cstring>
#include "application.h"
#include "board.h"
#include "lvgl_font.h"
#include "lvgl_theme.h"

PixPhase0Display::~PixPhase0Display() {
    if (state_listener_id_ >= 0)
        Application::GetInstance().RemoveDeviceStateListener(state_listener_id_);
    CancelBusinessTimer();
    if (business_timer_)
        esp_timer_delete(business_timer_);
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
        const auto generation = display->business_timer_generation_.load();
        const auto deadline = display->business_deadline_us_.load();
        Application::GetInstance().Schedule([display, generation, deadline]() {
            if (generation != display->business_timer_generation_.load() || deadline == 0 ||
                deadline != display->business_deadline_us_.load() ||
                esp_timer_get_time() < deadline)
                return;
            if (Application::GetInstance().GetDeviceState() == kDeviceStateSpeaking) {
                display->RestartBusinessTimer();
                return;
            }
            ESP_LOGI("PixUI", "Business page timer expired");
            display->business_timer_generation_++;
            display->business_deadline_us_ = 0;
            if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle &&
                display->voice_session_active_) {
                ESP_LOGI("PixUI", "Return to home page");
                display->Home();
            } else {
                display->ShowStandby(false);
            }
        });
    };
    business_timer.arg = this;
    business_timer.name = "pix_business";
    if (esp_timer_create(&business_timer, &business_timer_) != ESP_OK)
        ESP_LOGE("PixUI", "Business page timer unavailable");
    state_listener_id_ = Application::GetInstance().AddDeviceStateListener(
        [this](DeviceState, DeviceState state) {
            if (state == kDeviceStateIdle || state == kDeviceStateListening)
                Application::GetInstance().Schedule(
                    [this, state]() { HandleVoiceState(state); });
        });
}

void PixPhase0Display::HandleVoiceState(DeviceState state) {
    if (state == kDeviceStateIdle && voice_session_active_) {
        ESP_LOGI("PixUI", "Voice session ended");
        voice_session_active_ = false;
        manual_navigation_ = false;
        const bool keep_business_page = business_deadline_us_.load() != 0;
        if (!keep_business_page)
            CancelBusinessTimer();
        if (runtime_ && !model_.loading)
            runtime_->EndSession();
        if (!model_.loading && !keep_business_page)
            ShowStandby(false);
    } else if (state == kDeviceStateListening && !voice_session_active_) {
        voice_session_active_ = true;
        manual_navigation_ = false;
        ESP_LOGI("PixUI", "Voice session started");
        ShowStandby(true);
    }
}

void PixPhase0Display::SetStatus(const char* status) {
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
    listening_hint_until_us_ = esp_timer_get_time() + 2000000;
    ESP_LOGI("PixUI", "Listening ready after wake-word interrupt");
    UpdateStatusBar(true);
}

void PixPhase0Display::ShowNotification(const char* notification, int duration_ms) {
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
    if (state == kDeviceStateIdle && !manual_navigation_ && !model_.loading &&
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
    }
    UpdateStatusBar(true);
}

void PixPhase0Display::SetChatMessage(const char* role, const char* content) {
    if (runtime_ && role && content) {
        if (std::strcmp(role, "user") == 0 && content[0])
            manual_navigation_ = false;
        if (std::strcmp(role, "user") == 0 && content[0]) {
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
    CJsonUniquePtr parsed(cJSON_Parse(result.c_str()));
    const bool awaiting_voice_result = model_.loading && !voice_session_active_;
    const bool business_result = business_query && pix_demo::Text(parsed.get(), "status") == "ok" &&
                                 !pix_demo::Text(parsed.get(), "ui_page").empty();
    const auto previous_page = model_.page;
    const auto previous_language = model_.language;
    model_.Accept(result, language);
    const bool language_refresh = model_.page == previous_page &&
                                  model_.language != previous_language;
    if (manual_navigation_ || ((voice_session_active_ || awaiting_voice_result) &&
                               (business_result || language_refresh))) {
        if (business_result && !manual_navigation_)
            RestartBusinessTimer();
        Draw();
    } else if (awaiting_voice_result && pix_demo::Text(parsed.get(), "status") != "pending") {
        if (runtime_)
            runtime_->EndSession();
        ShowStandby(false);
    }
    ESP_LOGI("PixUI", "page=%s language=%s loading=%d", pix_demo::PageName(model_.page),
             model_.language.c_str(), model_.loading);
}

void PixPhase0Display::Open(pix_demo::Page page) {
    if (!runtime_)
        return;
    CancelBusinessTimer();
    manual_navigation_ = true;
    if (page == pix_demo::Page::Passport) {
        const auto snapshot = model_.Result();
        runtime_->DisplaySnapshot(snapshot, "passport_fixed");
        return;
    }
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
