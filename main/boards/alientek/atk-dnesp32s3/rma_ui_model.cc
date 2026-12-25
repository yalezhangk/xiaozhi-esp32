#include "rma_ui_model.h"
#include "rma_passport_url.h"

#include <algorithm>
#include <cmath>

namespace rma_demo {
const char* PageName(Page page) {
    constexpr const char* names[] = {"brand",
                                     "overview",
                                     "thermal",
                                     "thermal_detail",
                                     "environment",
                                     "gas",
                                     "breaker",
                                     "breaker_event",
                                     "breaker_geometry",
                                     "breaker_coils",
                                     "pd",
                                     "pd_detail",
                                     "protection",
                                     "electrical_detail",
                                     "history",
                                     "alarms",
                                     "alarm_detail",
                                     "asset",
                                     "asset_ratings",
                                     "asset_safety",
                                     "inventory",
                                     "passport",
                                     "summary"};
    return names[static_cast<size_t>(page)];
}

bool ParsePage(const std::string& name, Page& page) {
    for (size_t i = 0; i < static_cast<size_t>(Page::Count); ++i) {
        auto candidate = static_cast<Page>(i);
        if (name == PageName(candidate)) {
            page = candidate;
            return true;
        }
    }
    return false;
}

void UiModel::Select(Page selected) {
    const bool legacy_asset = selected == Page::Asset || selected == Page::AssetRatings ||
                              selected == Page::AssetSafety || selected == Page::Inventory;
    if (legacy_asset) {
        selected = Page::Passport;
        fixed_passport = true;
    }
    if (selected == Page::Passport && page != Page::Passport) {
        passport_business_ = PageName(page);
        passport_source_ = Result();
    }
    // Local navigation always queries a fresh snapshot; retain only the visible result.
    if (page != selected)
        results_[static_cast<size_t>(page)].clear();
    page = selected;
    loading = false;
}

Page UiModel::Step(int direction) const {
    constexpr Page chain[] = {Page::Overview,
                              Page::Thermal,
                              Page::Environment,
                              Page::Gas,
                              Page::Breaker,
                              Page::BreakerLife,
                              Page::Protection,
                              Page::Pd,
                              Page::Alarms,
                              Page::Passport};
    const Page current =
        page == Page::Detail                                          ? Page::Thermal
        : page == Page::BreakerGeometry || page == Page::BreakerEvent ? Page::Breaker
        : page == Page::PdDetail                                      ? Page::Pd
        : page == Page::ElectricalDetail                              ? Page::Protection
        : page == Page::AlarmDetail                                   ? Page::Alarms
        : page == Page::Asset || page == Page::AssetRatings || page == Page::AssetSafety ||
                page == Page::Inventory
            ? Page::Passport
        : page == Page::History ? (history_module == "environment"     ? Page::Environment
                                   : history_module == "gas"           ? Page::Gas
                                   : history_module == "breaker_state" ? Page::BreakerLife
                                   : history_module == "pd"            ? Page::Pd
                                   : history_module == "electrical"    ? Page::Protection
                                                                       : Page::Thermal)
                                : page;
    auto found = std::find(std::begin(chain), std::end(chain), current);
    if (found == std::end(chain))
        return Page::Overview;
    int index = found == std::end(chain) ? 0 : static_cast<int>(found - std::begin(chain));
    constexpr int count = sizeof(chain) / sizeof(chain[0]);
    return chain[(index + (direction < 0 ? count - 1 : 1)) % count];
}

Request UiModel::Query() const {
    Request request;
    request.language = language;
    request.tick = -1;
    request.ui_page = PageName(page);
    request.tool = page == Page::Overview  ? "get_overview"
                   : page == Page::History ? "get_history"
                                           : "get_thermal";
    request.point = page == Page::Thermal ? "all" : point;
    switch (page) {
        case Page::Environment:
            request.tool = "get_environment";
            break;
        case Page::Gas:
            request.tool = "get_gas_pressure_status";
            break;
        case Page::Breaker:
        case Page::BreakerGeometry:
            request.tool = "get_breaker";
            request.section = "mechanical";
            break;
        case Page::BreakerEvent:
            request.tool = "get_breaker";
            request.section = "events";
            request.limit = 3;
            break;
        case Page::BreakerLife:
            request.tool = "get_breaker";
            request.section = "coils";
            break;
        case Page::Pd:
        case Page::PdDetail:
            request.tool = "get_pd";
            request.point = "all";
            break;
        case Page::Protection:
        case Page::ElectricalDetail:
            request.tool = "get_protection";
            break;
        case Page::Alarms:
        case Page::AlarmDetail:
            request.tool = "get_alarms";
            request.status = "active";
            request.section = "overview";
            request.limit = 5;
            break;
        case Page::Asset:
        case Page::AssetRatings:
        case Page::AssetSafety:
        case Page::Inventory:
            request.tool = "get_asset";
            request.section = page == Page::Inventory ? "solution" : "nameplate";
            break;
        case Page::Passport:
            request.tool = "get_overview";
            request.ui_page = "passport_fixed";
            break;
        default:
            break;
    }
    if (page == Page::History) {
        request.module = history_module;
        request.metric = history_metric;
        request.point = history_module == "thermal" ? point
                        : history_module == "pd" ? "all" : "";
        request.period = period;
        if (period == "custom") {
            request.period.clear();
            request.from_epoch = from_epoch_;
            request.to_epoch = to_epoch_;
        }
    }
    return request;
}

const std::string& UiModel::Result() const {
    return page == Page::Passport ? passport_source_ : results_[static_cast<size_t>(page)];
}

void UiModel::Accept(const std::string& result, const std::string& display_language) {
    if (display_language == "en" || display_language == "zh-CN")
        language = display_language;
    CJsonUniquePtr root(cJSON_Parse(result.c_str()));
    if (!root)
        return;
    const auto scene = Text(root.get(), "scene_id");
    const auto version = Text(root.get(), "dataset_version");
    if ((!scene.empty() && !scene_.empty() && scene != scene_) ||
        (!version.empty() && !version_.empty() && version != version_) ||
        Text(root.get(), "error") == "SCENE_CHANGED_DATA_PENDING" ||
        Text(root.get(), "status") == "fallback") {
        for (auto& item : results_)
            item.clear();
        passport_source_.clear();
        point = "T03";
        period = "6m";
        history_module = "thermal";
        history_metric = "temperature_c";
        from_epoch_.clear();
        to_epoch_.clear();
    }
    if (!scene.empty())
        scene_ = scene;
    if (!version.empty())
        version_ = version;
    Page selected = page;
    const auto data = Item(root.get(), "data");
    if (!ParsePage(Text(root.get(), "ui_page"), selected)) {
        if (Item(data, "series"))
            selected = Page::History;
        else if (Item(data, "points"))
            selected = cJSON_GetArraySize(Item(data, "points")) > 3 ? Page::Thermal : Page::Detail;
        else if (Item(data, "health") || Item(data, "history_available"))
            selected = Page::Overview;
        else
            selected = Page::Summary;
    }
    if (selected == Page::Asset || selected == Page::AssetRatings ||
        selected == Page::AssetSafety || selected == Page::Inventory)
        selected = Page::Passport;
    Select(selected);
    if (selected == Page::Passport) {
        fixed_passport = cJSON_IsTrue(Item(root.get(), "ui_fixed")) ||
                         Text(root.get(), "ui_page") == "asset" ||
                         Text(root.get(), "ui_page") == "asset_ratings" ||
                         Text(root.get(), "ui_page") == "asset_safety" ||
                         Text(root.get(), "ui_page") == "inventory";
        passport_source_ = result;
    }
    const auto status = Text(root.get(), "status");
    loading = status == "pending";
    auto& visible = results_[static_cast<size_t>(page)];
    CJsonUniquePtr previous(cJSON_Parse(visible.c_str()));
    const auto previous_status = Text(previous.get(), "status");
    if (!loading || (previous_status != "ok" && previous_status != "fallback"))
        visible = result;
    if (status != "ok" && status != "fallback")
        return;
    if (selected == Page::Detail) {
        const auto first = cJSON_GetArrayItem(Item(data ? data : root.get(), "points"), 0);
        auto id = Text(first, "point_id");
        if (!id.empty())
            point = id;
    }
    if (selected == Page::History) {
        auto module = Text(root.get(), "ui_module");
        const auto series = cJSON_GetArrayItem(Item(data, "series"), 0);
        auto metric = Text(series, "metric");
        if (metric.size() >= 4 && metric[0] == 'T' && metric[3] == '.')
            point = metric.substr(0, 3);
        const auto separator = metric.find('.');
        if (separator != std::string::npos)
            metric = metric.substr(separator + 1);
        if (module.empty())
            module = metric == "ambient_c" || metric == "humidity_pct" ? "environment"
                     : metric == "opening_count" ? "breaker_state"
                     : metric == "amplitude_pc" || metric == "mean_24h_pc" ||
                               metric == "peak_24h_pc"
                         ? "pd"
                     : metric == "active_kw" ? "electrical"
                     : metric == "gas_pressure_p20" || metric == "gas_pressure" ||
                               metric == "gas_temperature" || metric == "gas_density" ||
                               metric == "gas_status"
                         ? "gas" : "thermal";
        if (module == "thermal" || module == "environment" || module == "breaker_state" ||
            module == "pd" || module == "electrical" || module == "gas")
            history_module = module;
        if (!metric.empty())
            history_metric = metric;
        auto selected_period = Text(root.get(), "ui_period");
        if (!selected_period.empty())
            period = selected_period;
        const auto start = Item(data, "start"), end = Item(data, "end");
        if (cJSON_IsNumber(start) && cJSON_IsNumber(end)) {
            from_epoch_ = std::to_string(static_cast<int64_t>(start->valuedouble));
            to_epoch_ = std::to_string(static_cast<int64_t>(end->valuedouble));
        }
    }
}

std::string UiModel::PassportUrl() const {
    if (fixed_passport)
        return kPassportEntryUrl;
    CJsonUniquePtr root(cJSON_Parse(passport_source_.c_str()));
    if (!root || Text(root.get(), "status") != "ok")
        return "";
    const auto link = Text(Item(root.get(), "passport"), "url");
    if (link == kPassportEntryUrl)
        return "";
    const auto base = link.substr(0, link.find('?'));
    if ((!base.starts_with("https://") && base != kPassportEntryUrl) || base.size() < 10 ||
        base.size() > 180 ||
        base.find_first_of(" \r\n\t<>#") != std::string::npos)
        return "";
    const auto tick = Item(root.get(), "snapshot_id");
    const auto version = Text(root.get(), "dataset_version");
    const auto scene = Text(root.get(), "scene_id");
    if (!cJSON_IsNumber(tick) || tick->valuedouble < 0 || tick->valuedouble > 65535 ||
        std::floor(tick->valuedouble) != tick->valuedouble || !Package::SafeVersion(version) ||
        !Package::Scene(scene))
        return "";
    std::string window;
    if (passport_business_ == "history") {
        const auto data = Item(root.get(), "data");
        const auto start = Item(data, "start"), end = Item(data, "end");
        if (cJSON_IsNumber(start) && cJSON_IsNumber(end))
            window = "&from=" + std::to_string(static_cast<int64_t>(start->valuedouble)) +
                     "&to=" + std::to_string(static_cast<int64_t>(end->valuedouble));
        const auto metric = Text(cJSON_GetArrayItem(Item(data, "series"), 0), "metric");
        if (!metric.empty())
            window += "&m=" + metric.substr(
                                  metric.find('.') == std::string::npos ? 0 : metric.find('.') + 1);
    }
    std::string points;
    auto data = Item(root.get(), "data");
    auto entries = Item(data, passport_business_ == "history" ? "series" : "points");
    for (auto entry = entries ? entries->child : nullptr; entry; entry = entry->next) {
        std::string id =
            passport_business_ == "history" ? Text(entry, "metric") : Text(entry, "point_id");
        const auto separator = id.find('.');
        if (passport_business_ == "history") {
            if (separator == std::string::npos)
                continue;
            id = id.substr(0, separator);
        }
        if (id.size() == 3 && id[0] == 'T' && id >= "T01" && id <= "T03")
            points += (points.empty() ? "" : ",") + id;
    }
    if (cJSON_GetArraySize(entries) > 3 && passport_business_ == "thermal")
        points = "all";
    return base + "?v=" + version + "&s=" + scene + "&k=" + std::to_string(tick->valueint) +
           "&lang=" + language + (points.empty() ? "" : "&p=" + points) +
           (passport_business_ == "history" ? "&t=" + period : "") + window + "#" +
           passport_business_;
}
}  // namespace rma_demo
