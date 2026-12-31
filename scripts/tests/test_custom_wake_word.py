"""Exercise the real MultiNet initialization and detection with a host interface."""

import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]


def definition(source: str, signature: str) -> str:
    start = source.index(signature)
    brace = source.index("{", start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


class CustomWakeWordTests(unittest.TestCase):
    def test_firmware_settings_activation_and_detection(self) -> None:
        compiler = shlex.split(os.environ.get("CXX", "c++"))
        if not compiler or shutil.which(compiler[0]) is None:
            self.skipTest("requires a host C++ compiler")
        source = (ROOT / "main/audio/wake_words/custom_wake_word.cc").read_text(
            encoding="utf-8"
        )
        methods = "\n".join(definition(source, signature) for signature in (
            "bool CustomWakeWord::Initialize(",
            "void CustomWakeWord::Stop()",
            "void CustomWakeWord::FeedSamples(",
        ))
        driver = r'''
            #include <atomic>
            #include <cassert>
            #include <cstdint>
            #include <deque>
            #include <functional>
            #include <mutex>
            #include <string>
            #include <vector>
            #define CONFIG_USE_CUSTOM_WAKE_WORD 1
            #define CONFIG_CUSTOM_WAKE_WORD "hai bai ying"
            #define CONFIG_CUSTOM_WAKE_WORD_DISPLAY "Hi, 百应"
            #define CONFIG_CUSTOM_WAKE_WORD_THRESHOLD 60
            #define CONFIG_SEND_WAKE_WORD_DATA 0
            #define ESP_LOGI(...) ((void)0)
            #define ESP_LOGW(...) ((void)0)
            #define ESP_LOGE(...) ((void)0)
            #define ESP_LOGD(...) ((void)0)
            #define ESP_OK 0
            #define ESP_MN_PREFIX "mn"
            #define MALLOC_CAP_INTERNAL 1
            #define MALLOC_CAP_SPIRAM 2
            unsigned heap_caps_get_free_size(int) { return 100000; }
            struct AudioCodec { int input_channels() { return 2; } };
            struct srmodel_list_t { int num = 1; };
            struct model_iface_data_t {} data;
            enum esp_mn_state_t { ESP_MN_STATE_DETECTED, ESP_MN_STATE_TIMEOUT };
            struct esp_mn_results_t {
                int num = 1;
                int command_id[1] = {1};
                char string[32] = "hai bai ying";
                float prob[1] = {0.9f};
            } result;
            bool model_available = true, create_ok = true, add_ok = true, update_ok = true;
            bool allocated = false;
            int clean_count = 0;
            float actual_threshold = 0;
            std::string actual_command;
            struct FakeMultiNet {
                model_iface_data_t* create(const char*, int duration) {
                    assert(duration == 3000);
                    return create_ok ? &data : nullptr;
                }
                void set_det_threshold(model_iface_data_t*, float value) { actual_threshold = value; }
                int get_samp_chunksize(model_iface_data_t*) { return 480; }
                void print_active_speech_commands(model_iface_data_t*) {}
                esp_mn_state_t detect(model_iface_data_t*, int16_t*) { return ESP_MN_STATE_DETECTED; }
                esp_mn_results_t* get_results(model_iface_data_t*) { return &result; }
                void clean(model_iface_data_t*) { ++clean_count; }
            } iface;
            srmodel_list_t* esp_srmodel_init(const char*) { return nullptr; }
            char* esp_srmodel_filter(srmodel_list_t*, const char*, const char* language) {
                assert(std::string(language) == "cn");
                static char name[] = "mn5q8_cn";
                return model_available ? name : nullptr;
            }
            FakeMultiNet* esp_mn_handle_from_name(const char*) { return &iface; }
            int esp_mn_commands_alloc(FakeMultiNet*, model_iface_data_t*) {
                allocated = true;
                return ESP_OK;
            }
            int esp_mn_commands_add(int id, const char* command) {
                assert(allocated && id == 1);
                actual_command = command;
                return add_ok ? ESP_OK : -1;
            }
            void* esp_mn_commands_update() { return update_ok ? nullptr : &data; }
            class CustomWakeWord {
            public:
                struct Command { std::string command, text, action; };
                AudioCodec* codec_ = nullptr;
                srmodel_list_t* models_ = nullptr;
                bool owns_models_ = false;
                std::string language_ = "cn";
                int duration_ = 3000;
                float threshold_ = 0.2f;
                std::deque<Command> commands_;
                char* mn_name_ = nullptr;
                FakeMultiNet* multinet_ = nullptr;
                model_iface_data_t* multinet_model_data_ = nullptr;
                std::vector<int16_t> input_buffer_;
                std::mutex input_buffer_mutex_;
                std::atomic<bool> running_ = false;
                std::string last_detected_wake_word_;
                std::function<void(const std::string&)> wake_word_detected_callback_;
                void ParseWakenetModelConfig() {
                    language_ = "en";
                    threshold_ = 0.2f;
                    commands_.push_back({"old command", "old display", "wake"});
                }
                bool Initialize(AudioCodec*, srmodel_list_t*);
                void FeedSamples(const int16_t*, size_t, bool);
                void Stop();
            };
        ''' + methods + r'''
            int main() {
                AudioCodec codec;
                srmodel_list_t models;
                CustomWakeWord wake;
                assert(wake.Initialize(&codec, &models));
                assert(wake.commands_.size() == 1 && wake.language_ == "cn");
                assert(actual_command == "hai bai ying" && actual_threshold == 0.6f);
                int events = 0;
                wake.wake_word_detected_callback_ = [&](const std::string& word) {
                    assert(word == "Hi, 百应");
                    ++events;
                };
                std::vector<int16_t> pcm(480);
                wake.running_ = true;
                result.command_id[0] = 0;
                wake.FeedSamples(pcm.data(), pcm.size(), true);
                assert(events == 0 && wake.running_);
                result.command_id[0] = 1;
                wake.FeedSamples(pcm.data(), pcm.size(), true);
                assert(events == 1 && !wake.running_ && wake.input_buffer_.empty());
                const int before = clean_count;
                wake.Stop();
                assert(clean_count == before + 1);
                model_available = false;
                CustomWakeWord missing;
                assert(!missing.Initialize(&codec, &models));
                model_available = true;
                create_ok = false;
                CustomWakeWord allocation;
                assert(!allocation.Initialize(&codec, &models));
                create_ok = true;
                add_ok = false;
                CustomWakeWord command;
                assert(!command.Initialize(&codec, &models));
                add_ok = true;
                update_ok = false;
                CustomWakeWord activation;
                assert(!activation.Initialize(&codec, &models));
            }
        '''
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            probe = path / "custom_wake_word.cc"
            probe.write_text(driver, encoding="utf-8")
            executable = path / "custom_wake_word.exe"
            compiled = subprocess.run(
                compiler + ["-std=c++17", str(probe), "-o", str(executable)],
                capture_output=True, text=True, check=False,
            )
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            result = subprocess.run(
                [str(executable)], capture_output=True, text=True, check=False,
            )
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
