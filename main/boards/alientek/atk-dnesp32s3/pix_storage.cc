#include "pix_storage.h"

#include "pix_generated/pix_schema.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <limits>
#include <memory>
#include <new>

namespace pix_demo {

const cJSON* Item(const cJSON* value, const char* key) {
    return cJSON_GetObjectItemCaseSensitive(value, key);
}

std::string Text(const cJSON* value, const char* key, const std::string& fallback) {
    auto child = Item(value, key);
    return cJSON_IsString(child) ? child->valuestring : fallback;
}

bool Integer(const cJSON* value, int64_t minimum, int64_t maximum, int64_t& output) {
    if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble) ||
        std::floor(value->valuedouble) != value->valuedouble || value->valuedouble < minimum ||
        value->valuedouble > maximum) {
        return false;
    }
    output = static_cast<int64_t>(value->valuedouble);
    return true;
}

std::string Encode(const cJSON* value) {
    CJsonStringUniquePtr text(cJSON_PrintUnformatted(value));
    return text ? text.get() : "";
}

uint32_t ReadU32(const unsigned char* value) {
    return uint32_t(value[0]) | (uint32_t(value[1]) << 8) | (uint32_t(value[2]) << 16) |
           (uint32_t(value[3]) << 24);
}

int64_t ReadI64(const unsigned char* value) {
    uint64_t bits = ReadU32(value) | (uint64_t(ReadU32(value + 4)) << 32);
    int64_t result;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

JsonStream::JsonStream(const std::string& path, const IoHooks& hooks)
    : hooks_(hooks), buffer_(new (std::nothrow) char[kBufferBytes]) {
    if (buffer_)
        file_ = std::fopen(path.c_str(), "rb");
    good_ = file_ != nullptr;
}

JsonStream::~JsonStream() {
    if (file_) {
        std::fclose(file_);
    }
}

int JsonStream::Peek() {
    if (!good_) {
        return EOF;
    }
    if (cursor_ == available_) {
        if (hooks_.cooperate && !hooks_.cooperate()) {
            good_ = false;
            return EOF;
        }
        available_ = std::fread(buffer_.get(), 1, kBufferBytes, file_);
        cursor_ = 0;
        if (std::ferror(file_)) {
            good_ = false;
        }
        if (!available_) {
            return EOF;
        }
    }
    return static_cast<unsigned char>(buffer_[cursor_]);
}

int JsonStream::Next() {
    int value = Peek();
    if (value != EOF) {
        ++cursor_;
    }
    return value;
}

void JsonStream::Space() {
    while (Peek() == ' ' || Peek() == '\n' || Peek() == '\r' || Peek() == '\t') {
        Next();
    }
}

bool JsonStream::Take(char expected) {
    Space();
    if (Next() != expected) {
        good_ = false;
    }
    return good_;
}

bool JsonStream::End(char closing) {
    Space();
    if (Peek() == closing) {
        Next();
        return true;
    }
    return false;
}

bool JsonStream::String(std::string* output, size_t limit) {
    if (Next() != '"') {
        return good_ = false;
    }
    if (output)
        output->push_back('"');
    bool escaped = false;
    size_t count = 0;
    for (;;) {
        int value = Next();
        if (value < 32 || ++count > limit)
            return good_ = false;
        if (output)
            output->push_back(static_cast<char>(value));
        if (!escaped && value == '"')
            return true;
        if (!escaped && value == '\\')
            escaped = true;
        else
            escaped = false;
    }
}

bool JsonStream::Key(std::string& key) {
    Space();
    std::string raw;
    if (!String(&raw, 192))
        return false;
    CJsonUniquePtr decoded(cJSON_Parse(raw.c_str()));
    if (!cJSON_IsString(decoded.get()) || std::strlen(decoded->valuestring) + 2 > raw.size()) {
        return good_ = false;
    }
    key = decoded->valuestring;
    if (key.empty() || raw.find("\\u0000") != std::string::npos)
        return good_ = false;
    return Take(':');
}

bool JsonStream::Raw(std::string* output, size_t limit, unsigned depth) {
    Space();
    if (output && nodes_left_-- == 0)
        return good_ = false;
    if (depth > 20)
        return good_ = false;
    int first = Peek();
    if (first == '"') {
        if (!String(output, limit))
            return false;
    } else if (first == '[' || first == '{') {
        char closing = first == '[' ? ']' : '}';
        Next();
        if (output)
            output->push_back(static_cast<char>(first));
        if (!End(closing)) {
            for (;;) {
                if (first == '{') {
                    Space();
                    if (!String(output, 192) || !Take(':'))
                        return false;
                    if (output)
                        output->push_back(':');
                }
                if (!Raw(output, limit, depth + 1))
                    return false;
                if (End(closing))
                    break;
                if (!Take(','))
                    return false;
                if (output)
                    output->push_back(',');
            }
        }
        if (output)
            output->push_back(closing);
    } else {
        std::string token;
        while (Peek() != EOF && Peek() != ',' && Peek() != ']' && Peek() != '}' && Peek() != ' ' &&
               Peek() != '\n' && Peek() != '\r' && Peek() != '\t') {
            token.push_back(static_cast<char>(Next()));
            if (token.size() > 64)
                return good_ = false;
        }
        CJsonUniquePtr decoded(cJSON_Parse(token.c_str()));
        if (!decoded || cJSON_IsArray(decoded.get()) || cJSON_IsObject(decoded.get()) ||
            token.empty()) {
            return good_ = false;
        }
        if (output)
            *output += token;
    }
    if (output && output->size() > limit)
        return good_ = false;
    return good_;
}

CJsonUniquePtr JsonStream::Value(size_t limit) {
    nodes_left_ = 512;
    std::string value;
    if (!Raw(&value, limit))
        return {};
    const char* end = nullptr;
    CJsonUniquePtr json(cJSON_ParseWithLengthOpts(value.c_str(), value.size() + 1, &end, true));
    if (!json || end != value.c_str() + value.size())
        good_ = false;
    return json;
}

bool JsonStream::Finish() {
    Space();
    return good_ && Peek() == EOF;
}

Package::Package(std::string root, IoHooks hooks)
    : root_(std::move(root)), hooks_(std::move(hooks)) {}

bool Package::SafeVersion(const std::string& value) {
    return !value.empty() && value.size() <= 64 &&
           std::all_of(value.begin(), value.end(), [](unsigned char c) {
               return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                      c == '-' || c == '_';
           });
}

bool Package::Scene(const std::string& value) {
    return value == "normal" || value == "thermal";
}

void Package::Invalidate(const std::string& error) {
    ready_ = false;
    error_ = error;
}

void Package::ReadFailure(const std::string& error) {
    if (hooks_.cooperate && !hooks_.cooperate())
        error_ = "QUERY_CANCELLED_OR_TIMEOUT";
    else
        Invalidate(error);
}

std::string Package::Path(const std::string& relative) const { return directory_ + "/" + relative; }

const PackageFile* Package::Find(const std::string& relative) const {
    auto found = std::find_if(files_.begin(), files_.end(),
                              [&](const auto& file) { return relative == file.name; });
    return found == files_.end() ? nullptr : &*found;
}

bool Package::Check(const std::string& relative) { return Scan(relative, {}); }

bool Package::Scan(const std::string& relative, const FileChunk& consume) {
    auto file = Find(relative);
    if (!file || !hooks_.verify_hash ||
        !hooks_.verify_hash(Path(relative), file->bytes, file->sha256, consume)) {
        if (ready_ || error_ == "PACKAGE_INVALID")
            ReadFailure("STORAGE_INTEGRITY_ERROR");
        return false;
    }
    return true;
}

CJsonUniquePtr Package::Json(const std::string& relative, size_t limit) {
    if (!Check(relative))
        return {};
    JsonStream stream(Path(relative), hooks_);
    auto value = stream.Value(limit);
    if (!value || !stream.Finish()) {
        ReadFailure("INVALID_JSON");
        return {};
    }
    return value;
}

bool Package::ValidateNext() {
    if (!ready_ || !ValidationPending())
        return false;
    if (!Check(files_[next_validation_].name))
        return false;
    ++next_validation_;
    return true;
}

bool Package::Open(bool verify_all) {
    ready_ = false;
    next_validation_ = 0;
    error_ = "PACKAGE_INVALID";
    files_.clear();
    settings_ = {};
    char selector[68]{};
    auto current = std::fopen((root_ + "/CURRENT").c_str(), "rb");
    if (!current) {
        error_ = "CURRENT_UNAVAILABLE";
        return false;
    }
    size_t length = std::fread(selector, 1, sizeof(selector), current);
    bool failed = std::ferror(current) != 0;
    std::fclose(current);
    if (failed || length >= sizeof(selector))
        return false;
    std::string version(selector, length);
    while (!version.empty() && (version.back() == '\n' || version.back() == '\r'))
        version.pop_back();
    if (!SafeVersion(version)) {
        error_ = "INVALID_CURRENT";
        return false;
    }
    directory_ = root_ + "/versions/" + version;
    CJsonUniquePtr metadata(cJSON_CreateObject());
    files_.reserve(384);
    {
        JsonStream stream(Path("manifest.json"), hooks_);
        if (!stream.Take('{'))
            return false;
        bool first = true;
        unsigned keys = 0;
        while (!stream.End('}')) {
            if (++keys > 15)
                return false;
            if (!first && !stream.Take(','))
                return false;
            first = false;
            std::string key;
            if (!stream.Key(key) || Item(metadata.get(), key.c_str()))
                return false;
            if (key != "files") {
                if (key != "schema_version" && key != "dataset_version" &&
                    key != "generator_version" && key != "algorithm_version" &&
                    key != "device_id" && key != "timezone" && key != "history_start" &&
                    key != "history_end" && key != "sampling_seconds" &&
                    key != "sample_count_per_scene" && key != "scene_ids" &&
                    key != "source_sha256" && key != "package" && key != "demo")
                    return false;
                auto value = stream.Value(key == "scene_ids" ? 256 : 128);
                if (value && (cJSON_IsObject(value.get()) ||
                              (cJSON_IsArray(value.get()) &&
                                (key != "scene_ids" || cJSON_GetArraySize(value.get()) != 2))))
                    return false;
                if (!value || !cJSON_AddItemToObject(metadata.get(), key.c_str(), value.get()))
                    return false;
                value.release();
                continue;
            }
            if (!files_.empty() || !stream.Take('{'))
                return false;
            bool first_file = true;
            while (!stream.End('}')) {
                if (!first_file && !stream.Take(','))
                    return false;
                first_file = false;
                std::string name;
                if (!stream.Key(name) || name.size() >= sizeof(PackageFile::name) || Find(name) ||
                    name.front() == '/' || name.find("..") != std::string::npos ||
                    name.find("//") != std::string::npos ||
                    name.find_first_not_of(
                        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-/.") !=
                        std::string::npos ||
                    files_.size() >= 384)
                    return false;
                auto value = stream.Value(512);
                int64_t bytes = 0, rows = 0;
                std::string hash = Text(value.get(), "sha256");
                if (!value || hash.size() != 64 ||
                    hash.find_first_not_of("0123456789abcdef") != std::string::npos ||
                    !Integer(Item(value.get(), "bytes"), 0, 128 * 1024 * 1024, bytes) ||
                    !Integer(Item(value.get(), "rows"), 0, 1000000, rows))
                    return false;
                PackageFile file;
                std::memcpy(file.name, name.c_str(), name.size() + 1);
                std::memcpy(file.sha256, hash.c_str(), hash.size() + 1);
                file.bytes = bytes;
                file.rows = static_cast<uint32_t>(rows);
                files_.push_back(file);
            }
        }
        if (!stream.Finish())
            return false;
    }
    int64_t schema = 0, start = 0, end = 0, samples = 0, interval = 0;
    if (!Integer(Item(metadata.get(), "schema_version"), 1, 1, schema) ||
        Text(metadata.get(), "dataset_version") != version ||
        Text(metadata.get(), "package") != "tf" ||
        Text(metadata.get(), "device_id") != "PIX-AH01" ||
        Text(metadata.get(), "timezone") != "Asia/Shanghai" ||
        (Item(metadata.get(), "demo") && !cJSON_IsTrue(Item(metadata.get(), "demo"))) ||
        !Integer(Item(metadata.get(), "history_start"), 1, 4102444800, start) ||
        !Integer(Item(metadata.get(), "history_end"), start + 1, 4102444800, end) ||
        !Integer(Item(metadata.get(), "sampling_seconds"), 900, 900, interval) ||
        !Integer(Item(metadata.get(), "sample_count_per_scene"), 17000, 18000, samples) ||
        end - start != samples * 900 || files_.empty() ||
        (Text(metadata.get(), "algorithm_version") != "demo-model-1" &&
         Text(metadata.get(), "algorithm_version") != "demo-model-2" &&
         Text(metadata.get(), "algorithm_version") != "demo-model-3" &&
         Text(metadata.get(), "algorithm_version") != "demo-model-4" &&
         Text(metadata.get(), "algorithm_version") != "pix-model-4"))
        return false;
    std::tm dates[2]{};
    for (int i = 0; i < 2; ++i) {
        std::time_t time = static_cast<std::time_t>((i ? end : start) + 8 * 3600);
#ifdef _WIN32
        gmtime_s(&dates[i], &time);
#else
        gmtime_r(&time, &dates[i]);
#endif
        if (dates[i].tm_mday != 11 || dates[i].tm_hour || dates[i].tm_min || dates[i].tm_sec)
            return false;
    }
    if ((dates[1].tm_year - dates[0].tm_year) * 12 + dates[1].tm_mon - dates[0].tm_mon != 6)
        return false;
    auto scenes = Item(metadata.get(), "scene_ids");
    constexpr const char* expected_scenes[] = {"normal", "thermal"};
    if (cJSON_GetArraySize(scenes) != 2)
        return false;
    for (int i = 0; i < 2; ++i) {
        auto value = cJSON_GetArrayItem(scenes, i);
        if (!cJSON_IsString(value) || std::strcmp(value->valuestring, expected_scenes[i]))
            return false;
    }
    metadata.reset();
    auto compiled_schema = Find("config/schema.json");
    if (!compiled_schema || std::strcmp(compiled_schema->sha256, kSchemaSha256) != 0) {
        error_ = "UNSUPPORTED_SCHEMA";
        return false;
    }
    if (verify_all) {
        for (const auto& file : files_) {
            if (!Check(file.name))
                return false;
        }
        next_validation_ = files_.size();
    }
    auto config = Json("config/settings.json", 4096);
    int64_t seed = 0, maximum = 0, tick = 0;
    if (!config || Text(config.get(), "dataset_version") != version ||
        Text(config.get(), "device_id") != "PIX-AH01" ||
        !Integer(Item(config.get(), "seed"), 0, 2147483647, seed) ||
        !Integer(Item(config.get(), "max_tick"), 1, 65535, maximum) ||
        !Integer(Item(config.get(), "tick_seconds"), 30, 30, tick) ||
        !Scene(Text(config.get(), "default_scene")) ||
        (Text(config.get(), "algorithm_version") != "demo-model-1" &&
         Text(config.get(), "algorithm_version") != "demo-model-2" &&
         Text(config.get(), "algorithm_version") != "demo-model-3" &&
         Text(config.get(), "algorithm_version") != "demo-model-4" &&
         Text(config.get(), "algorithm_version") != "pix-model-4") ||
        Text(config.get(), "timezone") != "Asia/Shanghai" ||
        (Item(config.get(), "demo") && !cJSON_IsTrue(Item(config.get(), "demo"))))
        return false;
    int64_t config_schema = 0, config_step = 0;
    if (!Integer(Item(config.get(), "schema_version"), 1, 1, config_schema) ||
        !Integer(Item(config.get(), "sampling_seconds"), 900, 900, config_step))
        return false;
    for (int i = 0; i < 2; ++i) {
        char expected[40];
        std::strftime(expected, sizeof(expected), "%Y-%m-%dT%H:%M:%S+08:00", &dates[i]);
        if (Text(config.get(), i ? "history_end" : "history_start") != expected)
            return false;
    }
    const char* common[] = {"config/device_info.json", "config/inventory.json",
                            "config/scenarios.json",   "assets/i18n.json",
                            "assets/terms.json",       "golden_vectors.json"};
    for (const char* name : common)
        if (!Find(name))
            return false;
    for (const char* scene : expected_scenes) {
        std::string prefix = std::string("scenarios/") + scene + "/";
        for (const char* name :
             {"baseline.json", "media_index.json", "reports/report_summary.json"}) {
            if (!Find(prefix + name))
                return false;
        }
        for (const char* kind :
             {"breaker", "life", "protection", "switch", "alarm", "maintenance", "communication"}) {
            if (!Find(prefix + "events/" + kind + ".jsonl"))
                return false;
        }
        for (const auto& module : kModules) {
            for (const char* period : {"daily", "weekly", "monthly"}) {
                if (!Find(prefix + "aggregates/" + module.name + "-" + period + ".json"))
                    return false;
            }
            for (int index = 0; index < 6; ++index) {
                int month_index = dates[0].tm_mon + index;
                char month[16];
                std::snprintf(month, sizeof(month), "%04d-%02d",
                              dates[0].tm_year + 1900 + month_index / 12, month_index % 12 + 1);
                if (!Find(prefix + "history/" + module.name + "-" + month + ".bin"))
                    return false;
            }
        }
    }
    settings_.version = version;
    settings_.start = start;
    settings_.end = end;
    settings_.seed = static_cast<uint32_t>(seed);
    settings_.max_tick = static_cast<uint32_t>(maximum);
    settings_.default_scene = Text(config.get(), "default_scene");
    settings_.web_base_url = Text(config.get(), "web_base_url");
    if (!settings_.web_base_url.empty() &&
        ((settings_.web_base_url.find("https://") != 0 &&
          settings_.web_base_url != "http://106.15.190.13:8080/nameplate/pix/") ||
         settings_.web_base_url.size() > 256 ||
         settings_.web_base_url.find_first_of("@?#\r\n\t ") != std::string::npos))
        return false;
    ready_ = true;
    error_.clear();
    return true;
}

}  // namespace pix_demo
