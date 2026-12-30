#include "rma_data.h"

#include "rma_generated/rma_fallback.h"
#include "rma_generated/rma_schema.h"
#include "rma_passport_url.h"
#include "rma_snapshot.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <ctime>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace rma_demo {
namespace {
constexpr size_t kResultLimit = 6144;
constexpr int32_t kMissing = INT32_MIN;

CJsonUniquePtr Object() { return CJsonUniquePtr(cJSON_CreateObject()); }
CJsonUniquePtr Array() { return CJsonUniquePtr(cJSON_CreateArray()); }
CJsonUniquePtr Clone(const cJSON* value) { return CJsonUniquePtr(cJSON_Duplicate(value, true)); }
void ShiftTimes(cJSON* node, int64_t offset) {
    if (!node || !offset)
        return;
    if (cJSON_IsArray(node)) {
        cJSON* child = nullptr;
        cJSON_ArrayForEach (child, node)
            ShiftTimes(child, offset);
        return;
    }
    if (!cJSON_IsObject(node))
        return;
    cJSON* child = nullptr;
    cJSON_ArrayForEach (child, node) {
        const std::string key = child->string ? child->string : "";
        if (cJSON_IsNumber(child) &&
            (key == "timestamp" || key == "as_of" || key == "start" || key == "end" ||
             key == "min_at" || key == "max_at" || key == "recovered_at" ||
             key == "last_observed_at" || key == "cleared_at")) {
            cJSON_SetNumberValue(child, child->valuedouble + offset);
        } else if (key == "trend" && cJSON_IsArray(child)) {
            cJSON* point = nullptr;
            cJSON_ArrayForEach (point, child) {
                auto epoch = cJSON_GetArrayItem(point, 0);
                if (cJSON_IsNumber(epoch))
                    cJSON_SetNumberValue(epoch, epoch->valuedouble + offset);
            }
        } else {
            ShiftTimes(child, offset);
        }
    }
}
void RemoveNameplateApprovalStatus(cJSON* nameplate) {
    auto fields = cJSON_GetObjectItemCaseSensitive(nameplate, "fields");
    cJSON* field = nullptr;
    cJSON_ArrayForEach (field, fields) {
        cJSON_DeleteItemFromObjectCaseSensitive(field, "approval_status");
    }
}
bool Put(cJSON* root, const char* key, CJsonUniquePtr value) {
    if (!root || !value || !cJSON_AddItemToObject(root, key, value.get()))
        return false;
    value.release();
    return true;
}
CJsonUniquePtr Failure(const char* code) {
    auto result = Object();
    if (result)
        cJSON_AddStringToObject(result.get(), "_error", code);
    return result;
}
bool IsTool(const Request& r, const char* name) { return r.tool == name; }
const ModuleDef* Module(const std::string& name) {
    for (const auto& module : kModules)
        if (name == module.name)
            return &module;
    return nullptr;
}
int Field(const ModuleDef& module, const std::string& name) {
    for (size_t i = 0; i < module.count; ++i)
        if (name == module.fields[i].name)
            return static_cast<int>(i);
    return -1;
}
void Number(cJSON* object, const char* key, int32_t value, int scale) {
    if (value == kMissing)
        cJSON_AddNullToObject(object, key);
    else
        cJSON_AddNumberToObject(object, key, static_cast<double>(value) / scale);
}
CJsonUniquePtr Physical(const cJSON* data, const ModuleDef& module) {
    auto values = Object(), units = Object();
    if (!values || !units)
        return {};
    for (size_t i = 0; i < module.count; ++i) {
        auto value = Item(data, module.fields[i].name);
        if (!cJSON_IsNumber(value))
            return {};
        Number(values.get(), module.fields[i].name, static_cast<int32_t>(value->valuedouble),
               module.fields[i].scale);
        cJSON_AddStringToObject(units.get(), module.fields[i].name, module.fields[i].unit);
    }
    Put(values.get(), "units", std::move(units));
    return values;
}
CJsonUniquePtr GasPhysical(const cJSON* data) {
    auto gas = Physical(data, *Module("gas"));
    if (gas) {
        const bool normal = cJSON_IsNumber(Item(gas.get(), "gas_status")) &&
                            Item(gas.get(), "gas_status")->valueint == 1;
        cJSON_DeleteItemFromObjectCaseSensitive(gas.get(), "gas_status");
        cJSON_AddStringToObject(gas.get(), "gas_status", normal ? "normal" : "unavailable");
    }
    return gas;
}
int Point(const std::string& value) {
    if (value.size() != 3 || value[0] != 'T' || value[1] < '0' || value[1] > '1' ||
        value[2] < '0' || value[2] > '9')
        return -1;
    int index = (value[1] - '0') * 10 + value[2] - '0';
    return index >= 1 && index <= 3 ? index - 1 : -1;
}
std::string PointName(int point) {
    if (point < 0 || point > 2)
        return "";
    char name[4] = {'T', static_cast<char>('0' + (point + 1) / 10),
                    static_cast<char>('0' + (point + 1) % 10), 0};
    return name;
}
std::vector<int> Points(const std::string& selector) {
    std::vector<int> result;
    if (selector == "cable")
        return {0, 1, 2};
    if (selector == "all") {
        for (int i = 0; i < 3; ++i)
            result.push_back(i);
        return result;
    }
    size_t offset = 0;
    do {
        size_t end = selector.find(',', offset);
        auto value = selector.substr(offset, end == std::string::npos ? end : end - offset);
        int point = Point(value);
        if (point < 0 || std::find(result.begin(), result.end(), point) != result.end())
            return {};
        result.push_back(point);
        if (end == std::string::npos)
            break;
        offset = end + 1;
    } while (offset < selector.size());
    return selector.empty() || selector.back() == ',' ? std::vector<int>{} : result;
}
std::tm Local(int64_t epoch) {
    std::time_t adjusted = static_cast<std::time_t>(epoch + 8 * 3600);
    std::tm output{};
#ifdef _WIN32
    gmtime_s(&output, &adjusted);
#else
    gmtime_r(&adjusted, &output);
#endif
    return output;
}
int64_t MonthEpoch(int year, int month) {
    year -= month <= 2;
    int era = year / 400;
    unsigned y = static_cast<unsigned>(year - era * 400);
    unsigned day = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5;
    unsigned days = y * 365 + y / 4 - y / 100 + day;
    return (static_cast<int64_t>(era) * 146097 + days - 719468 + 10) * 86400 - 8 * 3600;
}
bool Epoch(const std::string& value, int64_t& result) {
    if (value.empty() || value.size() > 10 ||
        value.find_first_not_of("0123456789") != std::string::npos)
        return false;
    result = 0;
    for (char c : value)
        result = result * 10 + c - '0';
    return result > 0 && result <= 4102444800LL;
}
struct Stats {
    int64_t count = 0, sum = 0, min_at = 0, max_at = 0;
    int32_t min = INT32_MAX, max = INT32_MIN;
    void Add(int32_t value, int64_t time) {
        if (value == kMissing)
            return;
        ++count;
        sum += value;
        if (value < min) {
            min = value;
            min_at = time;
        }
        if (value > max) {
            max = value;
            max_at = time;
        }
    }
    CJsonUniquePtr Json(int scale) const {
        auto value = Object();
        cJSON_AddNumberToObject(value.get(), "valid_count", static_cast<double>(count));
        if (count) {
            Number(value.get(), "min", min, scale);
            Number(value.get(), "max", max, scale);
            cJSON_AddNumberToObject(value.get(), "mean", static_cast<double>(sum) / count / scale);
            cJSON_AddNumberToObject(value.get(), "min_at", static_cast<double>(min_at));
            cJSON_AddNumberToObject(value.get(), "max_at", static_cast<double>(max_at));
        } else {
            for (const char* key : {"min", "max", "mean", "min_at", "max_at"})
                cJSON_AddNullToObject(value.get(), key);
        }
        return value;
    }
};
}  // namespace

