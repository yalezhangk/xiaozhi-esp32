"""Exercise the production timeout and local-guide methods with host stubs."""

from __future__ import annotations

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BOARD = ROOT / "main/boards/alientek/atk-dnesp32s3"
ZIG = Path(os.environ.get(
    "RMA_TEST_ZIG", ROOT / ".tmp/rma_cpp_tools/ziglang/zig.exe"
))


def method(source: str, name: str) -> str:
    """Extract a complete production method for the host harness."""
    start = source.index(f"void RmaPhase0Display::{name}(")
    end = source.index("\n}\n", start) + 3
    return source[start:end]


class NameplateAutoTests(unittest.TestCase):
    def test_resource_is_opus_ogg(self) -> None:
        embedded = (BOARD / "nameplate_auto.ogg").read_bytes()
        self.assertEqual(embedded, (ROOT / "output/tts/nameplate_auto.ogg").read_bytes())
        self.assertEqual(embedded[:4], b"OggS")
        self.assertIn(b"OpusHead", embedded)

    def test_timeout_playback_and_turn_cancellation(self) -> None:
        source = (BOARD / "rma_phase0.cc").read_text(encoding="utf-8")
        callback_start = source.index("    business_timer.callback =")
        callback_end = source.index("    business_timer.arg =", callback_start)
        harness = r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
