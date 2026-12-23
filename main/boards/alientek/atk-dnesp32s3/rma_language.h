#pragma once

#include <string>

namespace rma_demo {

// Main-task owned. Language changes preserve business context; scene changes clear it.
class Language {
public:
    const std::string& Reply() const { return reply_; }
    const std::string& Display() const {
        return !manual_.empty() ? manual_ : !spoken_.empty() ? spoken_ : reply_;
    }
    bool Resolve(const std::string& requested);
    bool ObserveReply(const char* text);
    bool ObserveUserSpeech(const char* text);
    bool SetDisplay(const std::string& language);
    void SyncSpokenToReply();

private:
    std::string reply_ = "zh-CN";
    std::string manual_;
    std::string spoken_;
};

struct QueryContext {
    std::string module = "thermal";
    std::string points = "T03";
    std::string metric = "temperature_c";
    std::string period = "6m";
    std::string from_epoch;
    std::string to_epoch;
    bool history = false;
    void SetBusiness(std::string selected_module, std::string selected_points,
                     std::string selected_metric);
    void InheritWindow(std::string& selected_period, std::string& from, std::string& to) const;
    void RememberWindow(std::string selected_period, std::string from, std::string to);
};

}  // namespace rma_demo