Request ResolveThermalFollowup(Request request, const QueryContext& context) {
    if (request.tool != "get_thermal" || request.point != "same_group")
        return request;
    if (context.module != "thermal")
        return request;
    const auto points = Points(context.points);
    if (points.empty())
        return request;
    request.point = "cable";
    if (context.history && request.section != "current") {
        request.tool = "get_history";
        request.module = context.module;
        request.metric = context.metric;
        context.InheritWindow(request.period, request.from_epoch, request.to_epoch);
        request.section.clear();
    }
    return request;
}

Data::Data(const std::string& root, IoHooks hooks)
    : now_epoch_(hooks.now_epoch), package_(root, std::move(hooks)) {}

int64_t Data::ClockOffset() const {
    int64_t now = now_epoch_ ? now_epoch_() : std::time(nullptr);
#ifdef ESP_PLATFORM
    // OTA currently writes server time plus the local UTC offset into the system clock.
    if (!now_epoch_)
        now -= 8 * 3600;
#endif
    if (now < 1700000000 || now < package_.Config().end)
        return 0;
    return now / 900 * 900 - package_.Config().end;
}

std::string Data::ErrorResult(const Request& r, const std::string& code) {
    auto result = Object();
    cJSON_AddNumberToObject(result.get(), "schema_version", 1);
    cJSON_AddBoolToObject(result.get(), "demo", true);
    cJSON_AddStringToObject(result.get(), "device_id", "RM AirSet-AH01");
    cJSON_AddStringToObject(result.get(), "scene_id", r.scene.c_str());
    cJSON_AddNullToObject(result.get(), "dataset_version");
    cJSON_AddNullToObject(result.get(), "as_of");
    cJSON_AddNumberToObject(result.get(), "snapshot_id", r.tick);
    cJSON_AddStringToObject(result.get(), "source", "UNAVAILABLE");
    cJSON_AddStringToObject(result.get(), "language", r.language == "en" ? "en" : "zh-CN");
    cJSON_AddStringToObject(result.get(), "status", "error");
    cJSON_AddStringToObject(result.get(), "error", code.c_str());
    cJSON_AddStringToObject(
        result.get(), "message",
        r.language == "en" ? "Query unavailable or invalid. Do not invent values; use the "
                             "error code to clarify or retry."
                           : "查询不可用或参数无效；请根据错误码澄清或重试，不得编造数值。");
    return Encode(result.get());
}

CJsonUniquePtr Data::Envelope(const Request& r, const cJSON* baseline) {
    auto result = Object();
    cJSON_AddNumberToObject(result.get(), "schema_version", 1);
    cJSON_AddBoolToObject(result.get(), "demo", true);
    cJSON_AddStringToObject(result.get(), "device_id", "RM AirSet-AH01");
    cJSON_AddStringToObject(result.get(), "dataset_version", package_.Config().version.c_str());
    cJSON_AddStringToObject(result.get(), "scene_id", r.scene.c_str());
    cJSON_AddStringToObject(result.get(), "language", r.language.c_str());
    cJSON_AddNumberToObject(result.get(), "snapshot_id", r.tick);
    cJSON_AddNumberToObject(result.get(), "as_of",
                            baseline ? Item(baseline, "as_of")->valuedouble
                                     : package_.Config().end - 900 + r.tick * 30);
    cJSON_AddStringToObject(result.get(), "source", "TF_VERSION_PACKAGE");
    cJSON_AddStringToObject(result.get(), "status", "ok");
    return result;
}

CJsonUniquePtr Data::Baseline(const Request& r) {
    auto baseline = package_.Json("scenarios/" + r.scene + "/baseline.json");
    int64_t epoch = 0;
    if (!baseline || Text(baseline.get(), "scene_id") != r.scene ||
        Text(baseline.get(), "dataset_version") != package_.Config().version ||
        Text(baseline.get(), "device_id") != "RM AirSet-AH01" ||
        !cJSON_IsTrue(Item(baseline.get(), "demo")) ||
        !Integer(Item(baseline.get(), "as_of"), package_.Config().end - 900,
                 package_.Config().end - 900, epoch)) {
        package_.ReadFailure("INVALID_BASELINE");
        return {};
    }
    auto data = Item(baseline.get(), "data");
    for (const auto& module : kModules) {
        auto object = Item(data, module.name);
        if (!cJSON_IsObject(object) ||
            cJSON_GetArraySize(object) != static_cast<int>(module.count)) {
            package_.Invalidate("INVALID_BASELINE");
            return {};
        }
        for (size_t i = 0; i < module.count; ++i) {
            int64_t value = 0;
            auto item = Item(object, module.fields[i].name);
            if (!Integer(item, INT32_MIN, INT32_MAX, value) ||
                (value != kMissing &&
                 (value < module.fields[i].low || value > module.fields[i].high))) {
                package_.Invalidate("INVALID_BASELINE");
                return {};
            }
        }
    }
    auto thermal = Item(data, "thermal");
    for (int point = 0; point < 3; ++point) {
        int32_t fields[10];
        for (int i = 0; i < 10; ++i)
            fields[i] =
                static_cast<int32_t>(Item(thermal, k_thermal[point * 10 + i].name)->valuedouble);
        if (fields[0] != kMissing && fields[1] != kMissing && fields[2] != kMissing &&
            fields[0] - fields[1] != fields[2]) {
            package_.Invalidate("INVALID_THERMAL_RELATION");
            return {};
        }
        if (fields[0] != kMissing && fields[3] != kMissing && fields[5] != kMissing &&
            fields[0] - fields[3] != fields[5]) {
            package_.Invalidate("INVALID_THERMAL_RELATION");
            return {};
        }
        if (fields[9] == 0 && fields[0] != kMissing) {
            package_.Invalidate("OFFLINE_VALUE_MUST_BE_MISSING");
            return {};
        }
    }
    std::array<int32_t, 30> values;
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = static_cast<int32_t>(Item(thermal, k_thermal[i].name)->valuedouble);
    if (!ApplyThermalTick(values.data(), values.size(), package_.Config().seed, r.tick))
        return {};
    for (size_t i = 0; i < values.size(); ++i)
        cJSON_SetNumberValue(const_cast<cJSON*>(Item(thermal, k_thermal[i].name)), values[i]);
    if (r.tick != 0) {
        auto environment = Item(data, "environment");
        const int32_t temperature_delta =
            static_cast<int32_t>((r.tick * 5U + package_.Config().seed) % 17U) - 8;
        const int32_t humidity_delta =
            static_cast<int32_t>((r.tick * 11U + package_.Config().seed) % 17U) - 8;
        const int32_t dew_delta =
            humidity_delta >= 0 ? humidity_delta / 3 : (humidity_delta - 2) / 3;
        for (const auto& change : {std::pair{"ambient_c", temperature_delta},
                                   std::pair{"humidity_pct", humidity_delta},
                                   std::pair{"dew_point_c", temperature_delta + dew_delta},
                                   std::pair{"dew_margin_k", -dew_delta}}) {
            auto field = const_cast<cJSON*>(Item(environment, change.first));
            cJSON_SetNumberValue(field, field->valuedouble + change.second);
        }
        auto pd = Item(data, "pd");
        for (int index = 0; index < 3; ++index) {
            const std::string prefix(1, "ABC"[index]);
            auto mean = const_cast<cJSON*>(Item(pd, (prefix + ".mean_24h_pc").c_str()));
            if (mean->valuedouble != kMissing) {
                const uint32_t range = index == 2 && mean->valuedouble > 2000 ? 501 : 201;
                const int32_t delta =
                    static_cast<int32_t>(
                        (r.tick * 7U + (index + 1) * 13U + package_.Config().seed) % range) -
                    100;
                cJSON_SetNumberValue(mean, mean->valuedouble + delta);
            }
            auto amplitude = const_cast<cJSON*>(Item(pd, (prefix + ".amplitude_pc").c_str()));
            auto noise = const_cast<cJSON*>(Item(pd, (prefix + ".noise_pc").c_str()));
            auto repetition = const_cast<cJSON*>(Item(pd, (prefix + ".repetition_hz").c_str()));
            if (amplitude->valuedouble != kMissing) {
                const int32_t delta =
                    static_cast<int32_t>(
                        (r.tick * 7U + (index + 1) * 13U + package_.Config().seed) % 17U) -
                    8;
                cJSON_SetNumberValue(amplitude, amplitude->valuedouble + delta);
                if (repetition->valuedouble != kMissing)
                    cJSON_SetNumberValue(repetition, 100 + amplitude->valueint / 4);
            }
            if (noise->valuedouble != kMissing) {
                const int32_t delta =
                    static_cast<int32_t>((r.tick * 5U + (index + 1) * 3U + package_.Config().seed) %
                                         7U) -
                    3;
                cJSON_SetNumberValue(noise, noise->valuedouble + delta);
            }
        }
        auto gas = Item(data, "gas");
        const int32_t temperature =
            2800 + static_cast<int32_t>((r.tick * 7U + package_.Config().seed) % 301U) - 150;
        const int32_t p20 =
            1400 + static_cast<int32_t>((r.tick * 3U + package_.Config().seed) % 21U) - 10;
        const int32_t pressure =
            static_cast<int32_t>(std::lround(p20 * (273.15 + temperature / 100.0) / 293.15));
        const int32_t density =
            static_cast<int32_t>(std::lround((p20 / 1000.0) * 100000 / (287.05 * 293.15) * 100));
        for (const auto& change :
             {std::pair{"gas_temperature", temperature}, std::pair{"gas_pressure", pressure},
              std::pair{"gas_pressure_p20", p20}, std::pair{"gas_density", density}})
            cJSON_SetNumberValue(const_cast<cJSON*>(Item(gas, change.first)), change.second);
    }
    cJSON_SetNumberValue(const_cast<cJSON*>(Item(baseline.get(), "as_of")),
                         static_cast<double>(epoch + r.tick * 30));
    return baseline;
}

