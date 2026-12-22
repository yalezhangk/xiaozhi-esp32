#pragma once

#include "rma_data.h"

#include <array>
#include <string>

namespace rma_demo {

enum class Page {
    Brand,
    Overview,
    Thermal,
    Detail,
    Environment,
    Gas,
    Breaker,
    BreakerEvent,
    BreakerGeometry,
    BreakerLife,
    Pd,
    PdDetail,
    Protection,
    ElectricalDetail,
    History,
    Alarms,
    AlarmDetail,
    Asset,
    AssetRatings,
    AssetSafety,
    Inventory,
    Passport,
    Summary,
    Count
};
const char* PageName(Page page);
bool ParsePage(const std::string& name, Page& page);

// Main-task owned; every cached value retains its original immutable snapshot envelope.
class UiModel {
public:
    Page page = Page::Brand;
    std::string language = "zh-CN";
    std::string point = "T08";
    std::string period = "6m";
    std::string history_module = "thermal";
    std::string history_metric = "temperature_c";
    bool loading = false;
    bool fixed_passport = false;
    void Select(Page selected);
    void Accept(const std::string& result, const std::string& display_language);
    Page Step(int direction) const;
    Request Query() const;
    const std::string& Result() const;
    std::string PassportUrl() const;
    const std::string& PassportBusiness() const { return passport_business_; }

private:
    std::array<std::string, static_cast<size_t>(Page::Count)> results_;
    std::string passport_source_;
    std::string scene_;
    std::string version_;
    std::string passport_business_ = "thermal";
    std::string from_epoch_;
    std::string to_epoch_;
};

}  // namespace rma_demo
