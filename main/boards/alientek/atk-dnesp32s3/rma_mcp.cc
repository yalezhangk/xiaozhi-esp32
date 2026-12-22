#include "rma_mcp.h"
#include "rma_ui_model.h"

#include "application.h"
#include "mcp_server.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <psa/crypto.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <utility>

namespace rma_demo {
namespace {
constexpr char kTag[] = "RmaData";
int64_t Now() { return esp_timer_get_time() / 1000; }
Property String(const char* key, const char* value = "", size_t maximum = 48) {
    auto property = Property(key, kPropertyTypeString, std::string(value));
    property.SetMaxLength(maximum);
    return property;
}
std::string Ack(const char* status, uint32_t id, const std::string& language, int64_t elapsed = 0) {
    CJsonUniquePtr result(cJSON_CreateObject());
    cJSON_AddStringToObject(result.get(), "status", status);
    cJSON_AddBoolToObject(result.get(), "demo", true);
    cJSON_AddNumberToObject(result.get(), "request_id", id);
    cJSON_AddStringToObject(result.get(), "language", language.c_str());
    cJSON_AddNumberToObject(result.get(), "schema_version", 1);
    cJSON_AddStringToObject(result.get(), "device_id", "RM AirSet-AH01");
    for (const char* key : {"dataset_version", "scene_id", "snapshot_id", "as_of"})
        cJSON_AddNullToObject(result.get(), key);
    bool pending = std::string(status) == "pending";
    if (pending) {
        cJSON_AddNumberToObject(result.get(), "elapsed_ms", elapsed);
        cJSON_AddNumberToObject(result.get(), "timeout_ms", 60000);
        cJSON_AddNumberToObject(result.get(), "retry_after_ms", 500);
    }
    cJSON_AddStringToObject(
        result.get(), "message",
        pending
            ? (language == "en"
                   ? "Keep polling self.rma.get_result with this request_id until completion or "
                     "timeout_ms. Pending is still running, not a failure or measurement."
                   : "继续使用同一 request_id 轮询 self.rma.get_result，直到完成或 timeout_ms；"
                     "pending 表示仍在执行，不能仅按轮询次数宣告失败，也不是测量数据。")
            : (language == "en" ? "Language synchronized; no business values returned."
                                : "语言已同步，未返回业务数值。"));
    return Encode(result.get());
}
Request ErrorRequest(const std::string& scene, const std::string& language) {
    Request request;
    request.scene = scene;
    request.language = language;
    return request;
}

std::string UiEvent(const std::string& result, const Request& request) {
    CJsonUniquePtr root(cJSON_Parse(result.c_str()));
    if (!root)
        return result;
    auto page = request.ui_page;
    if (request.tool == "get_asset")
        page = "passport_fixed";
    if (page.empty()) {
        if (request.tool == "get_overview")
            page = "overview";
        else if (request.tool == "get_history")
            page = "history";
        else if (request.tool == "get_thermal")
            page = request.point == "all" ? "thermal" : "thermal_detail";
        else if (request.tool == "get_breaker")
            page = request.section == "coils" ? "breaker_coils"
                   : request.section == "events" ? "breaker_event"
                   : "breaker";
        else if (request.tool == "get_environment")
            page = "environment";
        else if (request.tool == "get_gas_pressure_status")
            page = "gas";
        else if (request.tool == "get_pd")
            page = "pd";
        else if (request.tool == "get_protection")
            page = "protection";
        else if (request.tool == "get_alarms")
            page = request.event_id.empty()       ? "alarms"
                                                    : "alarm_detail";
        else
            page = "summary";
    }
    cJSON_DeleteItemFromObjectCaseSensitive(root.get(), "ui_page");
    cJSON_AddStringToObject(root.get(), "ui_page",
                            page == "passport_fixed" ? "passport" : page.c_str());
    if (page == "passport" || page == "passport_fixed") {
        cJSON_DeleteItemFromObjectCaseSensitive(root.get(), "ui_fixed");
        cJSON_AddBoolToObject(root.get(), "ui_fixed", page == "passport_fixed");
    }
    if (request.tool == "get_history") {
        cJSON_AddStringToObject(root.get(), "ui_module", request.module.c_str());
        cJSON_AddStringToObject(root.get(), "ui_period",
                                !request.from_epoch.empty() ? "custom"
                                : request.period.empty()    ? "6m"
                                                            : request.period.c_str());
    }
    if (request.tool == "get_alarms")
        cJSON_AddStringToObject(root.get(), "ui_status",
                                request.status.empty() ? "active" : request.status.c_str());
    return Encode(root.get());
}
}  // namespace

Runtime::Runtime(Presenter presenter) : presenter_(std::move(presenter)) {
    IoHooks hooks;
    hooks.cooperate = [this]() { return Cooperate(); };
    hooks.verify_hash = [this](const std::string& path, uint64_t bytes, const std::string& hash,
                               const FileChunk& consume) {
        return Hash(path, bytes, hash, consume);
    };
    data_ = std::make_unique<Data>("/sdcard/rma_demo", std::move(hooks));
}

void Runtime::Start() {
    reset_ms_ = Now();
    RegisterTools();
    if (xTaskCreate(Worker, "rma_data", 12288, this, 1, &worker_) != pdPASS) {
        worker_ = nullptr;
        busy_ = false;
        ESP_LOGE(kTag, "Worker allocation failed; original speech remains available");
    }
}

void Runtime::Worker(void* context) { static_cast<Runtime*>(context)->Run(); }

bool Runtime::Cooperate() {
    if (++cooperation_count_ % 32 == 0)
        vTaskDelay(1);
    return generation_.load() == active_generation_ && Now() < deadline_ms_;
}

bool Runtime::Hash(const std::string& path, uint64_t expected_bytes, const std::string& expected,
                   const FileChunk& consume) {
    std::unique_ptr<FILE, decltype(&std::fclose)> file(std::fopen(path.c_str(), "rb"), std::fclose);
    if (!file)
        return false;
    psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
    if (psa_hash_setup(&hash, PSA_ALG_SHA_256) != PSA_SUCCESS)
        return false;
    uint64_t bytes = 0;
    size_t count;
    bool valid = true;
    for (;;) {
        const int64_t read_started = Now();
        count = std::fread(hash_buffer_.data(), 1, hash_buffer_.size(), file.get());
        io_ms_ += Now() - read_started;
        if (!count)
            break;
        ++io_reads_;
        io_bytes_ += count;
        bytes += count;
        if (bytes > expected_bytes || !Cooperate() ||
            psa_hash_update(&hash, hash_buffer_.data(), count) != PSA_SUCCESS ||
            (consume && !consume(hash_buffer_.data(), count))) {
            valid = false;
            break;
        }
    }
    uint8_t digest[32];
    size_t length = 0;
    valid = valid && !std::ferror(file.get()) && bytes == expected_bytes &&
            psa_hash_finish(&hash, digest, sizeof(digest), &length) == PSA_SUCCESS && length == 32;
    psa_hash_abort(&hash);
    if (!valid)
        return false;
    char encoded[65];
    for (size_t i = 0; i < 32; ++i)
        std::snprintf(encoded + i * 2, 3, "%02x", digest[i]);
    return expected == encoded;
}

void Runtime::Run() {
    active_generation_ = generation_.load();
    const int64_t open_started = Now();
    deadline_ms_ = open_started + 180000;
    bool crypto = psa_crypto_init() == PSA_SUCCESS;
    bool ready = crypto && data_->Open(false);
    ESP_LOGI(kTag, "TF startup validation elapsed_ms=%lld version=%s stack_remaining=%u",
             Now() - open_started, ready ? data_->Config().version.c_str() : "unavailable",
             static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    uint32_t startup_generation = active_generation_;
    std::string default_scene = ready ? data_->Config().default_scene : "thermal";
    uint32_t maximum = ready ? data_->Config().max_tick : 2879;
    std::string package_error = data_->Error();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        busy_ = false;
        initialized_ = true;
    }
    Application::GetInstance().Schedule(
        [this, ready, default_scene, maximum, package_error, startup_generation]() {
            if (ready) {
                max_tick_ = maximum;
                if (generation_.load() == startup_generation) {
                    scene_ = default_scene;
                    reset_ms_ = Now();
                }
            }
            ESP_LOGI(kTag, "Package %s (%s)", ready ? "ready" : "fallback", package_error.c_str());
            auto first = navigation_.value_or(Request{});
            navigation_.reset();
            if (first.tool.empty()) {
                first.tool = "get_overview";
                first.ui_page = "overview";
                first.tick = -1;
            }
            first.language = language_.Reply();
            auto accepted = Submit(first);
            CJsonUniquePtr response(cJSON_Parse(accepted.c_str()));
            if (Text(response.get(), "status") != "pending")
                presenter_(UiEvent(accepted, first), language_.Display(), false);
        });
    bool first_query_done = false;
    int64_t background_started = 0;
    for (;;) {
        if (first_query_done && first_query_rendered_.load() && data_->Ready() &&
            data_->ValidationPending()) {
            if (ulTaskNotifyTake(pdTRUE, 0) == 0) {
                if (!background_started)
                    background_started = Now();
                active_generation_ = generation_.load();
                deadline_ms_ = Now() + 180000;
                if (!data_->ValidateNext() && !data_->Ready()) {
                    ESP_LOGE(kTag, "TF background validation failed: %s", data_->Error().c_str());
                    Application::GetInstance().Schedule([this]() {
                        auto request = ErrorRequest(scene_, language_.Reply());
                        request.ui_page = "overview";
                        last_ui_ =
                            UiEvent(Data::ErrorResult(request, "STORAGE_INTEGRITY_ERROR"), request);
                        presenter_(last_ui_, language_.Display(), false);
                    });
                } else if (!data_->ValidationPending()) {
                    ESP_LOGI(kTag, "TF background validation complete elapsed_ms=%lld",
                             Now() - background_started);
                }
                continue;
            }
        } else {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        }
        Request request;
        uint32_t id, generation, ui_epoch;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!busy_)
                continue;
            request = job_;
            id = last_id_;
            generation = job_generation_;
            ui_epoch = job_ui_epoch_;
        }
        active_generation_ = generation;
        deadline_ms_ = Now() + (request.tool == "__reload" ? 180000 : 60000);
        int64_t start = Now();
        io_bytes_ = 0;
        io_reads_ = 0;
        io_ms_ = 0;
        bool reload = request.tool == "__reload";
        if (reload) {
            data_->Open();
            request.tool = "get_overview";
        }
        auto result = data_->Query(request);
        CJsonUniquePtr diagnostic(cJSON_Parse(result.c_str()));
        ESP_LOGI(kTag,
                 "query request=%lu status=%s version=%s scene=%s snapshot=%d "
                 "point=%s period=%s from=%s to=%s io_bytes=%llu io_reads=%lu io_ms=%lld",
                 static_cast<unsigned long>(id), Text(diagnostic.get(), "status").c_str(),
                 Text(diagnostic.get(), "dataset_version").c_str(), request.scene.c_str(),
                 request.tick, request.point.c_str(), request.period.c_str(),
                 request.from_epoch.c_str(), request.to_epoch.c_str(),
                 static_cast<unsigned long long>(io_bytes_), static_cast<unsigned long>(io_reads_),
                 io_ms_);
        uint32_t new_maximum = data_->Ready() ? data_->Config().max_tick : 2879;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            completed_ = result;
            completed_id_ = id;
            busy_ = false;
        }
        ESP_LOGI(
            kTag,
            "request=%lu tool=%s elapsed_ms=%lld bytes=%u internal=%u min=%u psram=%u stack=%u",
            static_cast<unsigned long>(id), request.tool.c_str(), Now() - start,
            static_cast<unsigned>(result.size()),
            static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
            static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
            static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
            static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        Application::GetInstance().Schedule([this, result = std::move(result), request, id,
                                             generation, ui_epoch, reload, new_maximum]() {
            if (reload && generation == generation_.load() && id == last_id_)
                max_tick_ = new_maximum;
            Present(result, request, id, generation, ui_epoch);
            if (!first_query_rendered_.exchange(true))
                xTaskNotifyGive(worker_);
            if (navigation_) {
                auto next = std::move(*navigation_);
                navigation_.reset();
                Navigate(std::move(next));
            }
        });
        first_query_done = true;
    }
}