void Data::EntryLink(cJSON* result, const Request& r) {
    const auto& url = package_.Config().web_base_url;
    auto link = Object();
    cJSON_AddStringToObject(link.get(), "status",
                            url.empty() || url == kPassportEntryUrl ? "static_entry"
                                                                      : "configured_not_verified");
    if (url.empty() || url == kPassportEntryUrl) {
        cJSON_AddStringToObject(link.get(), "url", kPassportEntryUrl);
    } else {
        std::string full = url + (url.back() == '/' ? "" : "/") +
                           "?v=" + package_.Config().version + "&s=" + r.scene +
                           "&k=" + std::to_string(r.tick) + "&lang=" + r.language;
        cJSON_AddStringToObject(link.get(), "url", full.c_str());
    }
    Put(result, "passport", std::move(link));
}

CJsonUniquePtr Data::Current(const Request& r, const cJSON* baseline) {
    const auto data = Item(baseline, "data");
    if (IsTool(r, "get_overview")) {
        auto result = Object();
        for (const char* key : {"positions", "health"})
            Put(result.get(), key, Clone(Item(baseline, key)));
        const auto alarm_ids = Item(baseline, "active_alarm_ids");
        const int event_count = cJSON_GetArraySize(alarm_ids);
        int alarm_count = 0, warning_count = 0;
        auto summaries = Array();
        if (event_count > 0) {
            Request alarm_request = r;
            alarm_request.status = "active";
            alarm_request.event_id.clear();
            alarm_request.cursor = 0;
            alarm_request.limit = 5;
            auto alarms = Events(alarm_request, "alarm");
            if (!alarms || !Text(alarms.get(), "_error").empty())
                return Failure("EVENT_READ_ERROR");
            for (auto event = Item(alarms.get(), "events")->child; event; event = event->next) {
                bool current = false;
                for (auto id = alarm_ids->child; id; id = id->next)
                    current |= cJSON_IsString(id) && Text(event, "id") == id->valuestring;
                if (!current)
                    continue;
                auto summary = Object();
                auto alarm_data = Item(event, "data");
                if (Text(alarm_data, "severity") == "warning")
                    ++warning_count;
                else
                    ++alarm_count;
                for (const char* key :
                     {"module", "point_id", "field", "severity", "value", "threshold", "unit"})
                    Put(summary.get(), key, Clone(Item(alarm_data, key)));
                cJSON_AddItemToArray(summaries.get(), summary.release());
            }
        }
        Put(result.get(), "active_alarms", std::move(summaries));
        cJSON_AddNumberToObject(result.get(), "active_alarm_count", alarm_count);
        cJSON_AddNumberToObject(result.get(), "active_warning_count", warning_count);
        Put(result.get(), "operating_status", Clone(Item(Item(baseline, "health"), "status")));
        auto thermal = Item(data, "thermal");
        int hottest = -1, highest_rise = -1;
        for (int i = 0; i < 3; ++i) {
            auto temperature = Item(thermal, (PointName(i) + ".temperature_c").c_str());
            auto rise = Item(thermal, (PointName(i) + ".rise_k").c_str());
            auto online = Item(thermal, (PointName(i) + ".online").c_str());
            if (!cJSON_IsNumber(online) || online->valuedouble != 1)
                continue;
            if (cJSON_IsNumber(temperature) && temperature->valuedouble != kMissing &&
                (hottest < 0 || temperature->valuedouble >
                    Item(thermal, (PointName(hottest) + ".temperature_c").c_str())->valuedouble))
                hottest = i;
            if (cJSON_IsNumber(rise) && rise->valuedouble != kMissing &&
                (highest_rise < 0 || rise->valuedouble >
                    Item(thermal, (PointName(highest_rise) + ".rise_k").c_str())->valuedouble))
                highest_rise = i;
        }
        if (hottest >= 0) {
            cJSON_AddStringToObject(result.get(), "highest_point_id", PointName(hottest).c_str());
            Number(result.get(), "highest_temperature_c",
                   static_cast<int32_t>(Item(thermal, (PointName(hottest) + ".temperature_c").c_str())->valuedouble), 10);
            auto threshold = Item(thermal, (PointName(hottest) + ".threshold_c").c_str());
            if (cJSON_IsNumber(threshold) && threshold->valuedouble != kMissing)
                Number(result.get(), "highest_threshold_c",
                       static_cast<int32_t>(threshold->valuedouble), 10);
        }
        if (highest_rise >= 0) {
            Number(result.get(), "highest_rise_k",
                   static_cast<int32_t>(Item(thermal, (PointName(highest_rise) + ".rise_k").c_str())->valuedouble), 10);
            auto threshold = Item(thermal, (PointName(highest_rise) + ".threshold_c").c_str());
            auto temperature = Item(thermal, (PointName(highest_rise) + ".temperature_c").c_str());
            if (cJSON_IsNumber(threshold) && threshold->valuedouble != kMissing)
                Number(result.get(), "highest_rise_threshold_c",
                       static_cast<int32_t>(threshold->valuedouble), 10);
            if (cJSON_IsNumber(temperature) && temperature->valuedouble != kMissing)
                Number(result.get(), "highest_rise_temperature_c",
                       static_cast<int32_t>(temperature->valuedouble), 10);
        }
        for (const char* module : {"environment", "electrical", "pd", "breaker_state"})
            if (auto definition = Module(module))
                Put(result.get(), module, Physical(Item(data, module), *definition));
        cJSON_AddNumberToObject(const_cast<cJSON*>(Item(result.get(), "pd")),
                                "mean_warning_threshold_pc", 200);
        Put(result.get(), "gas", GasPhysical(Item(data, "gas")));
        cJSON_AddBoolToObject(result.get(), "history_available", true);
        if (r.ui_page == "passport_fixed")
            Put(result.get(), "nameplate", package_.Json("config/device_info.json", 8192));
        return result;
    }
    if (IsTool(r, "get_asset")) {
        if (r.section.empty() || r.section == "nameplate") {
            auto nameplate = package_.Json("config/device_info.json", 8192);
            RemoveNameplateApprovalStatus(nameplate.get());
            return nameplate;
        }
        if (r.section == "solution") {
            auto inventory = package_.Json("config/inventory.json", 8192);
            if (inventory) {
                auto nameplate = package_.Json("config/device_info.json", 8192);
                RemoveNameplateApprovalStatus(nameplate.get());
                Put(inventory.get(), "nameplate", std::move(nameplate));
            }
            return inventory;
        }
        return Failure("INVALID_SECTION");
    }
    if (IsTool(r, "get_gas_pressure_status"))
        return GasPhysical(Item(data, "gas"));
    if (IsTool(r, "get_thermal")) {
        auto thermal = Item(data, "thermal");
        std::string selector = r.point.empty() ? "all" : r.point;
        int hottest = -1;
        for (int i = 0; i < 3; ++i) {
            auto temperature = Item(thermal, (PointName(i) + ".temperature_c").c_str());
            if (temperature->valuedouble != kMissing &&
                (hottest < 0 ||
                 temperature->valuedouble >
                     Item(thermal, (PointName(hottest) + ".temperature_c").c_str())->valuedouble))
                hottest = i;
        }
        if (selector == "highest" && hottest < 0)
            return Failure("NO_VALID_POINTS");
        auto selected = selector == "highest" ? std::vector<int>{hottest} : Points(selector);
        if (selected.empty())
            return Failure("UNKNOWN_POINT");
        auto result = Object(), points = Array(), units = Object();
        for (int point : selected) {
            auto entry = Object();
            cJSON_AddStringToObject(entry.get(), "point_id", PointName(point).c_str());
            char phase[2] = {"ABC"[point % 3], 0};
            cJSON_AddStringToObject(entry.get(), "phase", phase);
            const std::string location_zh = std::string(phase) + "相电缆头";
            const std::string location_en = std::string("Phase ") + phase + " cable termination";
            cJSON_AddStringToObject(entry.get(), "location_zh", location_zh.c_str());
            cJSON_AddStringToObject(entry.get(), "location_en", location_en.c_str());
            for (int field = 0; field < 10; ++field) {
                if (selected.size() > 3 && field != 0 && field != 2 && field != 4 && field != 9)
                    continue;
                const auto& def = k_thermal[point * 10 + field];
                const char* name = std::strchr(def.name, '.') + 1;
                Number(entry.get(), name,
                       static_cast<int32_t>(Item(thermal, def.name)->valuedouble), def.scale);
                if (!Item(units.get(), name))
                    cJSON_AddStringToObject(units.get(), name, def.unit);
            }
            auto temperature = Item(entry.get(), "temperature_c");
            auto threshold = Item(entry.get(), "threshold_c");
            auto rise = Item(entry.get(), "rise_k");
            auto ambient = Item(entry.get(), "ambient_c");
            if (cJSON_IsNumber(threshold) && cJSON_IsNumber(ambient))
                cJSON_AddNumberToObject(entry.get(), "rise_threshold_k",
                                        threshold->valuedouble - ambient->valuedouble);
            const bool high =
                (cJSON_IsNumber(temperature) && cJSON_IsNumber(threshold) &&
                 temperature->valuedouble > threshold->valuedouble) ||
                (cJSON_IsNumber(rise) && cJSON_IsNumber(ambient) && cJSON_IsNumber(threshold) &&
                 rise->valuedouble > threshold->valuedouble - ambient->valuedouble);
            cJSON_AddStringToObject(entry.get(), "status", high ? "alarm" : "normal");
            if (cJSON_IsNumber(temperature) && cJSON_IsNumber(threshold))
                cJSON_AddNumberToObject(
                    entry.get(), "threshold_excess_k",
                    std::max(0.0, temperature->valuedouble - threshold->valuedouble));
            else
                cJSON_AddNullToObject(entry.get(), "threshold_excess_k");
            cJSON_AddItemToArray(points.get(), entry.release());
        }
        if (hottest >= 0)
            cJSON_AddStringToObject(result.get(), "highest_point_id", PointName(hottest).c_str());
        else
            cJSON_AddNullToObject(result.get(), "highest_point_id");
        Put(result.get(), "points", std::move(points));
        cJSON_AddStringToObject(units.get(), "threshold_excess_k", "K");
        cJSON_AddStringToObject(units.get(), "rise_threshold_k", "K");
        cJSON_AddStringToObject(result.get(), "deviation_definition",
                                "deviation_k=temperature_c-expected_c; "
                                "threshold_excess_k=max(0,temperature_c-threshold_c)");
        Put(result.get(), "units", std::move(units));
        return result;
    }
    if (IsTool(r, "get_environment"))
        return Physical(Item(data, "environment"), *Module("environment"));
    if (IsTool(r, "get_protection")) {
        if (!r.section.empty() && r.section != "current")
            return Failure("INVALID_SECTION");
        auto result = Physical(Item(data, "electrical"), *Module("electrical"));
        Put(result.get(), "configured_functions",
            CJsonUniquePtr(cJSON_Parse(kProtectionFunctionsJson)));
        cJSON_AddBoolToObject(result.get(), "read_only", true);
        return result;
    }
    if (IsTool(r, "get_breaker")) {
        if (r.section.empty() || r.section == "mechanical") {
            if (!r.event_id.empty()) {
                auto events = Events(r, "breaker");
                if (!events || !Text(events.get(), "_error").empty())
                    return events;
                auto action = cJSON_GetArrayItem(Item(events.get(), "events"), 0);
                if (!action)
                    return Failure("EVENT_NOT_FOUND");
                auto result = Clone(Item(Item(action, "data"), "mechanical"));
                Put(result.get(), "bmm_rm", Clone(Item(Item(action, "data"), "bmm_rm")));
                cJSON_AddStringToObject(result.get(), "event_id", Text(action, "id").c_str());
                return result;
            }
            auto result = Clone(Item(baseline, "mechanical"));
            Put(result.get(), "bmm_rm", Clone(Item(baseline, "bmm_rm")));
            cJSON_AddStringToObject(result.get(), "event_id",
                                    Text(baseline, "last_breaker_event_id").c_str());
            return result;
        }
        if (r.section == "coils")
            return Clone(Item(baseline, "bmm_rm"));
        if (r.section == "status") {
            auto status = Clone(Item(baseline, "positions"));
            Put(status.get(), "bmm_rm", Clone(Item(baseline, "bmm_rm")));
            return status;
        }
        if (r.section != "waveform_summary")
            return Failure("INVALID_SECTION");
    }
    if (IsTool(r, "get_pd") && !r.point.empty() && r.point != "all" && r.point != "A" &&
        r.point != "B" && r.point != "C")
        return Failure("INVALID_PHASE");
    if (IsTool(r, "get_pd") && r.section != "prpd_summary") {
        if (!r.section.empty() && r.section != "current")
            return Failure("INVALID_SECTION");
        auto values = Physical(Item(data, "pd"), *Module("pd"));
        cJSON_AddNumberToObject(values.get(), "mean_warning_threshold_pc", 200);
        for (char phase : std::string("ABC")) {
            const std::string prefix(1, phase);
            auto mean = Item(values.get(), (prefix + ".mean_24h_pc").c_str());
            cJSON_AddStringToObject(values.get(), (prefix + ".mean_status").c_str(),
                                    !cJSON_IsNumber(mean)     ? "unavailable"
                                    : mean->valuedouble > 200 ? "warning"
                                                              : "normal");
        }
        if (!r.point.empty() && r.point != "all") {
            if (r.point != "A" && r.point != "B" && r.point != "C")
                return Failure("INVALID_PHASE");
            for (char phase : std::string("ABC")) {
                if (phase == r.point[0])
                    continue;
                cJSON_DeleteItemFromObjectCaseSensitive(
                    values.get(), (std::string(1, phase) + ".mean_status").c_str());
                for (const char* suffix : {"amplitude_pc", "noise_pc", "repetition_hz",
                                           "mean_24h_pc", "peak_24h_pc", "type"}) {
                    std::string key = std::string(1, phase) + "." + suffix;
                    cJSON_DeleteItemFromObjectCaseSensitive(values.get(), key.c_str());
                    cJSON_DeleteItemFromObjectCaseSensitive(
                        const_cast<cJSON*>(Item(values.get(), "units")), key.c_str());
                }
            }
        }
        return values;
    }
    std::string waveform_id;
    if (IsTool(r, "get_breaker") && !r.event_id.empty()) {
        auto events = Events(r, "breaker");
        if (!events || !Text(events.get(), "_error").empty())
            return events;
        auto action = cJSON_GetArrayItem(Item(events.get(), "events"), 0);
        waveform_id = Text(Item(action, "data"), "waveform_id");
    }
    auto index = package_.Json("scenarios/" + r.scene + "/media_index.json", 8192);
    if (!index)
        return {};
    auto result = Array();
    const char* kind = IsTool(r, "get_pd") ? "prpd" : "waveform";
    for (const cJSON* item = index->child; item; item = item->next) {
        if (Text(item, "kind") == kind &&
            (waveform_id.empty() || Text(item, "id") == waveform_id) &&
            (r.point.empty() || r.point == "all" || Text(item, "phase") == r.point ||
             std::strcmp(kind, "waveform") == 0)) {
            cJSON_AddItemToArray(result.get(), cJSON_Duplicate(item, true));
            if (cJSON_GetArraySize(result.get()) >= 3)
                break;
        }
    }
    return result;
}