constexpr int ESP_OK = 0, pdPASS = 1;
enum DeviceState { kDeviceStateIdle, kDeviceStateListening, kDeviceStateSpeaking };
namespace rma_demo { enum class Page { Business, Passport }; }
int64_t now = 0;
int64_t esp_timer_get_time() { return now; }
struct Timer {
    std::function<void(void*)> callback;
    void* arg = nullptr;
    bool active = false;
    bool periodic = false;
    bool fail = false;
};
bool esp_timer_is_active(Timer* timer) { return timer->active; }
void esp_timer_stop(Timer* timer) { timer->active = false; }
int esp_timer_start_periodic(Timer* timer, int64_t period) {
    assert(period == 20000);
    if (timer->fail) return -1;
    timer->active = timer->periodic = true;
    return ESP_OK;
}
int esp_timer_start_once(Timer* timer, int64_t delay) {
    assert(delay == 30000000);
    if (timer->fail) return -1;
    timer->active = true;
    timer->periodic = false;
    return ESP_OK;
}
struct Audio {
    bool idle = true, voice = true, wake = true;
    bool IsPlaybackIdle() { return idle; }
    void EnableVoiceProcessing(bool value) { voice = value; }
    void EnableWakeWordDetection(bool value) { wake = value; }
};
struct Application {
    Audio audio;
    DeviceState state = kDeviceStateListening;
    bool user_speaking = false;
    bool connected = true, transition_fails = false;
    int clips = 0;
    std::vector<std::function<void()>> scheduled;
    static Application& GetInstance() { static Application app; return app; }
    Audio& GetAudioService() { return audio; }
    DeviceState GetDeviceState() { return state; }
    bool IsVoiceDetected() { return user_speaking; }
    bool IsVoiceServiceConnected() { return connected; }
    bool SetDeviceState(DeviceState value) {
        if (transition_fails) return false;
        state = value;
        return true;
    }
    void Schedule(std::function<void()> task) { scheduled.push_back(task); }
    void PlaySound(std::string_view) { ++clips; audio.idle = false; }
    void RunScheduled() {
        auto tasks = std::move(scheduled);
        scheduled.clear();
        for (auto& task : tasks) task();
    }
};
bool task_fails = false;
int xTaskCreate(void (*)(void*), const char*, int, void*, int, void*) {
    return task_fails ? 0 : pdPASS;
}
void vTaskDelete(void*) {}
const char nameplate_auto_start[] = "clip";
const char* nameplate_auto_end = nameplate_auto_start + 4;
struct SpiLcdDisplay {
    void SetChatMessage(const char*, const char*) {}
};
struct DisplayLockGuard {
    explicit DisplayLockGuard(void*) {}
    explicit operator bool() const { return true; }
};
struct Runtime {
    int turns = 0;
    void Navigate(rma_demo::Page) {}
    void BeginTurn() { ++turns; }
    void ObserveUserSpeech(const char*) {}
    void ObserveReply(const char*) {}
};
struct RmaPhase0Display : SpiLcdDisplay {
    Timer timer;
    Timer* business_timer_ = &timer;
    std::atomic<uint32_t> business_timer_generation_{1};
    std::atomic<bool> business_tick_pending_{false};
    std::shared_ptr<std::atomic<bool>> permission_alive_ =
        std::make_shared<std::atomic<bool>>(true);
    std::atomic<int64_t> business_deadline_us_{30000000};
    std::atomic<bool> nameplate_audio_active_{false};
    std::atomic<bool> nameplate_audio_task_running_{false};
    bool permission_active_ = false, voice_session_active_ = true;
    bool manual_navigation_ = false;
    bool thinking_ = false;
    int64_t listening_hint_until_us_ = 0;
    Runtime runtime;
    Runtime* runtime_ = &runtime;
    struct { void Hide(bool) {} } view_;
    struct {
        rma_demo::Page page = rma_demo::Page::Business;
        bool loading = false;
        void Select(rma_demo::Page value) { page = value; }
        rma_demo::Page Query() { return page; }
    } model_;
    int opens = 0, idle_exits = 0;
    void CancelBusinessTimer();
    void RestartBusinessTimer();
    void ShowListeningReadyHint();
    void SetChatMessage(const char*, const char*);
    bool IsPermissionFlowActive() { return permission_active_ || nameplate_audio_active_; }
    bool BusinessAllowed() { return true; }
    void UpdateStatusBar(bool) {}
    void BusinessTimerTick();
    void StartNameplateAudio();
    static void NameplateAudioTask(void*);
    void HandleVoiceState(DeviceState state) {
        assert(state == kDeviceStateIdle);
        ++idle_exits;
    }
    void Open(rma_demo::Page page);
    void Draw() { ++opens; }
    void SetupTimer();
    void Fire(bool run = true) {
        if (!timer.periodic) timer.active = false;
        timer.callback(timer.arg);
        if (run) Application::GetInstance().RunScheduled();
    }
};
'''
        for name in (
            "CancelBusinessTimer", "RestartBusinessTimer", "BusinessTimerTick",
            "StartNameplateAudio", "NameplateAudioTask", "SetChatMessage",
            "ShowListeningReadyHint",
            "Open",
        ):
            harness += method(source, name)
        harness += "\nvoid RmaPhase0Display::SetupTimer() {\n"
        harness += "    auto& business_timer = timer;\n"
        harness += source[callback_start:callback_end]
        harness += "    timer.arg = this; timer.active = true;\n}\n"
        harness += r'''
