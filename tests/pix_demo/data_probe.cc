// Native host runner for the exact firmware storage/query sources (no ESP stubs).
#include "pix_data.h"
#include "pix_ui_model.h"

#include <windows.h>

// bcrypt.h requires the Windows type definitions above.
#include <bcrypt.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>

using namespace pix_demo;

int main(int argc, char** argv) {
    if (argc != 2 && (argc != 3 || (std::strcmp(argv[2], "--fast") != 0 &&
                                    std::strcmp(argv[2], "--rolling") != 0)))
        return 2;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0))
        return 3;
    bool cancel = false;
    int cooperate_count = 0, cancel_after = -1;
    uint64_t streamed_bytes = 0;
    uint32_t streamed_reads = 0;
    uint32_t hash_calls = 0;
    IoHooks hooks;
    hooks.now_epoch = [rolling = argc == 3 && std::strcmp(argv[2], "--rolling") == 0]() {
        return rolling ? static_cast<int64_t>(1797408900) : static_cast<int64_t>(0);
    };
    hooks.cooperate = [&]() {
        ++cooperate_count;
        return !cancel && (cancel_after < 0 || cooperate_count < cancel_after);
    };
    hooks.verify_hash = [&](const std::string& path, uint64_t expected_bytes,
                            const std::string& expected_hash, const FileChunk& consume) {
        ++hash_calls;
        std::unique_ptr<FILE, decltype(&std::fclose)> file(std::fopen(path.c_str(), "rb"),
                                                           std::fclose);
        if (!file)
            return false;
        BCRYPT_HASH_HANDLE hash = nullptr;
        if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0))
            return false;
        std::array<unsigned char, 16384> buffer;
        uint64_t bytes = 0;
        bool valid = true;
        size_t count;
        while ((count = std::fread(buffer.data(), 1, buffer.size(), file.get())) != 0) {
            if (consume) {
                streamed_bytes += count;
                ++streamed_reads;
            }
            bytes += count;
            if (!hooks.cooperate() ||
                BCryptHashData(hash, buffer.data(), static_cast<ULONG>(count), 0) ||
                (consume && !consume(buffer.data(), count))) {
                valid = false;
                break;
            }
        }
        unsigned char digest[32];
        valid = valid && !std::ferror(file.get()) && bytes == expected_bytes &&
                BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0;
        BCryptDestroyHash(hash);
        if (!valid)
            return false;
        char encoded[65];
        for (size_t i = 0; i < 32; ++i)
            std::snprintf(encoded + i * 2, 3, "%02x", digest[i]);
        return expected_hash == encoded;
    };
    Data data(argv[1], hooks);
    data.Open(argc != 3 || std::strcmp(argv[2], "--fast") != 0);
    Language language;
    QueryContext context;
    UiModel ui;
    std::string line;
    while (std::getline(std::cin, line)) {
        CJsonUniquePtr input(cJSON_Parse(line.c_str()));
        if (!input)
            return 4;
        Request request;
        request.tool = Text(input.get(), "tool");
        request.language = Text(input.get(), "language", "zh-CN");
        request.scene = Text(input.get(), "scene", "thermal");
        request.point = Text(input.get(), "point");
        request.module = Text(input.get(), "module");
        request.metric = Text(input.get(), "metric");
        request.period = Text(input.get(), "period");
        request.section = Text(input.get(), "section");
        request.event_id = Text(input.get(), "event_id");
        request.status = Text(input.get(), "status");
        request.ui_page = Text(input.get(), "ui_page");
        request.from_epoch = Text(input.get(), "from_epoch");
        request.to_epoch = Text(input.get(), "to_epoch");
        for (auto pair : {std::pair{"tick", &request.tick},
                          {"limit", &request.limit},
                          {"cursor", &request.cursor},
                          {"max_points", &request.max_points}}) {
            auto value = Item(input.get(), pair.first);
            if (value)
                *pair.second = value->valueint;
        }
        if (request.tool == "__reload") {
            cancel = false;
            cancel_after = -1;
            data.Open();
        }
        if (request.tool == "__cancel") {
            cooperate_count = 0;
            cancel_after = 3;
            request.tool = "get_history";
        }
        if (request.tool == "__resume") {
            cancel_after = -1;
            request.tool = "get_overview";
        }
        std::string response;
        if (request.tool == "__ui") {
            auto action = Text(input.get(), "action");
            if (action == "accept")
                ui.Accept(Encode(Item(input.get(), "payload")), request.language);
            if (action == "select") {
                Page page;
                if (!ParsePage(Text(input.get(), "page"), page))
                    return 5;
                ui.Select(page);
            }
            if (action == "next")
                ui.Select(ui.Step(1));
            if (action == "back")
                ui.Select(ui.Step(-1));
            CJsonUniquePtr output(cJSON_CreateObject());
            cJSON_AddStringToObject(output.get(), "page", PageName(ui.page));
            cJSON_AddStringToObject(output.get(), "language", ui.language.c_str());
            cJSON_AddStringToObject(output.get(), "point", ui.point.c_str());
            cJSON_AddStringToObject(output.get(), "period", ui.period.c_str());
            cJSON_AddStringToObject(output.get(), "history_module", ui.history_module.c_str());
            cJSON_AddStringToObject(output.get(), "history_metric", ui.history_metric.c_str());
            cJSON_AddBoolToObject(output.get(), "loading", ui.loading);
            cJSON_AddStringToObject(output.get(), "url", ui.PassportUrl().c_str());
            CJsonUniquePtr cached(cJSON_Parse(ui.Result().c_str()));
            cJSON_AddStringToObject(output.get(), "status", Text(cached.get(), "status").c_str());
            const auto snapshot = Item(cached.get(), "snapshot_id");
            if (cJSON_IsNumber(snapshot))
                cJSON_AddNumberToObject(output.get(), "snapshot_id", snapshot->valuedouble);
            auto query = ui.Query();
            cJSON_AddStringToObject(output.get(), "query_tool", query.tool.c_str());
            cJSON_AddStringToObject(output.get(), "query_point", query.point.c_str());
            cJSON_AddStringToObject(output.get(), "query_module", query.module.c_str());
            cJSON_AddStringToObject(output.get(), "query_metric", query.metric.c_str());
            cJSON_AddStringToObject(output.get(), "query_section", query.section.c_str());
            response = Encode(output.get());
        } else if (request.tool == "__context_remember" || request.tool == "__context_inherit" ||
                   request.tool == "__context_reset") {
            if (request.tool == "__context_reset")
                context = {};
            if (request.tool == "__context_remember") {
                context.SetBusiness(request.module, request.point, request.metric);
                context.RememberWindow(request.period, request.from_epoch, request.to_epoch);
            }
            context.InheritWindow(request.period, request.from_epoch, request.to_epoch);
            CJsonUniquePtr output(cJSON_CreateObject());
            cJSON_AddStringToObject(output.get(), "module", context.module.c_str());
            cJSON_AddStringToObject(output.get(), "points", context.points.c_str());
            cJSON_AddStringToObject(output.get(), "period", request.period.c_str());
            cJSON_AddStringToObject(output.get(), "from_epoch", request.from_epoch.c_str());
            cJSON_AddStringToObject(output.get(), "to_epoch", request.to_epoch.c_str());
            response = Encode(output.get());
        } else if (request.tool == "__resolve_thermal") {
            request.tool = "get_thermal";
            request = ResolveThermalFollowup(std::move(request), context);
            CJsonUniquePtr output(cJSON_Parse(data.Query(request).c_str()));
            cJSON_AddStringToObject(output.get(), "resolved_tool", request.tool.c_str());
            cJSON_AddStringToObject(output.get(), "resolved_period", request.period.c_str());
            cJSON_AddStringToObject(output.get(), "resolved_points", request.point.c_str());
            response = Encode(output.get());
        } else if (request.tool == "__language") {
            language.Resolve(Text(input.get(), "language"));
            auto display = Text(input.get(), "display");
            if (!display.empty())
                language.SetDisplay(display);
            if (cJSON_IsTrue(Item(input.get(), "sync")) && display == "auto")
                language.SyncSpokenToReply();
            auto user = Text(input.get(), "user");
            if (!user.empty())
                language.ObserveUserSpeech(user.c_str());
            auto reply = Text(input.get(), "reply");
            if (!reply.empty())
                language.ObserveReply(reply.c_str());
            response = "{\"reply\":\"" + language.Reply() + "\",\"display\":\"" +
                       language.Display() + "\"}";
        } else if (request.tool == "__reload") {
            response = std::string("{\"ready\":") + (data.Ready() ? "true" : "false") +
                       ",\"error\":\"" + data.Error() + "\"}";
        } else if (request.tool == "__validation") {
            if (cJSON_IsTrue(Item(input.get(), "step")))
                data.ValidateNext();
            CJsonUniquePtr output(cJSON_CreateObject());
            cJSON_AddBoolToObject(output.get(), "ready", data.Ready());
            cJSON_AddBoolToObject(output.get(), "pending", data.ValidationPending());
            cJSON_AddNumberToObject(output.get(), "hash_calls", hash_calls);
            response = Encode(output.get());
        } else if (request.tool == "__io") {
            CJsonUniquePtr output(cJSON_CreateObject());
            cJSON_AddNumberToObject(output.get(), "streamed_bytes",
                                    static_cast<double>(streamed_bytes));
            cJSON_AddNumberToObject(output.get(), "streamed_reads", streamed_reads);
            response = Encode(output.get());
        } else {
            streamed_bytes = 0;
            streamed_reads = 0;
            response = data.Query(request);
        }
        std::cout << response << std::endl;
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return 0;
}