CJsonUniquePtr Data::History(const Request& r, int64_t offset) {
    const auto& config = package_.Config();
    const auto* module = Module(r.module.empty() ? "thermal" : r.module);
    if (!module || r.max_points < 4 || r.max_points > 32)
        return Failure("INVALID_HISTORY_PARAMETERS");
    std::string metric = r.metric.empty()
                             ? (std::strcmp(module->name, "thermal") == 0       ? "temperature_c"
                                : std::strcmp(module->name, "environment") == 0 ? "humidity_pct"
                                : std::strcmp(module->name, "pd") == 0          ? "mean_24h_pc"
                                : std::strcmp(module->name, "electrical") == 0  ? "active_kw"
                                : std::strcmp(module->name, "gas") == 0         ? "gas_pressure_p20"
                                                                                : "opening_count")
                             : r.metric;
    std::vector<std::string> names;
    if (std::strcmp(module->name, "thermal") == 0) {
        auto points = Points(r.point.empty() ? "T03" : r.point);
        if (points.empty() || points.size() > 3)
            return Failure("HISTORY_REQUIRES_ONE_TO_THREE_POINTS");
        for (int point : points)
            names.push_back(PointName(point) + "." + metric);
    } else if (std::strcmp(module->name, "pd") == 0) {
        std::string phases = r.point.empty() ? "C" : r.point == "all" ? "ABC" : r.point;
        if (phases.empty() || phases.size() > 3 ||
            phases.find_first_not_of("ABC") != std::string::npos)
            return Failure("INVALID_PHASE");
        for (char phase : phases)
            names.push_back(std::string(1, phase) + "." + metric);
    } else
        names.push_back(metric);
    std::vector<int> indexes;
    std::set<std::string> unique(names.begin(), names.end());
    if (unique.size() != names.size())
        return Failure("DUPLICATE_METRIC");
    for (const auto& name : names) {
        int field = Field(*module, name);
        if (field < 0)
            return Failure("UNKNOWN_METRIC");
        indexes.push_back(field);
    }
    int64_t from = config.start, to = config.end;
    if (!r.from_epoch.empty() || !r.to_epoch.empty()) {
        if (!Epoch(r.from_epoch, from) || !Epoch(r.to_epoch, to))
            return Failure("INVALID_WINDOW");
        from -= offset;
        to -= offset;
    } else {
        std::string period = r.period.empty() ? "6m" : r.period;
        if (period == "24h")
            from = to - 86400;
        else if (period == "7d")
            from = to - 7 * 86400;
        else if (period == "30d")
            from = to - 30 * 86400;
        else if (period == "3m") {
            auto date = Local(to);
            int month = date.tm_mon + 1 - 3, year = date.tm_year + 1900;
            if (month <= 0) {
                month += 12;
                --year;
            }
            from = MonthEpoch(year, month);
        } else if (period != "6m")
            return Failure("INVALID_PERIOD");
    }
    if (from < config.start || to > config.end || from >= to || from % 900 || to % 900)
        return Failure("INVALID_WINDOW");
    int buckets = r.max_points / 2;
    std::array<Stats, 3> total{};
    std::array<std::array<Stats, 16>, 3> segments{};
    // Decode the same stream used for SHA-256, rather than reading each file twice.
    std::array<unsigned char, 480> record{};
    const size_t record_bytes = module->count * 4;
    auto date = Local(config.start);
    int year = date.tm_year + 1900, month = date.tm_mon + 1;
    for (int part = 0; part < 6; ++part) {
        int64_t month_start = MonthEpoch(year, month);
        int next_year = year + (month == 12), next_month = month == 12 ? 1 : month + 1;
        int64_t month_end = MonthEpoch(next_year, next_month);
        if (month_end > from && month_start < to) {
            char month_name[32];
            std::snprintf(month_name, sizeof(month_name), "%04d-%02d", year, month);
            std::string relative =
                "scenarios/" + r.scene + "/history/" + module->name + "-" + month_name + ".bin";
            unsigned char header[32]{};
            int64_t first = month_start + (module->interval == 86400 ? 85500 : 0);
            uint32_t count = static_cast<uint32_t>((month_end - month_start) / module->interval);
            auto info = package_.Find(relative);
            if (!info || info->rows != count ||
                info->bytes != 32 + uint64_t(count) * record_bytes) {
                package_.Invalidate("INVALID_BIN_HEADER");
                return {};
            }
            size_t header_bytes = 0, partial = 0;
            uint32_t row = 0;
            const bool scanned = package_.Scan(relative, [&](const unsigned char* chunk,
                                                             size_t bytes) {
                if (header_bytes < sizeof(header)) {
                    const size_t take = std::min(bytes, sizeof(header) - header_bytes);
                    std::memcpy(header + header_bytes, chunk, take);
                    header_bytes += take;
                    chunk += take;
                    bytes -= take;
                    if (header_bytes < sizeof(header))
                        return true;
                    if (std::memcmp(header, "RMABIN1\0", 8) || header[8] != 1 || header[9] != 0 ||
                        (header[10] | (unsigned(header[11]) << 8)) != module->count ||
                        ReadU32(header + 12) != record_bytes || ReadI64(header + 16) != first ||
                        ReadU32(header + 24) != module->interval || ReadU32(header + 28) != count) {
                        package_.Invalidate("INVALID_BIN_HEADER");
                        return false;
                    }
                }
                while (bytes) {
                    const size_t take = std::min(bytes, record_bytes - partial);
                    std::memcpy(record.data() + partial, chunk, take);
                    partial += take;
                    chunk += take;
                    bytes -= take;
                    if (partial < record_bytes)
                        continue;
                    partial = 0;
                    if (row >= count) {
                        package_.Invalidate("HISTORY_READ_ERROR");
                        return false;
                    }
                    int64_t timestamp = first + row * module->interval;
                    ++row;
                    if (timestamp < from || timestamp >= to)
                        continue;
                    int bucket = static_cast<int>((timestamp - from) * buckets / (to - from));
                    for (size_t series = 0; series < indexes.size(); ++series) {
                        uint32_t raw = ReadU32(record.data() + indexes[series] * 4);
                        int32_t value;
                        std::memcpy(&value, &raw, 4);
                        const auto& field = module->fields[indexes[series]];
                        if (value != kMissing && (value < field.low || value > field.high)) {
                            package_.Invalidate("INVALID_HISTORY_VALUE");
                            return false;
                        }
                        total[series].Add(value, timestamp);
                        segments[series][bucket].Add(value, timestamp);
                    }
                }
                return true;
            });
            if (!scanned)
                return {};
            if (header_bytes != sizeof(header) || partial || row != count) {
                package_.Invalidate("HISTORY_READ_ERROR");
                return {};
            }
        }
        year = next_year;
        month = next_month;
    }
    auto result = Object(), series_list = Array();
    cJSON_AddNumberToObject(result.get(), "start", static_cast<double>(from));
    cJSON_AddNumberToObject(result.get(), "end", static_cast<double>(to));
    cJSON_AddNumberToObject(result.get(), "source_sampling_seconds", module->interval);
    cJSON_AddNumberToObject(result.get(), "bucket_seconds",
                            static_cast<double>(to - from) / buckets);
    cJSON_AddStringToObject(result.get(), "returned_granularity",
                            "bucket_min_max_preserving_peaks");
    for (size_t i = 0; i < names.size(); ++i) {
        const auto& field = module->fields[indexes[i]];
        auto series = total[i].Json(field.scale), trend = Array();
        cJSON_AddStringToObject(series.get(), "metric", names[i].c_str());
        cJSON_AddStringToObject(series.get(), "unit", field.unit);
        for (int bucket = 0; bucket < buckets; ++bucket) {
            auto& stats = segments[i][bucket];
            if (!stats.count)
                continue;
            std::pair<int64_t, int32_t> extrema[] = {{stats.min_at, stats.min},
                                                     {stats.max_at, stats.max}};
            if (extrema[1].first < extrema[0].first)
                std::swap(extrema[0], extrema[1]);
            for (int p = 0; p < 2; ++p) {
                if (p && extrema[0].first == extrema[1].first)
                    continue;
                double point[] = {static_cast<double>(extrema[p].first),
                                  static_cast<double>(extrema[p].second) / field.scale};
                cJSON_AddItemToArray(trend.get(), cJSON_CreateDoubleArray(point, 2));
            }
        }
        Put(series.get(), "trend", std::move(trend));
        cJSON_AddItemToArray(series_list.get(), series.release());
    }
    Put(result.get(), "series", std::move(series_list));
    return result;
}