int Runtime::Tick() const {
    return static_cast<int>(
        std::min<int64_t>(max_tick_, std::max<int64_t>(0, Now() - reset_ms_) / 30000));
}

std::string Runtime::Submit(Request request) {
    request = ResolveThermalFollowup(std::move(request), context_);
    if (request.language == "zh-CN" || request.language == "en")
        explicit_language_ = true;
    if (language_.Resolve(request.language))
        ++ui_epoch_;
    request.language = language_.Reply();
    request.scene = scene_;
    if (request.tick < 0)
        request.tick = Tick();
    if (request.tool == "get_history") {
        if (request.module.empty())
            request.module = context_.module;
        if (request.metric.empty() && request.module == context_.module)
            request.metric = context_.metric;
        if (request.point.empty() && request.module == context_.module)
            request.point = context_.points;
        if (request.metric.empty())
            request.metric = request.module == "thermal"        ? "temperature_c"
                             : request.module == "environment"  ? "humidity_pct"
                             : request.module == "pd"           ? "amplitude_pc"
                             : request.module == "breaker_state" ? "opening_count"
                             : request.module == "gas"           ? "gas_pressure_p20"
                                                                : "active_kw";
        if (request.point.empty() && request.module == "thermal")
            request.point = "T08";
        if (request.point.empty() && request.module == "pd")
            request.point = "B";
        context_.InheritWindow(request.period, request.from_epoch, request.to_epoch);
    }
    if (request.tool == "get_thermal" && request.point.empty()) {
        request.point = context_.module == "thermal" ? context_.points : "T08";
    }
    if (request.point == "same_group") {
        constexpr const char* groups[] = {"busbar", "upper", "lower", "cable"};
        for (const char* group : groups) {
            if (context_.points == group) {
                request.point = group;
                break;
            }
        }
    }
    if (request.point == "same_group") {
        std::string point = context_.points.substr(0, 3);
        if (point.size() != 3 || point[0] != 'T' || point < "T01" || point > "T12") {
            return Data::ErrorResult(request, "POINT_CONTEXT_REQUIRED");
        }
        constexpr const char* groups[] = {"busbar", "upper", "lower", "cable"};
        int number = (point[1] - '0') * 10 + point[2] - '0';
        request.point = groups[(number - 1) / 3];
    }
    std::unique_lock<std::mutex> lock(mutex_);
    if (!worker_)
        return Data::ErrorResult(request, "WORKER_UNAVAILABLE");
    if (busy_)
        return Data::ErrorResult(request,
                                 initialized_ ? "QUERY_BUSY_RETRY" : "PACKAGE_LOADING_RETRY");
    if (request.tick > static_cast<int>(max_tick_))
        return Data::ErrorResult(request, "INVALID_SNAPSHOT");
    ++last_id_;
    submitted_ms_ = Now();
    job_ = std::move(request);
    completed_.clear();
    completed_id_ = 0;
    job_generation_ = generation_.load();
    job_ui_epoch_ = ui_epoch_;
    busy_ = true;
    xTaskNotifyGive(worker_);
    auto pending = Ack("pending", last_id_, language_.Reply());
    lock.unlock();
    ui_pending_ = true;
    if ((job_.tool != "get_asset" && job_.tool != "get_report") || !job_.ui_page.empty())
        presenter_(UiEvent(pending, job_), language_.Display(), false);
    return pending;
}

