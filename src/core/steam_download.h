#pragma once
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/util.h"

namespace rwnd {

enum class SteamPromptKind { Password, AppCode, EmailCode, MobileApproval };
struct SteamPrompt {
    SteamPromptKind kind;
    std::optional<std::string> email;
    bool retry;
};
struct SteamProgress {
    std::string stage;
    int part = 0, parts = 0;
    std::optional<double> fraction;
    std::optional<std::string> detail;
};
struct SteamJob {
    uint32_t app = 0;
    std::vector<std::pair<uint32_t, uint64_t>> depots;
    std::optional<fs::path> fileList;
    static SteamJob ParaBellum();
};

class SteamDownload {
public:
    static constexpr const char* ToolVersion = "3.4.0";
    static constexpr const char* SourceUrl = "https://github.com/SteamRE/DepotDownloader/tree/DepotDownloader_3.4.0";
    static fs::path ToolDirectory();
    static fs::path EnsureTool(const std::function<void(double)>& progress, const CancelToken& cancel);

    SteamDownload() = default;
    ~SteamDownload();
    SteamDownload(const SteamDownload&) = delete;
    SteamDownload& operator=(const SteamDownload&) = delete;

    std::function<void(const SteamPrompt&)> onPrompt;
    std::function<void(const SteamProgress&)> onProgress;
    std::function<void(const std::vector<std::vector<bool>>&)> onQrCode;
    std::function<void(const std::string&)> onOutput;

    void Run(const std::optional<std::string>& username, const std::optional<std::string>& password,
             const fs::path& folder, bool remember, const CancelToken& cancel);
    void Run(const SteamJob& job, const std::optional<std::string>& username,
             const std::optional<std::string>& password, const fs::path& folder, bool remember,
             const CancelToken& cancel);
    void Answer(const std::string& text);
    std::string Redact(std::string_view text);

    void FeedLine(const std::wstring& text);
    bool FeedPartial(const std::wstring& text);
    struct State {
        int part = 0;
        bool finished = false;
        std::optional<std::string> error, lastLine;
        std::optional<std::vector<std::wstring>> qr;
        bool steam = false;
        std::optional<double> fraction;
        std::optional<std::string> file;
        std::vector<uint32_t> refused;
    };
    void ReportWritten(uint64_t bytes);
    static std::string DownloadedText(uint64_t bytes);
    const State& RunState() const { return state_; }

    static constexpr uint64_t StallMs = 15ull * 60 * 1000, WaitStallMs = 60ull * 60 * 1000;
    static constexpr const char* StallMessage =
        "Steam stopped sending the game files. Start the download again to resume.";
    static constexpr const char* WaitStallMessage = "Steam waited too long for the sign-in. Start the download again.";
    static constexpr uint64_t ListStallMs = 3ull * 60 * 1000, StallIoBytes = 4ull * 1024 * 1024;
    static constexpr const char* ListStallMessage =
        "Steam didn't send the game files list. Start the download again. If it stops here again, try again later or on another network.";
    static constexpr int ListRetries = 2;
    static constexpr const char* ListRetryStage = "Steam didn't answer. Trying again";
    static bool ListRuleOn();
    bool RetryListStall(int done);
    static uint32_t LoginId();
    static std::vector<std::wstring> Arguments(const SteamJob& job, const std::optional<std::string>& username,
                                               const fs::path& folder, bool remember, uint32_t loginId);
    static constexpr uint64_t StartupMs = 10000;
    static bool StartupFailure(uint32_t exitCode, bool error, bool finished, bool steam,
                               const std::optional<std::string>& lastLine, uint64_t ranMs);
    static std::string StartupMessage(uint32_t exitCode);
    std::function<void(const std::string&)> onLog;
    bool CheckStall(uint64_t io, uint64_t now);
    static bool StallStopOn();

private:
    void Activity(bool waiting);
    bool RetryLine(const std::wstring& trimmed);
    bool Prompt(const std::wstring& text);
    bool QrLine(const std::wstring& text);
    void Line(const std::wstring& text);
    bool Refused(uint32_t depot);
    int Parts() const;
    void Kill();
    void Pump(void* pipe);
    void Output(const std::wstring& trimmed);
    uint32_t RunOnce(const fs::path& exe, const std::vector<std::wstring>& arguments, const std::string& stage,
                     const CancelToken& cancel, uint64_t& ranMs);

    std::mutex mutex_;
    State state_;
    std::vector<uint32_t> depots_ = {};
    std::optional<std::string> password_;
    std::vector<std::string> secrets_;
    bool codeRejected_ = false;
    uint64_t activeAt_ = 0, io_ = 0, loggedAt_ = 0;
    bool waiting_ = false;
    bool listing_ = false;
    int retries_ = 0, unlogged_ = 0;
    void* process_ = nullptr;
    void* job_ = nullptr;
    void* stdin_ = nullptr;
};

}