CJsonUniquePtr Data::Events(const Request& r, const std::string& kind) {
    if (kind != "breaker" && kind != "protection" && kind != "switch" &&
        kind != "alarm" && kind != "maintenance" && kind != "communication")
        return Failure("INVALID_EVENT_KIND");
    if (r.cursor < 0 || r.limit < 1 || r.limit > 5)
        return Failure("INVALID_PAGINATION");
    if (kind == "alarm" && !r.status.empty() && r.status != "active" && r.status != "recovered" &&
        r.status != "all")
        return Failure("INVALID_ALARM_STATUS");
    if (kind == "alarm" && !r.module.empty() && r.module != "breaker" && !Module(r.module))
        return Failure("UNKNOWN_MODULE");
    std::string relative = "scenarios/" + r.scene + "/events/" + kind + ".jsonl";
    if (!package_.Check(relative))
        return {};
    auto result = Object(), items = Array();
    int cursor = 0, next = -1;
    std::vector<CJsonUniquePtr> ordered_alarms;
    std::vector<CJsonUniquePtr> recent_breaker;
    const bool recent_operations = kind == "breaker" && r.ui_page == "alarms";
    {
        JsonStream stream(package_.Path(relative), package_.Hooks());
        while (!stream.Finish()) {
            auto value = stream.Value(8192);
            int64_t time = 0;
            if (!value ||
                !Integer(Item(value.get(), "timestamp"), package_.Config().start,
                         package_.Config().end - 1, time) ||
                Text(value.get(), "scene_id") != r.scene || Text(value.get(), "kind") != kind) {
                package_.ReadFailure("INVALID_EVENT");
                return {};
            }
            int current = cursor++;
            auto data = Item(value.get(), "data");
            if ((kind != "alarm" && current < r.cursor) ||
                (!r.event_id.empty() && Text(value.get(), "id") != r.event_id) ||
                (kind == "alarm" && !r.status.empty() && r.status != "all" &&
                 Text(data, "status") != r.status) ||
                (kind == "alarm" && !r.module.empty() && Text(data, "module") != r.module))
                continue;
            if (kind == "alarm") {
                if (ordered_alarms.size() >= 64)
                    return Failure("EVENT_SORT_LIMIT");
                ordered_alarms.push_back(std::move(value));
                continue;
            }
            if (recent_operations) {
                recent_breaker.push_back(std::move(value));
                if (recent_breaker.size() > static_cast<size_t>(r.limit))
                    recent_breaker.erase(recent_breaker.begin());
                continue;
            }
            if (cJSON_GetArraySize(items.get()) >= r.limit) {
                next = current;
                break;
            }
            cJSON_AddItemToArray(items.get(), value.release());
        }
        if (!stream.Good()) {
            package_.ReadFailure("EVENT_READ_ERROR");
            return {};
        }
    }
    if (recent_operations)
        for (auto it = recent_breaker.rbegin(); it != recent_breaker.rend(); ++it)
            cJSON_AddItemToArray(items.get(), it->release());
    if (kind == "alarm") {
        std::sort(ordered_alarms.begin(), ordered_alarms.end(),
                  [](const CJsonUniquePtr& left, const CJsonUniquePtr& right) {
                      const auto ldata = Item(left.get(), "data"), rdata = Item(right.get(), "data");
                      const bool lactive = Text(ldata, "status") == "active";
                      const bool ractive = Text(rdata, "status") == "active";
                      if (lactive != ractive)
                          return lactive;
                      return Item(left.get(), "timestamp")->valuedouble >
                             Item(right.get(), "timestamp")->valuedouble;
                  });
        const size_t first = std::min(static_cast<size_t>(r.cursor), ordered_alarms.size());
        const size_t end = std::min(first + static_cast<size_t>(r.limit), ordered_alarms.size());
        for (size_t i = first; i < end; ++i) {
            auto value = std::move(ordered_alarms[i]);
            auto data = Item(value.get(), "data");
            int64_t scale = 0;
            if (!Integer(Item(data, "scale"), 1, 1000, scale) ||
                !cJSON_IsNumber(Item(data, "value")) ||
                !cJSON_IsNumber(Item(data, "threshold"))) {
                package_.Invalidate("INVALID_EVENT");
                return {};
            }
            cJSON_SetNumberValue(const_cast<cJSON*>(Item(data, "value")),
                                 Item(data, "value")->valuedouble / scale);
            cJSON_SetNumberValue(const_cast<cJSON*>(Item(data, "threshold")),
                                 Item(data, "threshold")->valuedouble / scale);
            cJSON_SetNumberValue(const_cast<cJSON*>(Item(data, "scale")), 1);
            std::string module = Text(data, "module"), field = Text(data, "field");
            const ModuleDef* def = Module(module);
            int selected = def ? Field(*def, field) : -1;
            if (Text(data, "status") == "active" && selected >= 0) {
                auto snapshot = Baseline(r);
                if (!snapshot)
                    return {};
                auto current =
                    Item(Item(Item(snapshot.get(), "data"), module.c_str()), field.c_str());
                if (cJSON_IsNumber(current) && current->valuedouble != kMissing)
                    cJSON_SetNumberValue(const_cast<cJSON*>(Item(data, "value")),
                                         current->valuedouble / def->fields[selected].scale);
                auto observed = const_cast<cJSON*>(Item(data, "last_observed_at"));
                if (cJSON_IsNumber(observed))
                    cJSON_SetNumberValue(observed, Item(snapshot.get(), "as_of")->valuedouble);
            }
            cJSON_AddStringToObject(const_cast<cJSON*>(data), "unit",
                                    module == "breaker" ? "ms"
                                    : selected >= 0     ? def->fields[selected].unit
                                                        : "bool");
            cJSON_AddItemToArray(items.get(), value.release());
        }
        if (end < ordered_alarms.size())
            next = static_cast<int>(end);
    }
    if (!r.event_id.empty() && !cJSON_GetArraySize(items.get()))
        return Failure("EVENT_NOT_FOUND");
    if (kind == "alarm") {
        auto texts = package_.Json("assets/i18n.json", 8192);
        if (!texts)
            return {};
        for (auto entry = items->child; entry; entry = entry->next) {
            auto data = const_cast<cJSON*>(Item(entry, "data"));
            for (const char* key : {"cause_id", "recommendation_id"}) {
                auto translations = Item(texts.get(), Text(data, key).c_str());
                std::string text = Text(translations, r.language.c_str());
                if (!text.empty())
                    cJSON_AddStringToObject(
                        data, key[0] == 'c' ? "possible_cause" : "recommendation", text.c_str());
            }
        }
    }
    Put(result.get(), "events", std::move(items));
    if (next < 0)
        cJSON_AddNullToObject(result.get(), "next_cursor");
    else
        cJSON_AddNumberToObject(result.get(), "next_cursor", next);
    return result;
}

