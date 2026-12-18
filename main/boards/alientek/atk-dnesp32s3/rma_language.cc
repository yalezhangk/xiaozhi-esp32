#include "rma_language.h"

#include <cstring>
#include <utility>

namespace rma_demo {

void QueryContext::SetBusiness(std::string selected_module, std::string selected_points,
                               std::string selected_metric) {
    module = std::move(selected_module);
    points = std::move(selected_points);
    metric = std::move(selected_metric);
    history = false;
}

void QueryContext::InheritWindow(std::string& selected_period, std::string& from,
                                 std::string& to) const {
    if (selected_period.empty() && from.empty() && to.empty()) {
        selected_period = period;
        from = from_epoch;
        to = to_epoch;
    }
}

void QueryContext::RememberWindow(std::string selected_period, std::string from, std::string to) {
    history = true;
    period = std::move(selected_period);
    from_epoch = std::move(from);
    to_epoch = std::move(to);
}

bool Language::Resolve(const std::string& requested) {
    if (requested != "zh-CN" && requested != "en")
        return false;
    bool changed = reply_ != requested;
    reply_ = requested;
    return changed;
}

bool Language::SetDisplay(const std::string& language) {
    if (language != "auto" && language != "zh-CN" && language != "en")
        return false;
    manual_ = language == "auto" ? "" : language;
    return true;
}

void Language::SyncSpokenToReply() { spoken_ = reply_; }

namespace {
const char* DetectLanguage(const char* text) {
    if (!text)
        return nullptr;
    size_t bytes = std::strlen(text), han = 0, words = 0;
    bool in_word = false;
    for (size_t i = 0; i < bytes; ++i) {
        unsigned char c = text[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
            if (!in_word)
                ++words;
            in_word = true;
        } else {
            in_word = false;
        }
        if ((c & 0xf0) == 0xe0 && i + 2 < bytes) {
            unsigned char b = text[i + 1], d = text[i + 2];
            if ((b & 0xc0) == 0x80 && (d & 0xc0) == 0x80) {
                unsigned code = ((c & 15) << 12) | ((b & 63) << 6) | (d & 63);
                if (code >= 0x3400 && code <= 0x9fff)
                    ++han;
                i += 2;
            }
        }
    }
    if (han >= 4 && han >= words * 2)
        return "zh-CN";
    if (words >= 4 && han < words * 2)
        return "en";
    return nullptr;
}
}  // namespace

bool Language::ObserveReply(const char* text) {
    // Short/ambiguous sentences retain the last explicit MCP reply language.
    const char* detected = DetectLanguage(text);
    return detected && Resolve(detected);
}

bool Language::ObserveUserSpeech(const char* text) {
    const char* detected = DetectLanguage(text);
    if (!detected || spoken_ == detected)
        return false;
    spoken_ = detected;
    return true;
}

}  // namespace rma_demo
