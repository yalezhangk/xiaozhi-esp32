#pragma once

#include "pix_data.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace pix_demo {

class Runtime {
public:
    using Presenter = std::function<void(const std::string&, const std::string&, bool)>;
    explicit Runtime(Presenter presenter);
    void Start();
    void ObserveReply(const char* text);
    void ObserveUserSpeech(const char* text);
    void BeginTurn();
    void EndSession();
    void Navigate(Request request);
    void CancelNavigation();
    void DisplaySnapshot(const std::string& result, const std::string& page,
                         bool business_query = false);
    void DemoControl(bool reset);

private:
    static void Worker(void* context);
    void Run();
    void RegisterTools();
    std::string Submit(Request request);
    std::string Result(int id, const std::string& language);
    std::string Control(const std::string& scene, const std::string& action,
                        const std::string& language, const std::string& display);
    bool Cooperate();
    bool Hash(const std::string& path, uint64_t bytes, const std::string& expected,
              const FileChunk& consume);
    void Present(const std::string& result, const Request& request, uint32_t id,
                 uint32_t generation, uint32_t ui_epoch);
    int Tick() const;

    Presenter presenter_;
    Language language_;
    QueryContext context_;
    std::string scene_ = "thermal";
    std::string last_ui_;
    std::mutex mutex_;
    std::unique_ptr<Data> data_;
    // Only the storage worker uses this buffer. Keep it off the task stack.
    std::array<uint8_t, 16384> hash_buffer_;
    TaskHandle_t worker_ = nullptr;
    Request job_;
    std::string completed_;
    uint32_t last_id_ = 0;
    uint32_t completed_id_ = 0;
    uint32_t last_presented_id_ = 0;
    uint32_t job_generation_ = 1;
    uint32_t job_ui_epoch_ = 0;
    std::atomic<uint32_t> generation_{1};
    std::atomic<bool> first_query_rendered_{false};
    uint32_t ui_epoch_ = 0;
    uint32_t active_generation_ = 1;
    uint32_t cooperation_count_ = 0;
    uint64_t io_bytes_ = 0;
    uint32_t io_reads_ = 0;
    int64_t io_ms_ = 0;
    int64_t submitted_ms_ = 0;
    uint32_t max_tick_ = 2879;
    int64_t reset_ms_ = 0;
    int64_t deadline_ms_ = 0;
    bool busy_ = true;
    bool initialized_ = false;
    bool explicit_language_ = false;
    bool ui_pending_ = false;
    std::optional<Request> navigation_;
};

}  // namespace pix_demo