CJsonUniquePtr Data::Report(const Request& r) {
    std::string period = r.period.empty() || r.period == "6m" ? "half-year" : r.period;
    std::string wanted = r.scene + "-" + period;
    std::string relative = "scenarios/" + r.scene + "/reports/report_summary.json";
    if (!package_.Check(relative))
        return {};
    JsonStream stream(package_.Path(relative), package_.Hooks());
    if (!stream.Take('['))
        return {};
    bool first_report = true;
    while (!stream.End(']')) {
        if ((!first_report && !stream.Take(',')) || !stream.Take('{'))
            return {};
        first_report = false;
        auto report = Object(), summary = Object();
        bool first_key = true;
        while (!stream.End('}')) {
            if (!first_key && !stream.Take(','))
                return {};
            first_key = false;
            std::string key;
            if (!stream.Key(key))
                return {};
            if (key != "statistics") {
                if (key == "event_ids") {
                    auto events = stream.Value(8192);
                    if (!cJSON_IsObject(events.get()))
                        return {};
                    auto counts = Object();
                    for (auto entry = events->child; entry; entry = entry->next) {
                        if (!cJSON_IsArray(entry))
                            return {};
                        cJSON_AddNumberToObject(counts.get(), entry->string,
                                                cJSON_GetArraySize(entry));
                    }
                    Put(report.get(), "event_counts", std::move(counts));
                } else {
                    auto value = stream.Value(key == "mechanical_statistics" ? 4096 : 2048);
                    if (!value)
                        return {};
                    Put(report.get(), key.c_str(), std::move(value));
                }
                continue;
            }
            if (!stream.Take('{'))
                return {};
            bool first_module = true;
            while (!stream.End('}')) {
                if (!first_module && !stream.Take(','))
                    return {};
                first_module = false;
                std::string module;
                if (!stream.Key(module) || !stream.Take('['))
                    return {};
                std::string selected = module == "thermal"         ? "T03.temperature_c"
                                       : module == "environment"   ? "humidity_pct"
                                       : module == "pd"            ? "C.mean_24h_pc"
                                       : module == "breaker_state" ? "opening_count"
                                       : module == "gas"           ? "gas_pressure_p20"
                                                                   : "active_kw";
                const auto* definition = Module(module);
                int field_index = definition ? Field(*definition, selected) : -1;
                if (field_index < 0)
                    return {};
                Stats total;
                bool first_bucket = true;
                while (!stream.End(']')) {
                    if ((!first_bucket && !stream.Take(',')) || !stream.Take('{'))
                        return {};
                    first_bucket = false;
                    bool first_property = true;
                    while (!stream.End('}')) {
                        if (!first_property && !stream.Take(','))
                            return {};
                        first_property = false;
                        std::string property;
                        if (!stream.Key(property))
                            return {};
                        if (property != "metrics") {
                            if (!stream.Raw())
                                return {};
                            continue;
                        }
                        if (!stream.Take('{'))
                            return {};
                        bool first_metric = true;
                        while (!stream.End('}')) {
                            if (!first_metric && !stream.Take(','))
                                return {};
                            first_metric = false;
                            std::string name;
                            if (!stream.Key(name))
                                return {};
                            if (name != selected) {
                                if (!stream.Raw())
                                    return {};
                                continue;
                            }
                            auto value = stream.Value(512);
                            int64_t count = 0, sum = 0, low = 0, high = 0, min_at = 0, max_at = 0;
                            if (!value || !Integer(Item(value.get(), "count"), 0, 18000, count) ||
                                !Integer(Item(value.get(), "sum"), -36000000000000LL,
                                         36000000000000LL, sum))
                                return {};
                            if (count) {
                                if (!Integer(Item(value.get(), "min"), INT32_MIN + 1LL, INT32_MAX,
                                             low) ||
                                    !Integer(Item(value.get(), "max"), low, INT32_MAX, high) ||
                                    !Integer(Item(value.get(), "min_at"), package_.Config().start,
                                             package_.Config().end - 1, min_at) ||
                                    !Integer(Item(value.get(), "max_at"), package_.Config().start,
                                             package_.Config().end - 1, max_at))
                                    return {};
                                if (low < total.min) {
                                    total.min = static_cast<int32_t>(low);
                                    total.min_at = min_at;
                                }
                                if (high > total.max) {
                                    total.max = static_cast<int32_t>(high);
                                    total.max_at = max_at;
                                }
                                total.count += count;
                                total.sum += sum;
                            }
                        }
                    }
                }
                auto stats = total.Json(definition->fields[field_index].scale);
                cJSON_AddStringToObject(stats.get(), "metric", selected.c_str());
                cJSON_AddStringToObject(stats.get(), "unit", definition->fields[field_index].unit);
                Put(summary.get(), module.c_str(), std::move(stats));
            }
        }
        if (Text(report.get(), "id") == wanted) {
            Put(report.get(), "module_summaries", std::move(summary));
            cJSON_AddStringToObject(report.get(), "format",
                                    "board_summary_full_html_pdf_in_phase4");
            return report;
        }
    }
    return stream.Good() ? Failure("REPORT_NOT_FOUND") : CJsonUniquePtr{};
}

