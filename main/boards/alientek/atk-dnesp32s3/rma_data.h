#pragma once

#include "rma_language.h"
#include "rma_storage.h"

#include <string>

namespace rma_demo {

struct Request {
    std::string tool;
    std::string language = "zh-CN";
    std::string scene = "thermal";
    std::string point;
    std::string module;
    std::string metric;
    std::string period;
    std::string section;
    std::string event_id;
    std::string status;
    std::string from_epoch;
    std::string to_epoch;
    std::string ui_page;
    int tick = 0;
    int cursor = 0;
    int limit = 3;
    int max_points = 32;
};

// Preserve a history comparison when the model uses a same-group thermal follow-up.
Request ResolveThermalFollowup(Request request, const QueryContext& context);

class Data {
public:
    Data(const std::string& rma_root, IoHooks hooks);
    bool Open(bool verify_all = true) { return package_.Open(verify_all); }
    bool ValidationPending() const { return package_.ValidationPending(); }
    bool ValidateNext() { return package_.ValidateNext(); }
    bool Ready() const { return package_.Ready(); }
    const std::string& Error() const { return package_.Error(); }
    const Settings& Config() const { return package_.Config(); }
    std::string Query(const Request& request);
    static std::string ErrorResult(const Request& request, const std::string& code);

private:
    CJsonUniquePtr Envelope(const Request& request, const cJSON* baseline);
    CJsonUniquePtr Baseline(const Request& request);
    CJsonUniquePtr Current(const Request& request, const cJSON* baseline);
    CJsonUniquePtr History(const Request& request, int64_t offset);
    CJsonUniquePtr Events(const Request& request, const std::string& kind);
    CJsonUniquePtr Report(const Request& request);
    CJsonUniquePtr Fallback(const Request& request);
    void EntryLink(cJSON* result, const Request& request);
    int64_t ClockOffset() const;
    std::function<int64_t()> now_epoch_;
    Package package_;
};

}  // namespace rma_demo