void Reset() {
    Application::GetInstance() = Application{};
    task_fails = false;
    now = 30000000;
}
int main() {
    auto& app = Application::GetInstance();
    // Speech finished at 20 s: the existing deadline still triggers at 30 s.
    Reset();
    RmaPhase0Display early;
    early.SetupTimer();
    now = 20000000;
    early.Fire();
    assert(early.opens == 0);
    now = 30000000;
    early.Fire();
    assert(early.opens == 1 && early.nameplate_audio_active_);
    assert(!app.audio.voice && !app.audio.wake);
    early.Open(rma_demo::Page::Business);
    early.SetChatMessage("user", "interrupt");
    early.ShowListeningReadyHint();
    assert(early.opens == 1 && early.runtime.turns == 0);
    assert(early.model_.page == rma_demo::Page::Passport);
    early.Fire();
    assert(app.state == kDeviceStateSpeaking); // Producer has not completed.
    early.NameplateAudioTask(&early);
    early.Fire();
    assert(app.state == kDeviceStateSpeaking); // Queued output still playing.
    app.audio.idle = true;
    early.Fire();
    assert(app.state == kDeviceStateListening && !early.nameplate_audio_active_);
    assert(!early.timer.active && app.clips == 1);
    early.Fire();
    assert(app.clips == 1 && early.opens == 1);

    // Speech lasts 40 s; STOP alone and gaps between sentences are insufficient.
    Reset();
    RmaPhase0Display late;
    late.SetupTimer();
    app.state = kDeviceStateSpeaking;
    late.Fire();
    assert(late.timer.periodic && late.business_deadline_us_ == 30000000);
    assert(late.opens == 0);
    now = 40000000;
    app.state = kDeviceStateListening;
    app.audio.idle = false;
    late.Fire();
    assert(late.opens == 0 && late.business_deadline_us_ == 30000000);
    app.state = kDeviceStateSpeaking;
    app.audio.idle = true;
    late.Fire();
    assert(late.opens == 0);
    app.state = kDeviceStateListening;
    late.Fire();
    assert(late.opens == 1 && late.nameplate_audio_active_);

    // A brief VAD pulse when 34 s playback ends must not add another 30 s.
    Reset();
    RmaPhase0Display vad_after_playback;
    vad_after_playback.SetupTimer();
    app.state = kDeviceStateSpeaking;
    app.audio.idle = false;
    vad_after_playback.Fire();
    now = 34000000;
    app.state = kDeviceStateListening;
    app.audio.idle = true;
    app.user_speaking = true;
    vad_after_playback.Fire();
    assert(vad_after_playback.opens == 0);
    assert(vad_after_playback.business_deadline_us_ == 30000000);
    now = 34100000;
    app.user_speaking = false;
    vad_after_playback.Fire();
    assert(vad_after_playback.opens == 1 && vad_after_playback.nameplate_audio_active_);

    // An explicit passport query never queues the automatic guide.
    Reset();
    RmaPhase0Display explicit_query;
    explicit_query.model_.page = rma_demo::Page::Passport;
    explicit_query.SetupTimer();
    explicit_query.Fire();
    assert(explicit_query.opens == 0 && app.clips == 0);
    assert(!explicit_query.nameplate_audio_active_);

    // A new turn invalidates even a timeout callback already in the main queue.
    Reset();
    RmaPhase0Display cancelled;
    cancelled.SetupTimer();
    cancelled.Fire(false);
    cancelled.CancelBusinessTimer();
    cancelled.business_deadline_us_ = 60000000;
    app.RunScheduled();
    assert(cancelled.opens == 0 && app.clips == 0);
    now = 60000000;
    cancelled.Fire();
    assert(cancelled.opens == 1);

    // VAD holds the page only while active, retaining the original deadline.
    Reset();
    RmaPhase0Display speech;
    speech.SetupTimer();
    app.user_speaking = true;
    speech.Fire();
    assert(speech.business_deadline_us_ == 30000000 && speech.opens == 0);
    assert(speech.timer.active && speech.timer.periodic);
    now += 100000;
    speech.Fire();
    assert(speech.business_deadline_us_ == 30000000 && speech.opens == 0);
    app.user_speaking = false;
    now += 100000;
    speech.Fire();
    assert(speech.opens == 1);

    // A follow-up answered without a new MCP result keeps automatic return armed.
    Reset();
    RmaPhase0Display followup;
    followup.SetupTimer();
    followup.Fire(false); // An old callback is already queued.
    followup.SetChatMessage("user", "Why is the interlock normal?");
    app.RunScheduled();
    assert(followup.opens == 0 && followup.runtime.turns == 1);
    assert(followup.business_deadline_us_ > now && followup.timer.active);
    followup.SetChatMessage("assistant", "The interlock status is normal.");
    now = followup.business_deadline_us_;
    followup.Fire();
    assert(followup.opens == 1);

    // Wake-word interruption also retains the business page's return path.
    Reset();
    RmaPhase0Display interrupted;
    interrupted.SetupTimer();
    interrupted.ShowListeningReadyHint();
    assert(interrupted.business_deadline_us_ > now && interrupted.timer.active);
    now = interrupted.business_deadline_us_;
    interrupted.Fire();
    assert(interrupted.opens == 1);

    // Standby and manual browsing must not acquire an automatic-return timer.
    Reset();
    RmaPhase0Display manual;
    manual.business_deadline_us_ = 0;
    manual.timer.active = false;
    manual.ShowListeningReadyHint();
    manual.SetChatMessage("user", "Hello");
    assert(manual.business_deadline_us_ == 0 && !manual.timer.active);

    // An ended session still cancels the task.
    Reset();
    RmaPhase0Display idle;
    idle.SetupTimer();
    app.state = kDeviceStateIdle;
    idle.Fire();
    assert(idle.business_deadline_us_ == 0 && idle.opens == 0);

    // Task/timer failure leaves the passport visible without trapping conversation.
    Reset();
    RmaPhase0Display failed;
    failed.SetupTimer();
    task_fails = true;
    failed.Fire();
    assert(failed.opens == 1);
    failed.Fire();
    assert(!failed.nameplate_audio_active_ && app.state == kDeviceStateListening);
    Reset();
    RmaPhase0Display no_timer;
    no_timer.SetupTimer();
    no_timer.timer.fail = true;
    no_timer.Fire();
    assert(no_timer.opens == 1 && !no_timer.nameplate_audio_active_);

    // A disconnect during the clip keeps playback complete and restores idle.
    Reset();
    RmaPhase0Display disconnected;
    disconnected.SetupTimer();
    disconnected.Fire();
    disconnected.NameplateAudioTask(&disconnected);
    app.state = kDeviceStateIdle;
    disconnected.Fire();
    assert(disconnected.nameplate_audio_active_);
    app.audio.idle = true;
    disconnected.Fire();
    assert(!disconnected.nameplate_audio_active_ && disconnected.idle_exits == 1);
    assert(app.state == kDeviceStateIdle && app.audio.wake);

    // Channel close may be suppressed by the exclusive guard: state stays Speaking.
    Reset();
    RmaPhase0Display closed;
    closed.SetupTimer();
    closed.Fire();
    closed.NameplateAudioTask(&closed);
    app.connected = false;
    closed.Fire();
    assert(closed.nameplate_audio_active_ && app.state == kDeviceStateSpeaking);
    app.audio.idle = true;
    closed.Fire();
    assert(app.state == kDeviceStateIdle && app.audio.wake && !app.audio.voice);
    assert(closed.idle_exits == 1 && !closed.nameplate_audio_active_);

    Reset();
    RmaPhase0Display rejected;
    rejected.SetupTimer();
    app.transition_fails = true;
    rejected.Fire();
    assert(!rejected.nameplate_audio_active_ && !rejected.timer.active);
    assert(app.audio.voice && app.audio.wake && app.clips == 0);

    // Teardown invalidates a timeout already scheduled on the main loop.
    Reset();
    RmaPhase0Display destroyed;
    destroyed.SetupTimer();
    destroyed.Fire(false);
    *destroyed.permission_alive_ = false;
    app.RunScheduled();
    assert(destroyed.opens == 0);
}
'''
        with tempfile.TemporaryDirectory(dir=ROOT / ".tmp") as directory:
            path = Path(directory)
            cpp = path / "nameplate_auto.cc"
            binary = path / "nameplate_auto.exe"
            cpp.write_text(harness, encoding="utf-8")
            subprocess.run(
                [str(ZIG), "c++", "-std=c++20", str(cpp), "-o", str(binary)],
                check=True, cwd=ROOT,
            )
            subprocess.run([str(binary)], check=True, cwd=ROOT)