CJsonUniquePtr Data::Fallback(const Request& r) {
    CJsonUniquePtr fallback(cJSON_Parse(kFallbackJson));
    if (!fallback)
        return {};
    cJSON_AddStringToObject(fallback.get(), "language", r.language.c_str());
    cJSON_AddNumberToObject(fallback.get(), "snapshot_id", 0);
    cJSON_AddStringToObject(fallback.get(), "requested_scene_id", r.scene.c_str());
    cJSON_AddStringToObject(fallback.get(), "storage_error", package_.Error().c_str());
    cJSON_AddStringToObject(
        fallback.get(), "message",
        r.language == "en" ? "Normal FLASH fallback only. Full TF data and history are unavailable."
                           : "当前仅展示 Flash 正常备用快照，完整 TF 数据和历史不可用。");
    if (IsTool(r, "get_overview")) {
        const int alarm_count = cJSON_GetArraySize(Item(fallback.get(), "active_alarm_ids"));
        cJSON_DeleteItemFromObjectCaseSensitive(fallback.get(), "active_alarm_ids");
        cJSON_AddNumberToObject(fallback.get(), "active_alarm_count", alarm_count);
        cJSON_AddNumberToObject(fallback.get(), "active_warning_count", 0);
    }
    if (IsTool(r, "get_thermal")) {
        std::string selector = r.point.empty() ? "all" : r.point;
        if (selector == "highest") {
            auto values = Item(fallback.get(), "temperatures_c_x10");
            int highest = 0;
            for (int point = 1; point < 3; ++point) {
                if (cJSON_GetArrayItem(values, point)->valuedouble >
                    cJSON_GetArrayItem(values, highest)->valuedouble)
                    highest = point;
            }
            selector = PointName(highest);
        }
        auto selected = Points(selector);
        if (selected.empty())
            return Failure("UNKNOWN_POINT");
        auto points = Array();
        auto values = Item(fallback.get(), "temperatures_c_x10");
        for (int point : selected) {
            auto value = Object();
            cJSON_AddStringToObject(value.get(), "point_id", PointName(point).c_str());
            cJSON_AddNumberToObject(value.get(), "temperature_c",
                                    cJSON_GetArrayItem(values, point)->valuedouble / 10);
            cJSON_AddStringToObject(value.get(), "unit", "°C");
            cJSON_AddItemToArray(points.get(), value.release());
        }
        cJSON_DeleteItemFromObjectCaseSensitive(fallback.get(), "nameplate");
        cJSON_DeleteItemFromObjectCaseSensitive(fallback.get(), "temperatures_c_x10");
        Put(fallback.get(), "points", std::move(points));
    }
    return fallback;
}