void Runtime::CancelNavigation() {
    navigation_.reset();
    BeginTurn();
}

void Runtime::DisplaySnapshot(const std::string& result, const std::string& page,
                              bool business_query) {
    CancelNavigation();
    explicit_language_ =
        true;  // Ignore late TTS text from the turn interrupted by local navigation.
    Request request;
    request.ui_page = page;
    last_ui_ = UiEvent(result.empty() ? Data::ErrorResult(ErrorRequest(scene_, language_.Reply()),
                                                          "RESULT_UNAVAILABLE")
                                      : result,
                       request);
    presenter_(last_ui_, language_.Display(), business_query);
}

void Runtime::Navigate(Request request) {
    navigation_.reset();
    request.language = language_.Reply();
    BeginTurn();
    explicit_language_ = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (busy_)
            navigation_ = request;
    }
    if (navigation_) {
        ui_pending_ = true;
        presenter_(UiEvent(Ack("pending", 0, language_.Reply()), request), language_.Display(),
                   false);
        return;
    }
    auto accepted = Submit(request);
    CJsonUniquePtr response(cJSON_Parse(accepted.c_str()));
    if (Text(response.get(), "status") != "pending")
        presenter_(UiEvent(accepted, request), language_.Display(), false);
}

std::string Runtime::Result(int id, const std::string& language) {
    if (language == "zh-CN" || language == "en")
        explicit_language_ = true;
    if (language_.Resolve(language))
        ++ui_epoch_;
    auto request = ErrorRequest(scene_, language_.Reply());
    std::string result;
    Request job;
    uint32_t generation, ui_epoch;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (id <= 0 || static_cast<uint32_t>(id) != last_id_ ||
            job_generation_ != generation_.load() || job_.language != language_.Reply() ||
            job_ui_epoch_ != ui_epoch_)
            return Data::ErrorResult(request, "STALE_OR_UNKNOWN_REQUEST");
        if (busy_)
            return Ack("pending", id, language_.Reply(), Now() - submitted_ms_);
        if (completed_id_ != static_cast<uint32_t>(id))
            return Data::ErrorResult(request, "RESULT_UNAVAILABLE");
        result = completed_;
        job = job_;
        generation = job_generation_;
        ui_epoch = job_ui_epoch_;
    }
    Present(result, job, id, generation, ui_epoch);
    return result;
}

