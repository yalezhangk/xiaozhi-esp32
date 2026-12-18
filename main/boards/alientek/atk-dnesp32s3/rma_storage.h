#pragma once

#include "cjson_utils.h"

#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rma_demo {

using FileChunk = std::function<bool(const unsigned char*, size_t)>;

struct IoHooks {
    std::function<bool()> cooperate;
    std::function<int64_t()> now_epoch;
    std::function<bool(const std::string&, uint64_t, const std::string&, const FileChunk&)>
        verify_hash;
};

// Single-file streaming JSON reader. Large reports/manifest maps are never parsed as a DOM.
class JsonStream {
public:
    JsonStream(const std::string& path, const IoHooks& hooks);
    ~JsonStream();
    JsonStream(const JsonStream&) = delete;
    JsonStream& operator=(const JsonStream&) = delete;
    bool Take(char expected);
    bool End(char closing);
    bool Key(std::string& key);
    bool Raw(std::string* output = nullptr, size_t limit = 8192, unsigned depth = 0);
    CJsonUniquePtr Value(size_t limit = 8192);
    bool Finish();
    bool Good() const { return good_; }

private:
    int Peek();
    int Next();
    void Space();
    bool String(std::string* output, size_t limit);
    FILE* file_ = nullptr;
    IoHooks hooks_;
    static constexpr size_t kBufferBytes = 2048;
    std::unique_ptr<char[]> buffer_;
    size_t cursor_ = 0;
    size_t available_ = 0;
    bool good_ = true;
    unsigned nodes_left_ = 512;
};

struct PackageFile {
    char name[144]{};
    char sha256[65]{};
    uint64_t bytes = 0;
    uint32_t rows = 0;
};

struct Settings {
    std::string version;
    std::string default_scene;
    std::string web_base_url;
    int64_t start = 0;
    int64_t end = 0;
    uint32_t seed = 0;
    uint32_t max_tick = 0;
};

class Package {
public:
    explicit Package(std::string root, IoHooks hooks);
    bool Open(bool verify_all = true);
    bool ValidationPending() const { return next_validation_ < files_.size(); }
    bool ValidateNext();
    void Invalidate(const std::string& error);
    void ReadFailure(const std::string& error);
    void ClearQueryError() {
        if (ready_)
            error_.clear();
    }
    bool Ready() const { return ready_; }
    const std::string& Error() const { return error_; }
    const Settings& Config() const { return settings_; }
    bool Check(const std::string& relative);
    bool Scan(const std::string& relative, const FileChunk& consume);
    CJsonUniquePtr Json(const std::string& relative, size_t limit = 16384);
    std::string Path(const std::string& relative) const;
    const PackageFile* Find(const std::string& relative) const;
    const IoHooks& Hooks() const { return hooks_; }
    static bool SafeVersion(const std::string& value);
    static bool Scene(const std::string& value);

private:
    std::string root_;
    std::string directory_;
    std::string error_ = "NOT_LOADED";
    IoHooks hooks_;
    Settings settings_;
    std::vector<PackageFile> files_;
    size_t next_validation_ = 0;
    bool ready_ = false;
};

const cJSON* Item(const cJSON* value, const char* key);
std::string Text(const cJSON* value, const char* key, const std::string& fallback = "");
bool Integer(const cJSON* value, int64_t minimum, int64_t maximum, int64_t& output);
std::string Encode(const cJSON* value);
uint32_t ReadU32(const unsigned char* value);
int64_t ReadI64(const unsigned char* value);

}  // namespace rma_demo