std::string Data::Query(const Request& r) {
    if (!Package::Scene(r.scene))
        return ErrorResult(r, "UNKNOWN_SCENE");
    if ((r.language != "zh-CN" && r.language != "en") || r.tick < 0 ||
        (package_.Ready() && static_cast<uint32_t>(r.tick) > package_.Config().max_tick))
        return ErrorResult(r, "INVALID_PARAMETERS");
    if (!package_.Ready()) {
        if (IsTool(r, "get_overview") || IsTool(r, "get_asset") || IsTool(r, "get_thermal")) {
            auto fallback = Fallback(r);
            if (fallback && !Text(fallback.get(), "_error").empty())
                return ErrorResult(r, Text(fallback.get(), "_error"));
            if (IsTool(r, "get_asset"))
                RemoveNameplateApprovalStatus(
                    cJSON_GetObjectItemCaseSensitive(fallback.get(), "nameplate"));
            return fallback ? Encode(fallback.get()) : ErrorResult(r, "NO_MEMORY");
        }
        return ErrorResult(r, "FULL_DATA_UNAVAILABLE");
    }
    package_.ClearQueryError();
    const int64_t offset = ClockOffset();
    CJsonUniquePtr baseline;
    CJsonUniquePtr payload;
    if (IsTool(r, "get_history"))
        payload = History(r, offset);
    else if (IsTool(r, "get_alarms")) {
        const bool advice = r.section == "maintenance";
        Request alarm_request = r;
        if (advice && alarm_request.status.empty())
            alarm_request.status = "active";
        payload = Events(alarm_request, "alarm");
        if (advice && payload && Text(payload.get(), "_error").empty()) {
            Request records_request = r;
            records_request.event_id.clear();
            auto records = Events(records_request, "maintenance");
            if (!records || !Text(records.get(), "_error").empty())
                return ErrorResult(r, "EVENT_READ_ERROR");
            Put(payload.get(), "maintenance_records", std::move(records));
        }
        if ((r.section == "overview" || advice) && payload &&
            Text(payload.get(), "_error").empty()) {
            baseline = Baseline(r);
            if (!baseline)
                return ErrorResult(r, "FULL_DATA_UNAVAILABLE");
            Put(payload.get(), "health", Clone(Item(baseline.get(), "health")));
            if (r.ui_page == "alarms" || (advice && r.ui_page.empty() && r.event_id.empty())) {
                Request operations_request = r;
                operations_request.limit = 2;
                operations_request.cursor = 0;
                operations_request.event_id.clear();
                operations_request.ui_page = "alarms";
                auto operations = Events(operations_request, "breaker");
                if (!operations || !Text(operations.get(), "_error").empty())
                    return ErrorResult(r, "EVENT_READ_ERROR");
                Put(payload.get(), "operation_events", Clone(Item(operations.get(), "events")));
            }
        }
    } else if (IsTool(r, "get_breaker") && r.section == "events")
        payload = Events(r, r.module.empty() ? "breaker" : r.module);
    else if (IsTool(r, "get_protection") && r.section == "events")
        payload = Events(r, "protection");
    else if (IsTool(r, "get_report"))
        payload = Report(r);
    else if (IsTool(r, "get_overview") || IsTool(r, "get_asset") || IsTool(r, "get_thermal") ||
             IsTool(r, "get_environment") || IsTool(r, "get_breaker") || IsTool(r, "get_pd") ||
             IsTool(r, "get_protection") || IsTool(r, "get_gas_pressure_status")) {
        baseline = Baseline(r);
        if (baseline)
            payload = Current(r, baseline.get());
    } else
        return ErrorResult(r, "UNKNOWN_TOOL");
    if (!payload)
        return ErrorResult(
            r, package_.Error().empty() ? "INVALID_DATA_OR_NO_MEMORY" : package_.Error());
    std::string failure = Text(payload.get(), "_error");
    if (!failure.empty())
        return ErrorResult(r, failure);
    auto result = Envelope(r, baseline.get());
    Put(result.get(), "data", std::move(payload));
    EntryLink(result.get(), r);
    if (!IsTool(r, "get_report")) {
        ShiftTimes(result.get(), offset);
        if (offset)
            cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(result.get(), "as_of"),
                                 package_.Config().end + offset);
    }
    auto encoded = Encode(result.get());
    return encoded.empty() || encoded.size() > kResultLimit
               ? ErrorResult(r, "RESULT_TOO_LARGE_NARROW_QUERY")
               : encoded;
}

}  // namespace rma_demo