void Runtime::Present(const std::string& result, const Request& request, uint32_t id,
                      uint32_t generation, uint32_t ui_epoch) {
    if (generation_.load() != generation || id != last_id_ || ui_epoch != ui_epoch_ ||
        request.language != language_.Reply())
        return;
    CJsonUniquePtr parsed(cJSON_Parse(result.c_str()));
    if (parsed && Text(parsed.get(), "status") == "ok") {
        auto data = Item(parsed.get(), "data");
        if (request.tool == "get_thermal") {
            auto points = Item(data, "points");
            auto point = cJSON_GetArrayItem(points, 0);
            if (point)
                context_.SetBusiness(
                    "thermal",
                    request.point == "highest" ? Text(point, "point_id", "T08") : request.point,
                    "temperature_c");
        } else if (request.tool == "get_history") {
            context_.SetBusiness(request.module, request.point, request.metric);
            context_.RememberWindow(request.period, request.from_epoch, request.to_epoch);
        } else if (request.tool == "get_environment")
            context_.SetBusiness("environment", "", "humidity_pct");
        else if (request.tool == "get_gas_pressure_status")
            context_.SetBusiness("gas", "", "gas_pressure_p20");
        else if (request.tool == "get_pd")
            context_.SetBusiness("pd", request.point.empty() ? "B" : request.point, "amplitude_pc");
        else if (request.tool == "get_breaker" && request.section == "coils")
            context_.SetBusiness("breaker_state", "", "opening_count");
        else if (request.tool == "get_protection")
            context_.SetBusiness("electrical", "", "active_kw");
    }
    ui_pending_ = false;
    if (request.tool == "get_report" && request.ui_page.empty())
        return;
    const auto event = UiEvent(result, request);
    if (last_ui_ != event || last_presented_id_ != id) {
        last_ui_ = event;
        last_presented_id_ = id;
        presenter_(event, language_.Display(), Text(parsed.get(), "status") == "ok");
    }
}

