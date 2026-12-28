"""Run the real display session-exit methods with host-side dependencies."""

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
    """Extract a complete method, keeping its production control flow."""
    start = source.index(f"void RmaPhase0Display::{name}(")
    end = source.index("\n}\n", start) + 3
    return source[start:end]


class VoiceExitTests(unittest.TestCase):
    def test_startup_query_keeps_existing_standby_visible(self) -> None:
        source = (BOARD / "rma_phase0.cc").read_text(encoding="utf-8")
        harness = r'''
#include <cassert>
#include <memory>
#include <string>
#define ESP_LOGI(...) ((void)0)
struct cJSON { std::string status; };
cJSON* cJSON_Parse(const char* text) { return new cJSON{text}; }
using CJsonUniquePtr = std::unique_ptr<cJSON>;
namespace rma_demo {
std::string Text(const cJSON* data, const char* key) {
    return std::string(key) == "status" ? data->status : "overview";
}
struct Model {
    bool loading = false;
    int page = 0;
    std::string language = "zh-CN";
    void Accept(const std::string& result, const std::string& lang) {
        loading = result == "pending";
        language = lang;
    }
};
}
struct Runtime {
    int ended = 0;
    void EndSession() { ++ended; }
};
struct RmaPhase0Display {
    bool permission_active_ = false;
    bool nameplate_audio_active_ = false;
    bool voice_session_active_ = false;
    bool manual_navigation_ = false;
    rma_demo::Model model_;
    Runtime runtime;
    Runtime* runtime_ = &runtime;
    bool standby = true;
    int draws = 0;
    int timers = 0;
    void RestartBusinessTimer() { ++timers; }
    void Draw() { ++draws; standby = false; }
    void ShowStandby(bool listening) { assert(!listening); standby = true; }
    void Render(const std::string&, const std::string&, bool);
};
'''
        harness += method(source, "Render")
        harness += r'''
int main() {
    // Runtime::Submit sends pending; Runtime::Present sends the completed query.
    RmaPhase0Display boot;
    boot.Render("pending", "zh-CN", false);
    boot.Render("ok", "zh-CN", true);
    assert(boot.standby && boot.draws == 0 && boot.timers == 0);
    assert(boot.runtime.ended == 0 && !boot.model_.loading);
    boot.Render("ok", "en", false);
    assert(boot.standby && boot.draws == 0);
    RmaPhase0Display voice;
    voice.voice_session_active_ = true;
    voice.Render("pending", "zh-CN", false);
    voice.Render("ok", "zh-CN", true);
    assert(!voice.standby && voice.draws == 1 && voice.timers == 1);
    RmaPhase0Display manual;
    manual.manual_navigation_ = true;
    manual.Render("pending", "zh-CN", false);
    manual.Render("ok", "zh-CN", true);
    assert(!manual.standby && manual.draws == 2 && manual.timers == 0);
    RmaPhase0Display guide;
    guide.nameplate_audio_active_ = true;
    guide.manual_navigation_ = true;
    guide.Render("ok", "en", true);
    assert(guide.draws == 0 && guide.timers == 0);
    // A result arriving after exit cannot reopen a previously loading voice page.
    voice.voice_session_active_ = false;
    voice.model_.loading = true;
    voice.Render("ok", "zh-CN", true);
    assert(voice.standby && voice.draws == 1 && voice.timers == 1);
}
'''
        self.run_harness(harness)

    def test_session_exit_cancels_business_page_and_pending_query(self) -> None:
        source = (BOARD / "rma_phase0.cc").read_text(encoding="utf-8")
        harness = r'''
#include <atomic>
#include <cassert>
#include <initializer_list>
#define ESP_LOGI(...) ((void)0)
enum DeviceState { kDeviceStateIdle, kDeviceStateListening };
bool esp_timer_is_active(void*) { return true; }
void esp_timer_stop(void*) {}
struct Runtime {
    int ended = 0;
    void EndSession() { ++ended; }
};
struct RmaPhase0Display {
    bool permission_active_ = false;
    bool voice_session_active_ = true;
    bool manual_navigation_ = true;
    bool permission_home_pending_ = false;
    bool thinking_ = true;
    long long listening_hint_until_us_ = 1;
    bool IsPermissionFlowActive() { return permission_active_; }
    struct { bool loading = false; } model_;
    std::atomic<long long> business_deadline_us_{30000000};
    std::atomic<unsigned> business_timer_generation_{1};
    void* business_timer_ = this;
    Runtime runtime;
    Runtime* runtime_ = &runtime;
    bool standby = false;
    bool listening = false;
    void ShowStandby(bool value) { standby = true; listening = value; }
    void HandleVoiceState(DeviceState state);
    void CancelBusinessTimer();
};
'''
        harness += method(source, "CancelBusinessTimer")
        harness += method(source, "HandleVoiceState")
        harness += r'''
int main() {
    for (bool loading : {false, true}) {
        for (long long deadline : {0LL, 30000000LL}) {
            RmaPhase0Display display;
            display.model_.loading = loading;
            display.business_deadline_us_ = deadline;
            display.HandleVoiceState(kDeviceStateIdle);
            assert(display.standby && !display.listening);
            assert(!display.voice_session_active_ && !display.manual_navigation_);
            assert(!display.model_.loading);
            assert(display.business_deadline_us_ == 0);
            assert(display.business_timer_generation_ == 2);
            assert(display.runtime.ended == 1);
            display.HandleVoiceState(kDeviceStateIdle);
            assert(display.runtime.ended == 1);
            display.standby = false;
            display.HandleVoiceState(kDeviceStateListening);
            assert(display.voice_session_active_);
            assert(display.standby && display.listening);
        }
    }
    RmaPhase0Display permission;
    permission.permission_active_ = true;
    permission.HandleVoiceState(kDeviceStateIdle);
    assert(!permission.standby && permission.runtime.ended == 0);
    RmaPhase0Display manual;
    manual.voice_session_active_ = false;
    manual.HandleVoiceState(kDeviceStateIdle);
    assert(manual.manual_navigation_ && !manual.standby);
}
'''
        self.run_harness(harness)

    def run_harness(self, harness: str) -> None:
        with tempfile.TemporaryDirectory(dir=ROOT / ".tmp") as directory:
            path = Path(directory)
            cpp = path / "voice_exit.cc"
            binary = path / "voice_exit.exe"
            cpp.write_text(harness, encoding="utf-8")
            subprocess.run(
                [str(ZIG), "c++", "-std=c++20", str(cpp), "-o", str(binary)],
                check=True, cwd=ROOT,
            )
            subprocess.run([str(binary)], check=True, cwd=ROOT)