void Runtime::ObserveReply(const char* text) {
    if (!explicit_language_ && language_.ObserveReply(text)) {
        ++ui_epoch_;
        if (!last_ui_.empty())
            presenter_(last_ui_, language_.Display(), false);
    }
}

void Runtime::ObserveUserSpeech(const char* text) {
    if (language_.ObserveUserSpeech(text))
        ++ui_epoch_;
}

void Runtime::BeginTurn() {
    navigation_.reset();
    explicit_language_ = false;
    ++ui_epoch_;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (initialized_ && (!busy_ || job_.tool != "__reload"))
            ++generation_;
    }
    if (ui_pending_ && !last_ui_.empty()) {
        ui_pending_ = false;
        presenter_(last_ui_, language_.Display(), false);
    }
}

void Runtime::EndSession() {
    navigation_.reset();
    ui_pending_ = false;
    ++ui_epoch_;
    ++generation_;
}

std::string Runtime::Control(const std::string& scene, const std::string& action,
                             const std::string& language, const std::string& display) {
    if (language_.Resolve(language))
        ++ui_epoch_;
    if (language == "zh-CN" || language == "en")
        explicit_language_ = true;
    auto request = ErrorRequest(scene_, language_.Reply());
    if (!display.empty() && !language_.SetDisplay(display))
        return Data::ErrorResult(request, "INVALID_DISPLAY_LANGUAGE");
    if (action == "sync_language" && display == "auto" &&
        (language == "zh-CN" || language == "en"))
        language_.SyncSpokenToReply();
    if (action == "sync_language" || action == "show_current") {
        if (action == "show_current" && last_ui_.empty())
            return Data::ErrorResult(request, "RESULT_UNAVAILABLE");
        if (!last_ui_.empty())
            presenter_(last_ui_, language_.Display(), false);
        return Ack("ok", 0, language_.Reply());
    }
    if (action != "switch" && action != "reset" && action != "reload")
        return Data::ErrorResult(request, "INVALID_ACTION");
    if (!scene.empty() && !Package::Scene(scene))
        return Data::ErrorResult(request, "UNKNOWN_SCENE");
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!initialized_)
            return Data::ErrorResult(request, "PACKAGE_LOADING_RETRY");
        if (busy_ && (action == "reload" || job_.tool == "__reload"))
            return Data::ErrorResult(request, "QUERY_BUSY_RETRY");
    }
    if (!scene.empty())
        scene_ = scene;
    navigation_.reset();
    ++generation_;
    ++ui_epoch_;
    context_ = {};
    reset_ms_ = Now();
    last_ui_.clear();
    presenter_(
        Data::ErrorResult(ErrorRequest(scene_, language_.Reply()), "SCENE_CHANGED_DATA_PENDING"),
        language_.Display(), false);
    if (action != "reload") {
        auto result = cJSON_CreateObject();
        CJsonUniquePtr owner(result);
        cJSON_AddStringToObject(result, "status", "ok");
        cJSON_AddNumberToObject(result, "schema_version", 1);
        cJSON_AddStringToObject(result, "device_id", "RM AirSet-AH01");
        cJSON_AddStringToObject(result, "source", "DEMO_CONTROL");
        cJSON_AddNullToObject(result, "dataset_version");
        cJSON_AddNullToObject(result, "as_of");
        cJSON_AddBoolToObject(result, "demo", true);
        cJSON_AddBoolToObject(result, "context_cleared", true);
        cJSON_AddStringToObject(result, "scene_id", scene_.c_str());
        cJSON_AddStringToObject(result, "language", language_.Reply().c_str());
        cJSON_AddNumberToObject(result, "snapshot_id", 0);
        return Encode(result);
    }
    Request overview;
    overview.tool = action == "reload" ? "__reload" : "get_overview";
    overview.language = language_.Reply();
    auto submitted = Submit(overview);
    return submitted;
}

void Runtime::RegisterTools() {
    auto& server = McpServer::GetInstance();
    auto add = [&](const char* name, const char* description, PropertyList parameters) {
        parameters.AddProperty(String("language", "", 16));
        parameters.AddProperty(Property("snapshot_id", kPropertyTypeInteger, -1, -1, 65535));
        server.AddTool(
            std::string("self.rma.") + name,
            std::string(description) +
                " Read-only. Returns pending request_id; poll self.rma.get_result. "
                "language=zh-CN/en; empty inherits. snapshot_id=-1 captures current "
                "tick.",
            parameters,
            [this, name = std::string(name)](const PropertyList& properties) -> ToolResult {
                Request request;
                request.tool = name;
                for (const auto& property : const_cast<PropertyList&>(properties)) {
                    const auto& key = property.name();
                    if (property.type() == kPropertyTypeString) {
                        const auto& value = property.value<std::string>();
                        if (key == "language")
                            request.language = value;
                        else if (key == "point_id" || key == "points" || key == "phase")
                            request.point = value;
                        else if (key == "module" || key == "event_kind")
                            request.module = value;
                        else if (key == "metric")
                            request.metric = value;
                        else if (key == "period")
                            request.period = value;
                        else if (key == "section")
                            request.section = value;
                        else if (key == "event_id")
                            request.event_id = value;
                        else if (key == "status")
                            request.status = value;
                        else if (key == "from_epoch")
                            request.from_epoch = value;
                        else if (key == "to_epoch")
                            request.to_epoch = value;
                    } else if (property.type() == kPropertyTypeInteger) {
                        int value = property.value<int>();
                        if (key == "snapshot_id")
                            request.tick = value;
                        else if (key == "cursor")
                            request.cursor = value;
                        else if (key == "limit")
                            request.limit = value;
                        else if (key == "max_points")
                            request.max_points = value;
                    }
                }
                return ReturnValue(Submit(std::move(request)));
            });
    };
    add("get_overview",
        "运行总览/overview: health, active alarm summaries, highest temperature and rise, "
        "positions, "
        "environment, gas pressure, electrical, PD and BMM_RM breaker summaries. "
        "对'设备运行怎么样'等整体状态问题，"
        "只调用本工具并直接回答；仅在用户明确追问告警或测温详情时调用对应工具。",
        {});
    add("get_asset", "电子铭牌及配置/asset: section=nameplate or solution.",
        {std::vector<Property>{String("section", "nameplate")}});
    add("get_thermal",
        "12点温度及温升/thermal: point_id=T01..T12, all, highest, busbar, upper, lower, cable, "
        "same_group. For a history follow-up use get_history(points=same_group), inheriting the "
        "window. section=current explicitly requests current values. deviation_k is relative to "
        "expected_c, NOT threshold_c; use threshold_excess_k for excess above threshold.",
        {std::vector<Property>{String("point_id"), String("section")}});
    add("get_environment", "环境/environment: temperature, humidity, dew point and risk level.",
        {});
    add("get_gas_pressure_status",
        "气压监测/gas pressure: use for gas pressure, P20 compensated pressure, gas temperature, "
        "gas density, or whether gas pressure is normal. Returns absolute bar values and a "
        "software normal status; simulation limits are not alarm thresholds. Opens gas page.",
        {});
    add("get_breaker",
        "BMM_RM断路器/breaker: section=mechanical, coils, status, waveform_summary, events; "
        "mechanical has ms, °/ms and °; coils has mA and action counters; "
        "event_kind=breaker,switch,communication. Demo thresholds are not manufacturer ratings.",
        {std::vector<Property>{String("section", "mechanical"), String("event_kind", "breaker"),
                               String("event_id"),
                               Property("cursor", kPropertyTypeInteger, 0, 0, 1000000),
                               Property("limit", kPropertyTypeInteger, 3, 1, 5)}});
    add("get_pd",
        "局放/partial discharge: phase=A/B/C/all, section=current or prpd_summary; complete "
        "patterns only on phone.",
        {std::vector<Property>{String("phase", "all"), String("section", "current")}});
    add("get_protection",
        "保护及电气/protection electrical: section=current or events. No controls or setting "
        "changes.",
        {std::vector<Property>{String("section", "current"), String("event_id"),
                               Property("cursor", kPropertyTypeInteger, 0, 0, 1000000),
                               Property("limit", kPropertyTypeInteger, 3, 1, 5)}});
    add("get_history",
        "历史/history: module=thermal/environment/electrical/pd/breaker_state/gas; metric uses "
        "schema "
        "names (temperature_c,humidity_pct,amplitude_pc,active_kw,opening_count,gas_pressure_p20). "
        "points=T08,lower,T07,T08,T09 or phase B/ABC for pd. period=24h/7d/30d/3m/6m. Empty "
        "parameters inherit context. Optional aligned UTC epoch strings override period.",
        {std::vector<Property>{String("module"), String("metric"), String("points"),
                               String("period"), String("from_epoch", "", 12),
                               String("to_epoch", "", 12),
                               Property("max_points", kPropertyTypeInteger, 32, 4, 32)}});
    add("get_alarms",
        "告警/alarms: status=active/recovered/all, module filter; section=alarms or maintenance. "
        "Paged evidence and recommendations.",
        {std::vector<Property>{String("section", "alarms"), String("status", "active"),
                               String("module"), String("event_id"),
                               Property("cursor", kPropertyTypeInteger, 0, 0, 1000000),
                               Property("limit", kPropertyTypeInteger, 3, 1, 5)}});
    add("get_report",
        "报告摘要/report summary: period=YYYY-MM,half-year,abnormal. Full HTML/PDF only available "
        "in phase4.",
        {std::vector<Property>{String("period", "half-year")}});
    server.AddTool(
        "self.rma.get_result",
        "获取异步查询/get pending query result. Repeat only while pending; never treat pending as "
        "data.",
        {std::vector<Property>{Property("request_id", kPropertyTypeInteger, 1, INT32_MAX),
                               String("language", "", 16)}},
        [this](const PropertyList& p) -> ToolResult {
            return ReturnValue(
                Result(p["request_id"].value<int>(), p["language"].value<std::string>()));
        });
    server.AddTool(
        "self.rma.show_page",
        "页面及语言/page and language. Specify action explicitly. "
        "action=sync_language when reply or display language needs changing. "
        "action=show_current redisplays the last result without TF I/O. "
        "Business get_* queries already update the LCD; do not query the same page again. "
        "Use action=query only for navigation without an existing query. A pending result is not "
        "an opened page; "
        "wait for self.rma.get_result to return status=ok before confirming navigation. "
        "The LCD returns to standby when the voice session ends. "
        "A successful business query updates LCD; get_asset opens the fixed passport page; "
        "get_report keeps the current page. "
        "display_language=auto/zh-CN/en. action=query submits a summary "
        "for page=overview,thermal,thermal_detail,history,passport,passport_fixed,environment,"
        "breaker,pd,protection,alarms,gas,asset,report. Legacy asset page names open passport. "
        "Passport and legacy asset page names show the confirmed fixed entry. "
        "Never describe the static entry as this query's result. "
        "Additional detail pages: breaker_geometry,breaker_coils,pd_detail,electrical_detail,"
        "alarm_detail,asset_ratings,asset_safety,inventory.",
        {std::vector<Property>{String("page", "overview"), Property("action", kPropertyTypeString),
                               String("language", "", 16), String("display_language")}},
        [this](const PropertyList& p) -> ToolResult {
            auto action = p["action"].value<std::string>();
            auto language = p["language"].value<std::string>();
            if (action == "sync_language" || action == "show_current")
                return ReturnValue(
                    Control("", action, language, p["display_language"].value<std::string>()));
            if (action != "query")
                return ReturnValue(
                    Data::ErrorResult(ErrorRequest(scene_, language_.Reply()), "INVALID_ACTION"));
            std::string page = p["page"].value<std::string>();
            if (page == "asset" || page == "asset_ratings" || page == "asset_safety" ||
                page == "inventory" || page == "passport")
                page = "passport_fixed";
            UiModel navigation;
            Page selected;
            if (page != "report" && page != "passport_fixed" &&
                (!ParsePage(page, selected) || selected == Page::Brand ||
                 selected == Page::Summary)) {
                return ReturnValue(
                    Data::ErrorResult(ErrorRequest(scene_, language_.Reply()), "UNKNOWN_PAGE"));
            }
            Request request;
            request.tool = "get_" + (page == "thermal_detail" ? std::string("thermal") : page);
            if (ParsePage(page, selected)) {
                navigation.Select(selected);
                navigation.point = context_.points.size() == 3 ? context_.points : "T08";
                if (selected == Page::History && !context_.module.empty()) {
                    navigation.history_module = context_.module;
                    navigation.history_metric = context_.metric;
                }
                request = navigation.Query();
                if (selected == Page::History)
                    request.period
                        .clear();  // Voice navigation inherits the current history window.
            }
            request.ui_page = page;
            if (page == "report")
                request.ui_page.clear();
            if (page == "thermal")
                request.point = "all";
            if (page == "thermal_detail")
                request.point = context_.points.size() == 3 ? context_.points : "T08";
            const auto display = p["display_language"].value<std::string>();
            if (!display.empty()) {
                if (!language_.SetDisplay(display))
                    return ReturnValue(Data::ErrorResult(ErrorRequest(scene_, language_.Reply()),
                                                         "INVALID_DISPLAY_LANGUAGE"));
            }
            request.language = language;
            request.tick = -1;
            if (page == "passport" || page == "passport_fixed") {
                Control("", "sync_language", language, display);
                DisplaySnapshot(last_ui_, page, true);
                CJsonUniquePtr displayed(cJSON_Parse(last_ui_.c_str()));
                CJsonUniquePtr response(cJSON_Parse(Ack("ok", 0, language_.Reply()).c_str()));
                UiModel shown;
                shown.Accept(last_ui_, language_.Display());
                const auto availability = shown.PassportUrl().empty()
                                              ? std::string("unavailable")
                                              : Text(Item(displayed.get(), "passport"), "status",
                                                     "available");
                cJSON_AddStringToObject(response.get(), "passport_status", availability.c_str());
                cJSON_AddStringToObject(response.get(), "page", page.c_str());
                return ReturnValue(Encode(response.get()));
            }
            return ReturnValue(Submit(request));
        });
}

}  // namespace rma_demo
