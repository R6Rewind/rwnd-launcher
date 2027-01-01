#include "app/controller.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <set>
#include <thread>

#include "app/runtime.h"
#include "core/app_control.h"
#include "core/download_log.h"
#include "core/first_run.h"
#include "core/game.h"
#include "core/game_dlls.h"
#include "core/game_move.h"
#include "core/installation.h"
#include "core/instance_folders.h"
#include "core/log_vault.h"
#include "core/overlay_key.h"
#include "core/patch_files.h"
#include "core/retention.h"
#include "core/runtime_check.h"
#include "core/save_recovery.h"
#include "core/season_game.h"
#include "core/season_ini.h"
#include "core/season_names.h"
#include "core/seasons.h"
#include "core/process.h"
#include "core/settings.h"
#include "core/uninstall_pick.h"
#include "core/updater.h"

using Microsoft::WRL::ComPtr;

namespace rwnd::app {

constexpr const char* LegalVersion = "2026-12-10";

namespace {

std::optional<std::string> Str(const Json& p, const char* name) {
    return GetString(p, name);
}
bool Bool(const Json& p, const char* name) {
    return GetBool(p, name).value_or(false);
}
fs::path CrashQueueDirectory() {
    return crash_reports::QueueDirectory();
}

struct DisplayChange {
    std::optional<std::optional<int>> windowMode;
    std::optional<std::optional<std::string>> resolution;
};
DisplayChange ParseDisplayChange(const Json& p) {
    DisplayChange out;
    auto text = [](const Json& v) {
        return v.is_number_integer() ? std::to_string(v.get<int64_t>())
               : v.is_string()       ? v.get<std::string>()
                                     : std::string("x");
    };
    if (const Json* m = Field(p, "windowMode")) {
        if (m->is_null())
            out.windowMode = std::optional<int>();
        else if (auto mode = first_run::ParseWindowMode(text(*m)))
            out.windowMode = mode;
        else
            Throw(ErrorKind::Argument, "Unknown window mode.");
    }
    if (const Json* r = Field(p, "resolution")) {
        if (r->is_null())
            out.resolution = std::optional<std::string>();
        else if (auto size = first_run::ParseResolution(text(*r)))
            out.resolution = std::to_string(size->first) + "x" + std::to_string(size->second);
        else
            Throw(ErrorKind::Argument, "Unknown resolution.");
    }
    return out;
}

Json Release(const ReleaseInfo& r) {
    return {
        {"version", r.version}, {"url", r.url}, {"size", r.size}, {"notes", r.notes ? Json(*r.notes) : Json(nullptr)}};
}

std::wstring BrowseFolder(HWND owner, const std::wstring& title, const std::wstring& initial) {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return L"";
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(title.c_str());
    if (!initial.empty() && DirExists(initial)) {
        ComPtr<IShellItem> folder;
        if (SUCCEEDED(SHCreateItemFromParsingName(initial.c_str(), nullptr, IID_PPV_ARGS(&folder))))
            dialog->SetFolder(folder.Get());
    }
    if (dialog->Show(owner) != S_OK) return L"";
    ComPtr<IShellItem> result;
    PWSTR path = nullptr;
    if (FAILED(dialog->GetResult(&result)) || FAILED(result->GetDisplayName(SIGDN_FILESYSPATH, &path))) return L"";
    std::wstring out = path;
    CoTaskMemFree(path);
    return out;
}

fs::path ResolveDownloadTarget(const std::wstring& chosen) {
    std::wstring trimmed = TrimW(chosen);
    if (trimmed.empty()) Throw(ErrorKind::Argument, "The path is empty.");
    fs::path full = FullPath(trimmed);
    if (FileExists(full)) Throw(ErrorKind::IO, "Choose a folder, not a file.");
    bool usable = !DirExists(full) || IsDirectoryEmpty(full) || DirExists(full / L".DepotDownloader") ||
                  FileExists(full / L"RainbowSix.exe");
    return usable ? full : full / L"ParaBellum";
}

uint64_t FolderBytes(const fs::path& folder) {
    if (!DirExists(folder)) return 0;
    uint64_t total = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
        if (it->is_regular_file(ec)) total += it->file_size(ec);
    return ec ? 0 : total;
}

std::string Gigabytes(int64_t bytes) {
    char buffer[32];
    double gb = static_cast<double>(std::max<int64_t>(0, bytes)) / (1024.0 * 1024 * 1024);
    snprintf(buffer, sizeof buffer, "%.1f", gb);
    std::string s = buffer;
    if (EndsWith(s, ".0")) s.resize(s.size() - 2);
    return s + " GB";
}

fs::path DefaultDownloadFolder() {
    return PathRoot(InstanceFolders::DataDirectory()) / L"Games" / L"RWND" / L"ParaBellum";
}

std::string DriveText(const fs::path& root) {
    std::string d = Narrow(root.wstring());
    while (!d.empty() && d.back() == '\\') d.pop_back();
    return d;
}

Json DownloadTargetJson(const fs::path& target, bool preview) {
    std::string problem = InstanceFolders::DriveProblem(target);
    auto free = preview ? std::optional<uint64_t>(412ull << 30) : InstanceFolders::FreeBytes(target);
    return {{"target", Narrow(target.wstring())},
            {"problem", problem.empty() ? Json(nullptr) : Json(problem)},
            {"free", free ? Json(*free) : Json(nullptr)}};
}

bool EarlySeasons() {
    return !Installation::IsReleaseBuild();
}

const season_game::Target* SeasonTarget(const Json& p) {
    auto id = Str(p, "season");
    return id && *id != seasons::Current ? season_game::Find(*id) : nullptr;
}

}

Controller::Controller(StartMode mode, bool startInTray, std::wstring previewDirectory)
    : mode_(mode), startInTray_(startInTray), previewDirectory_(std::move(previewDirectory)) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (mode_ == StartMode::Preview) {
        settings::SetEndpoint(L"R6REWIND_API_URL", "http://127.0.0.1:9/api");
        settings::SetEndpoint(L"RWND_UPDATE_URL", "http://127.0.0.1:9/latest.json");
        previewVault_ = fs::path(TempDirectory()) / (L"rwnd-preview-" + Widen(Guid::New().N()));
    }
    if (mode_ != StartMode::Setup) NewSession(mode_ == StartMode::Preview ? 0 : -1);
}

Controller::~Controller() {
    closing_.Cancel();
    StopChat();
    if (!previewVault_.empty()) try {
            DeleteTree(previewVault_);
        } catch (...) {
        }
}

void Controller::NewSession(int previewAccounts, const std::string& previewGamePath) {
    std::lock_guard lock(sessionMutex_);
    if (accounts_) {
        retired_.push_back(std::move(accounts_));
        retiredStores_.push_back(std::move(store_));
        retiredApis_.push_back(std::move(api_));
    }
    api_ = std::make_unique<AccountClient>();
    fs::path vault =
        previewAccounts >= 0 ? previewVault_ / Widen(Guid::New().N()) : fs::path(InstanceFolders::DataDirectory());
    store_ = std::make_unique<CredentialStore>(vault, api_->ApiBaseUrl());
    accounts_ = std::make_unique<AccountManager>(*api_, *store_, nullptr, AccountBook::Limit);
    int limit = AccountBook::Limit;
    if (Installation::IsReleaseBuild()) {
        limit = 1;
    }
    accounts_->SetLimit(limit);
    Instances() = fs::path(InstanceFolders::DataDirectory()) / L"Instances";
    if (previewAccounts >= 0) {
        static const char* ids[] = {"10000000-0000-4000-8000-000000000001", "20000000-0000-4000-8000-000000000002",
                                    "30000000-0000-4000-8000-000000000003"};
        static const char* names[] = {"Player1", "Player2", "Player3"};
        for (int i = 0; i < previewAccounts && i < limit; i++) {
            RememberedAccount a{*Guid::Parse(ids[i]), names[i], std::nullopt, std::nullopt,
                                UtcNowTicks() + 30LL * 86400 * TicksPerSecond};
            if (i != 1) a.refreshToken = "preview";
            accounts_->Upsert(a);
        }
        if (previewAccounts > 0) accounts_->Upsert(*accounts_->Find(*Guid::Parse(ids[0])));
        prefs_ = Preferences();
        prefs_.gamePath = previewGamePath.empty()  ? "C:\\Games\\OldR6\\ParaBellum"
                          : previewGamePath == "-" ? ""
                                                   : previewGamePath;
        InstanceFolders::SetGameFolder(Widen(prefs_.gamePath));
    } else {
        prefs_ = Preferences::Load();
        InstanceFolders::SetGameFolder(Widen(prefs_.gamePath));
        UpdateSeasonRoot(prefs_);
        try {
            InstanceFolders::MoveStoreOutOfGame(InstanceFolders::DataDirectory(), Widen(prefs_.gamePath));
        } catch (...) {
        }
        std::set<Guid> running;
        for (auto& [id, process] : GameInstanceGuard::Running(Instances())) running.insert(id);
        std::thread([roots = std::vector<fs::path>{Instances(),
                                                   fs::path(InstanceFolders::DataDirectory()) / L"Instances"}] {
            SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
            retention::AtStart(InstanceFolders::DataDirectory(), roots);
            SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
        }).detach();
        auto tokens = accounts_->DropExtras(running);
        if (!tokens.empty()) {
            AccountManager* manager = accounts_.get();
            std::thread([manager, tokens, cancel = closing_.Token()] {
                for (auto& t : tokens) try {
                        manager->Revoke(t, cancel);
                    } catch (...) {
                    }
            }).detach();
        }
    }
}

Preferences Controller::Prefs() {
    std::lock_guard lock(sessionMutex_);
    return prefs_;
}

ChatClient& Controller::Chat(const Guid& id) {
    std::unique_ptr<ChatClient> old;
    std::lock_guard lock(chatMutex_);
    if (chat_ && chatAccount_ == id) return *chat_;
    old = std::move(chat_);
    chatAccount_ = id;
    chat_ = std::make_unique<ChatClient>(
        WinHttp(),
        [this, id](const CancelToken& cancel) { return api_->ChatTicket(accounts_->Session(id, cancel), cancel); },
        [this, id](const std::string& event, const Json& data) {
            Json out = data;
            out[event == "chat.message" ? "account" : "id"] = id.D();
            shell_->Emit(event, out);
        });
    chat_->Start();
    if (old) std::thread([client = std::move(old)]() mutable { client.reset(); }).detach();
    return *chat_;
}

void Controller::StopChat() {
    std::unique_ptr<ChatClient> chat;
    {
        std::lock_guard lock(chatMutex_);
        chat = std::move(chat_);
    }
    chat.reset();
}

fs::path Controller::Instances() const {
    return fs::path(InstanceFolders::StorageDirectory()) / L"Instances";
}

fs::path Controller::CopiesFolder() {
    {
        std::lock_guard lock(seasonRootMutex_);
        if (!seasonRoots_.empty()) return seasonRoots_.front();
    }
    return Instances();
}

void Controller::UpdateSeasonRoot(const Preferences& prefs) {
    std::vector<fs::path> roots;
    for (const sl_play::Rules* rules : {&sl_play::ShadowLegacyRules(), &sl_play::WhiteNoiseRules()})
        if (auto it = prefs.seasons.find(rules->season);
            it != prefs.seasons.end() && !Trim(it->second.gamePath).empty())
            try {
                roots.push_back(sl_play::InstancesRoot(FullPath(Widen(Trim(it->second.gamePath))).wstring(), *rules));
            } catch (...) {
            }
    std::lock_guard lock(seasonRootMutex_);
    seasonRoots_ = std::move(roots);
}

void Controller::SavePrefs(const std::function<void(Preferences&)>& change) {
    std::lock_guard lock(sessionMutex_);
    change(prefs_);
    InstanceFolders::SetGameFolder(Widen(prefs_.gamePath));
    UpdateSeasonRoot(prefs_);
    if (mode_ != StartMode::Preview) prefs_.Save();
}

std::map<Guid, InstanceProcess> Controller::Running() {
    if (mode_ == StartMode::Preview) return {};
    std::map<Guid, InstanceProcess> all;
    try {
        all = GameInstanceGuard::Running(Instances());
    } catch (const Error&) {
    }
    fs::path home = fs::path(InstanceFolders::DataDirectory()) / L"Instances";
    if (!IEquals(home.wstring(), Instances().wstring())) try {
            all.merge(GameInstanceGuard::Running(home));
        } catch (const Error&) {
        }
    std::vector<fs::path> seasons;
    {
        std::lock_guard lock(seasonRootMutex_);
        seasons = seasonRoots_;
    }
    for (auto& season : seasons) try {
            all.merge(GameInstanceGuard::Running(season));
        } catch (const Error&) {
        }
    return all;
}

void Controller::RefreshLogKey(const fs::path& root, const LoginSession& login, const CancelToken& cancel) {
    try {
        HttpResponse response = api_->SignedGet("launcher/log-key", login, cancel, 10000);
        if (!response.IsSuccess()) return;
        auto key = log_vault::ProfileKey::FromJson(ParseJson(response.body));
        if (key && key->playerId == login.playerId) log_vault::SaveKey(root, *key);
    } catch (const Error& e) {
        if (e.kind == ErrorKind::Canceled) throw;
    }
}

namespace {
fs::path OutbreakAnswerFile() {
    return fs::path(InstanceFolders::DataDirectory()) / L"outbreak-live.json";
}
}

bool Controller::OutbreakLive(const LoginSession& login, const CancelToken& cancel) {
    bool answered = false;
    try {
        HttpResponse response = api_->SignedGet("launcher/outbreak", login, cancel, 10000);
        if (response.IsSuccess())
            outbreakLive_ = GetBool(ParseJson(response.body), "live").value_or(false) ? 1 : 0;
        else if (response.status == 404)
            outbreakLive_ = 0;
        if (response.IsSuccess() || response.status == 404) {
            outbreakChecked_ = UtcNowTicks();
            answered = true;
        }
    } catch (const Error& e) {
        if (e.kind == ErrorKind::Canceled) throw;
    }
    if (answered)
        play_content::StoreLive(OutbreakAnswerFile(), login.playerId.N(), outbreakLive_.load() == 1);
    else if (outbreakLive_.load() == -1)
        if (auto stored = play_content::StoredLive(OutbreakAnswerFile(), login.playerId.N()))
            outbreakLive_ = *stored ? 1 : 0;
    return outbreakLive_.load() == 1;
}

play_content::LiveAnswer Controller::OutbreakAnswer(const LoginSession& login, const CancelToken& cancel) {
    auto ask = [&]() -> play_content::LiveReply {
        try {
            HttpResponse response = api_->SignedGet("launcher/outbreak", login, cancel, 10000);
            if (response.IsSuccess()) return {GetBool(ParseJson(response.body), "live").value_or(false), "200", false};
            if (response.status == 404) return {false, "404", false};
            bool retry = response.status >= 500 || response.status == 408 || response.status == 429;
            return {std::nullopt, std::to_string(response.status), retry};
        } catch (const Error& e) {
            if (e.kind == ErrorKind::Canceled || e.kind == ErrorKind::LoginRequired) throw;
            return {std::nullopt, e.kind == ErrorKind::Timeout ? "timeout" : "error", true};
        }
    };
    auto answer = play_content::ResolveLive(ask, OutbreakAnswerFile(), login.playerId.N(), outbreak::Ready(),
                                            [&cancel](int ms) { return cancel.Sleep(ms); });
    cancel.ThrowIfCanceled();
    outbreakLive_ = answer.on ? 1 : 0;
    if (answer.source == play_content::Source::Live) outbreakChecked_ = UtcNowTicks();
    return answer;
}

bool Controller::OutbreakLiveSignedOut(const CancelToken& cancel) {
    try {
        HttpRequest request;
        request.url = ResolveUrl(api_->ApiBaseUrl(), "launcher/outbreak");
        request.timeoutMs = 10000;
        HttpResponse response = WinHttp()->Send(request, cancel);
        return response.IsSuccess() && GetBool(ParseJson(response.body), "live").value_or(false);
    } catch (const Error& e) {
        if (e.kind == ErrorKind::Canceled) throw;
        return false;
    }
}

void Controller::FirstRunOutbreak(SteamDownload& game, const std::optional<std::string>& user,
                                  const std::optional<std::string>& password, bool remember, const fs::path& target,
                                  int64_t gameStillNeeded, const CancelToken& cancel) {
    InstanceFolders::SetGameFolder(target.wstring());
    struct Restore {
        Controller* c;
        ~Restore() { InstanceFolders::SetGameFolder(Widen(c->Prefs().gamePath)); }
    } restore{this};
    try {
        if (outbreak::Ready()) return;
        std::optional<LoginSession> login;
        if (auto id = accounts_->Selected(); id && accounts_->CanSignInSilently(*id)) try {
                login = accounts_->Session(*id, cancel);
            } catch (const Error& e) {
                if (e.kind == ErrorKind::Canceled) throw;
            }
        bool live = login ? OutbreakLive(*login, cancel) : OutbreakLiveSignedOut(cancel);
        ULARGE_INTEGER spare{};
        GetDiskFreeSpaceExW(PathRoot(target).c_str(), &spare, nullptr, nullptr);
        if (!first_run::FetchOutbreak(live, false, static_cast<int64_t>(spare.QuadPart), gameStillNeeded,
                                      outbreak::InstallBytes - outbreak::StoreBytes()))
            return;
        if (outbreakInstalling_.exchange(true)) return;
        struct Done {
            Controller* c;
            ~Done() { c->outbreakInstalling_ = false; }
        } done{this};
        auto forward = [this](const std::string& stage, std::optional<double> fraction, const std::string& detail) {
            shell_->Emit("steam.progress", {{"stage", stage},
                                            {"part", 0},
                                            {"parts", 0},
                                            {"job", "outbreak"},
                                            {"fraction", fraction ? Json(*fraction) : Json(nullptr)},
                                            {"detail", detail.empty() ? Json(nullptr) : Json(detail)}});
        };
        SteamDownload more;
        more.onPrompt = game.onPrompt;
        more.onQrCode = game.onQrCode;
        more.onLog = game.onLog;
        more.onOutput = game.onOutput;
        more.onProgress = [forward](const SteamProgress& s) {
            forward(s.stage == "Downloading" ? "Downloading Outbreak" : s.stage, s.fraction, s.detail.value_or(""));
        };
        {
            std::lock_guard lock(steamMutex_);
            download_ = &more;
        }
        struct Back {
            Controller* c;
            SteamDownload* d;
            ~Back() {
                std::lock_guard lock(c->steamMutex_);
                c->download_ = d;
            }
        } back{this, &game};
        bool invited = false;
        if (login) try {
                invited = !api_->NeedsInvite(*login, cancel);
            } catch (const Error& e) {
                if (e.kind == ErrorKind::Canceled) throw;
            }
        if (invited) {
            AccountManager* manager = accounts_.get();
            Guid id = login->playerId;
            outbreak::Remote remote{api_->ApiBaseUrl(),
                                    [manager, id](const CancelToken& c) { return manager->Session(id, c).token; }};
            outbreak::Install(&more, user, password, remember, remote, forward, cancel);
        } else {
            outbreak::DownloadSteamFiles(more, user, password, remember, forward, cancel);
        }
    } catch (const Error& e) {
        if (e.kind == ErrorKind::Canceled) throw;
    }
}

void Controller::WireSteam(SteamDownload& download) {
    download.onPrompt = [this](const SteamPrompt& prompt) {
        static const char* kinds[] = {"password", "appCode", "emailCode", "mobileApproval"};
        shell_->Emit("steam.prompt", {{"kind", kinds[static_cast<int>(prompt.kind)]},
                                      {"email", prompt.email ? Json(*prompt.email) : Json(nullptr)},
                                      {"retry", prompt.retry}});
    };
    download.onProgress = [this](const SteamProgress& progress) {
        shell_->Emit("steam.progress", {{"stage", progress.stage},
                                        {"part", progress.part},
                                        {"parts", progress.parts},
                                        {"fraction", progress.fraction ? Json(*progress.fraction) : Json(nullptr)},
                                        {"detail", progress.detail ? Json(*progress.detail) : Json(nullptr)}});
    };
    download.onQrCode = [this](const std::vector<std::vector<bool>>& modules) {
        Json rows = Json::array();
        for (auto& row : modules) {
            std::string line;
            for (bool dark : row) line += dark ? '1' : '0';
            rows.push_back(line);
        }
        shell_->Emit("steam.qr", {{"rows", rows}});
    };
}

void Controller::LogSteamLines(SteamDownload& download, const fs::path& folder) {
    download.onLog = [this, folder](const std::string& text) {
        if (mode_ != StartMode::Preview)
            download_log::Append(download_log::File(), download_log::Line(UtcNowTicks(), "steam", folder, text));
    };
    download.onOutput = [this, folder](const std::string& text) {
        if (mode_ != StartMode::Preview)
            download_log::Append(download_log::File(), download_log::Line(UtcNowTicks(), "out", folder, text));
    };
}

SteamJob Controller::GameJob(first_run::Size size) {
    SteamJob job = SteamJob::ParaBellum();
    if (size != first_run::Size::Full) {
        fs::path list = fs::path(InstanceFolders::DataDirectory()) /
                        (L"steam-" + Widen(first_run::SizeName(size)) + L"-filelist.txt");
        CreateDirectories(list.parent_path());
        WriteAllText(list, first_run::FileList(size));
        job.fileList = list;
    }
    return job;
}

void Controller::RememberDownload(const fs::path& folder, const std::string& kind, const std::string& text,
                                  int status) {
    int64_t now = UtcNowTicks();
    try {
        SavePrefs([&](Preferences& prefs) {
            prefs.downloadStop = DownloadStop{Narrow(folder.wstring()), kind, text, download_log::UtcText(now)};
        });
    } catch (const Error&) {
    }
    const char* what = kind == "running"   ? "start"
                       : kind == "stopped" ? "stopped by you"
                       : kind == "done"    ? "done"
                                           : "error";
    std::string logged = status ? text + " (code " + std::to_string(status) + ")" : text;
    if (mode_ != StartMode::Preview)
        download_log::Append(download_log::File(), download_log::Line(now, what, folder, logged));
}

bool Controller::SteamDownloadRunning() {
    std::lock_guard lock(steamMutex_);
    return download_ != nullptr;
}

void Controller::RefreshOutbreakLater() {
    if (mode_ != StartMode::Launcher || UtcNowTicks() - outbreakChecked_.load() < 300 * TicksPerSecond) return;
    auto id = accounts_->Selected();
    if (!id || !accounts_->CanSignInSilently(*id) || outbreakRefreshing_.exchange(true)) return;
    std::thread([this, id = *id] {
        try {
            OutbreakLive(accounts_->Session(id, closing_.Token()), closing_.Token());
        } catch (...) {
        }
        outbreakChecked_ = std::max(outbreakChecked_.load(), UtcNowTicks() - 240 * TicksPerSecond);
        outbreakRefreshing_ = false;
    }).detach();
}

Json Controller::OutbreakJson() {
    if (mode_ == StartMode::Preview)
        return previewOutbreak_.is_object()
                   ? previewOutbreak_
                   : Json{
                         {"live", false}, {"ready", false}, {"update", false}, {"steam", false}, {"installing", false}};
    RefreshOutbreakLater();
    Json status = outbreak::Status();
    status["live"] = outbreakLive_.load() == 1;
    status["installing"] = outbreakInstalling_.load();
    return status;
}

Json Controller::AccountJson(const RememberedAccount& a, const std::map<Guid, InstanceProcess>& running) {
    auto game = running.find(a.playerId);
    return {{"playerId", a.playerId.D()},
            {"displayName", a.displayName},
            {"avatarUrl", a.avatarUrl ? Json(*a.avatarUrl) : Json(nullptr)},
            {"hasRefresh", a.refreshToken.has_value()},
            {"canSignInSilently", accounts_->CanSignInSilently(a.playerId)},
            {"inGame", game != running.end()},
            {"gameStartTicks", game != running.end() ? Json(game->second.startUtcTicks) : Json(nullptr)}};
}

static Json TrackerJson(const Preferences& prefs) {
    const overlay_key::Tracker t = prefs.Tracker();
    return {{"on", t.on},     {"key", t.key},   {"defaultKey", overlay_key::TrackerKeyFor(prefs.OverlayKey())},
            {"hold", t.hold}, {"size", t.size}, {"tip", t.tip}};
}

Json Controller::Snapshot() {
    std::lock_guard lock(sessionMutex_);
    auto running = Running();
    Json accounts = Json::array();
    for (auto& a : accounts_->Entries()) accounts.push_back(AccountJson(a, running));
    auto selected = accounts_->Selected();
    return {{"accounts", accounts},
            {"selected", selected ? Json(selected->D()) : Json(nullptr)},
            {"runningCount", running.size()},
            {"busy", busy_.load()},
            {"wasCorrupt", accounts_->WasCorrupt()},
            {"needsGameSetup", prefs_.NeedsGameSetup()},
            {"setupSkipped", prefs_.setupSkipped},
            {"accountLimit", accounts_->Limit()},
            {"prefs",
             {{"gamePath", prefs_.gamePath},
              {"friendNotifications", prefs_.friendNotifications},
              {"messageNotifications", prefs_.messageNotifications},
              {"keepInTray", prefs_.keepInTray},
              {"updateNotifications", prefs_.updateNotifications},
              {"steamDownloadFolder", prefs_.steamDownloadFolder ? Json(*prefs_.steamDownloadFolder) : Json(nullptr)},
              {"downloadSize", prefs_.downloadSize},
              {"mouseMultiplier", prefs_.mouseMultiplier ? Json(*prefs_.mouseMultiplier) : Json(nullptr)},
              {"fpsLimit", prefs_.fpsLimit ? Json(*prefs_.fpsLimit) : Json(nullptr)},
              {"windowMode", prefs_.windowMode ? Json(*prefs_.windowMode) : Json(nullptr)},
              {"resolution", prefs_.resolution ? Json(*prefs_.resolution) : Json(nullptr)},
              {"overlayKey", prefs_.overlayKey.value_or(overlay_key::Default)},
              {"tracker", TrackerJson(prefs_)}}},
            {"instances", Narrow(CopiesFolder().wstring())},
            {"outbreak", OutbreakJson()},
            {"seasonGames", SeasonGamesJson()},
            {"earlySeasons", mode_ == StartMode::Preview ? previewEarlySeasons_ : EarlySeasons()},
            {"nowTicks", UtcNowTicks()}};
}

Guid Controller::RequireId(const Json& params) {
    auto id = GetGuid(params, "id");
    if (!id) Throw(ErrorKind::Argument, "No account was given.");
    return *id;
}

void Controller::Toast(const std::string& text) {
    shell_->Emit("toast", {{"text", text}});
}

void Controller::Notify(const std::string& title, const std::string& text) {
    PostToUi([this, title, text] {
        if (shell_->IsVisible() && shell_->IsActive())
            Toast(text);
        else if (tray_)
            tray_->Notify(Widen(title), Widen(text));
    });
}

bool Controller::CloseRequested() {
    if (quitting_ || mode_ != StartMode::Launcher || !tray_) return true;
    Preferences p = Prefs();
    if (!p.keepInTray) {
        if (busy_) {
            Toast("Wait for the current sign-in or launch to finish before closing.");
            return false;
        }
        quitting_ = true;
        return true;
    }
    shell_->HideToTray();
    tray_->Notify(L"RWND minimized to the tray", L"Right-click the tray icon to quit.");
    if (!p.trayHintShown) SavePrefs([](Preferences& prefs) { prefs.trayHintShown = true; });
    return false;
}

void Controller::Quit() {
    quitting_ = true;
    closing_.Cancel();
    shell_->Destroy();
}

int Controller::Run() {
    shell_ = std::make_unique<Shell>(mode_, startInTray_);
    if (mode_ == StartMode::Launcher)
        shell_->MayCall = [this](const std::string& method) {
            static const std::set<std::string> beforeTerms{
                "app.info",        "legal.state",           "legal.accept", "shell.openWebsite",
                "window.minimize", "window.toggleMaximize", "window.close", "window.startResize",
                "shell.exit",      "shell.showFromTray"};
            return beforeTerms.contains(method) || Prefs().legalAccepted == LegalVersion;
        };
    shell_->closing = closing_.Token();
    shell_->OnCloseRequested = [this] { return CloseRequested(); };
    shell_->OnDestroyed = [this] {
        closing_.Cancel();
        tray_.reset();
    };
    if (mode_ == StartMode::Launcher) {
        tray_ = std::make_unique<Tray>();
        tray_->onOpen = [this] { shell_->ShowFromTray(); };
        tray_->onPlay = [this] {
            shell_->ShowFromTray();
            shell_->Emit("tray.play");
        };
        tray_->onSignOut = [this] {
            shell_->ShowFromTray();
            shell_->Emit("tray.signOut");
        };
        tray_->onNotificationClicked = [this] {
            shell_->ShowFromTray();
            shell_->Emit("tray.friends");
        };
        tray_->onQuit = [this] {
            if (busy_) {
                shell_->ShowFromTray();
                Toast("Wait for the current sign-in or launch to finish before quitting.");
                return;
            }
            Quit();
        };
    }
    Register();
    shell_->Create();
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    closing_.Cancel();
    return 0;
}

void Controller::Register() {
    Shell& s = *shell_;

    s.On("app.info", [this](const Json&, const CancelToken&) -> Json {
        auto registered = Installation::RegisteredDirectory();
        Json media = Json::array();
        static const std::vector<std::wstring> extensions = {L".mp4", L".m4v", L".wmv", L".mov"};
        auto addFolder = [&](const fs::path& folder, const std::string& host) {
            if (!DirExists(folder)) return;
            for (auto& f : ListFiles(folder))
                if (std::find(extensions.begin(), extensions.end(), ToLowerW(f.extension().wstring())) !=
                    extensions.end())
                    media.push_back("https://" + host + "/" + EscapeDataString(Narrow(f.filename().wstring())));
        };
        for (auto& name : payload::Names("Media")) {
            std::wstring file = Widen(name.substr(6));
            if (std::find(extensions.begin(), extensions.end(), ToLowerW(fs::path(file).extension().wstring())) !=
                extensions.end())
                media.push_back("https://" + Narrow(MediaHost) + "/" + EscapeDataString(name.substr(6)));
        }
        addFolder(fs::path(InstanceFolders::DataDirectory()) / L"Media", Narrow(UserMediaHost));
        for (auto& url : settings::Strings("loginVideos"))
            if (auto u = Url::Parse(url); u && u->IsHttps()) media.push_back(url);
        auto site = settings::String("websiteUrl");
        bool installed = Installation::IsReleaseBuild() && Installation::IsInstalledHere();
        return {{"mode", mode_ == StartMode::Setup     ? "setup"
                         : mode_ == StartMode::Preview ? "preview"
                                                       : "launcher"},
                {"version", DisplayVersion()},
                {"releaseBuild", Installation::IsReleaseBuild()},
                {"installed", installed},
                {"installDirectory", Narrow(ExeDirectory().wstring())},
                {"defaultInstallDirectory", Narrow(Installation::DefaultDirectory().wstring())},
                {"registeredDirectory", registered ? Json(Narrow(registered->wstring())) : Json(nullptr)},
                {"defaultDownloadFolder", Narrow(DefaultDownloadFolder().wstring())},
                {"media", media},
                {"maximized", IsZoomed(shell_->Hwnd()) != FALSE},
                {"websiteUrl", site ? Json(*site) : Json(nullptr)}};
    });
    s.On(
        "window.minimize",
        [this](const Json&, const CancelToken&) -> Json {
            ShowWindow(shell_->Hwnd(), SW_MINIMIZE);
            return nullptr;
        },
        true);
    s.On(
        "window.toggleMaximize",
        [this](const Json&, const CancelToken&) -> Json {
            ShowWindow(shell_->Hwnd(), IsZoomed(shell_->Hwnd()) ? SW_RESTORE : SW_MAXIMIZE);
            return nullptr;
        },
        true);
    s.On(
        "window.close",
        [this](const Json&, const CancelToken&) -> Json {
            shell_->Close();
            return nullptr;
        },
        true);
    s.On(
        "window.startResize",
        [this](const Json& p, const CancelToken&) -> Json {
            static const std::map<std::string, WPARAM> edges = {
                {"l", HTLEFT},     {"r", HTRIGHT},     {"t", HTTOP},         {"b", HTBOTTOM},
                {"tl", HTTOPLEFT}, {"tr", HTTOPRIGHT}, {"bl", HTBOTTOMLEFT}, {"br", HTBOTTOMRIGHT}};
            auto edge = edges.find(Str(p, "edge").value_or(""));
            if (edge != edges.end() && !IsZoomed(shell_->Hwnd())) {
                ReleaseCapture();
                SendMessageW(shell_->Hwnd(), WM_NCLBUTTONDOWN, edge->second, 0);
            }
            return nullptr;
        },
        true);

    s.On("crash.pending", [this](const Json&, const CancelToken&) -> Json {
        Json reports = Json::array();
        if (mode_ != StartMode::Launcher) return reports;
        std::lock_guard lock(crashMutex_);
        for (const auto& report : crash_reports::PendingReports(CrashQueueDirectory()))
            if (!resolvingCrashReports_.contains(report.id)) reports.push_back(report.ForUi());
        for (const auto& [id, report] : unsavedCrashReports_)
            if (!resolvingCrashReports_.contains(id)) reports.push_back(report.ForUi());
        return reports;
    });
    s.On("crash.resolve", [this](const Json& params, const CancelToken& cancel) -> Json {
        Require(mode_ == StartMode::Launcher, "The crash reporter is unavailable here.");
        return ResolveCrash(params, cancel);
    });
    s.On("shell.setBusy", [this](const Json& p, const CancelToken&) -> Json {
        busy_ = Bool(p, "busy");
        return nullptr;
    });
    s.On("shell.notify", [this](const Json& p, const CancelToken&) -> Json {
        Notify(Str(p, "title").value_or(""), Str(p, "text").value_or(""));
        return nullptr;
    });
    s.On(
        "shell.trayNotify",
        [this](const Json& p, const CancelToken&) -> Json {
            if (tray_) tray_->Notify(Widen(Str(p, "title").value_or("")), Widen(Str(p, "text").value_or("")));
            return nullptr;
        },
        true);
    s.On(
        "shell.state",
        [this](const Json&, const CancelToken&) -> Json {
            return {{"visible", shell_->IsVisible()}, {"active", shell_->IsActive()}};
        },
        true);
    s.On(
        "shell.updateTray",
        [this](const Json& p, const CancelToken&) -> Json {
            if (!tray_) return nullptr;
            auto account = Str(p, "account");
            std::wstring name = account ? Widen(*account) : L"";
            tray_->Update(account ? &name : nullptr, Widen(Str(p, "playLabel").value_or("")), Bool(p, "canPlay"));
            return nullptr;
        },
        true);
    s.On("shell.openWebsite", [](const Json& p, const CancelToken&) -> Json {
        auto site = Url::Parse(settings::String("websiteUrl").value_or(""));
        if (site && site->IsHttps())
            process::Open(Widen(ResolveUrl(site->Origin() + site->pathAndQuery, Str(p, "path").value_or(""))));
        return nullptr;
    });
    s.On("legal.state",
         [this](const Json&, const CancelToken&) -> Json { return Json{{"accepted", Prefs().legalAccepted}}; });
    s.On("legal.accept", [this](const Json& p, const CancelToken&) -> Json {
        const std::string version = Str(p, "version").value_or("");
        if (version != LegalVersion) Throw(ErrorKind::InvalidData, "Invalid version");
        SavePrefs([&](Preferences& prefs) { prefs.legalAccepted = version; });
        return nullptr;
    });
    s.On("shell.openFolder", [this](const Json& p, const CancelToken&) -> Json {
        std::string which = Str(p, "which").value_or("");
        if (which == "game") {
            const season_game::Target* target = SeasonTarget(p);
            std::string path = target ? Prefs().seasons[target->id].gamePath : Prefs().gamePath;
            fs::path game = path.empty() ? fs::path() : FullPath(TrimW(Widen(path)));
            if (path.empty() || !DirExists(game))
                Throw(ErrorKind::InvalidOperation, "The game folder isn't there. Choose it again.");
            process::Start(process::SystemTool(L"..\\explorer.exe"), {game.wstring()}, {});
            return nullptr;
        }
        fs::path folder = which == "instances" ? CopiesFolder() : ExeDirectory();
        CreateDirectories(folder);
        process::Start(process::SystemTool(L"..\\explorer.exe"), {folder.wstring()}, {});
        return nullptr;
    });
    s.On("shell.openAppControl", [](const Json&, const CancelToken&) -> Json {
        process::Open(app_control::SettingsPage);
        return nullptr;
    });
    s.On("shell.openDateTime", [](const Json&, const CancelToken&) -> Json {
        process::Open(DateTimeSettings);
        return nullptr;
    });
    s.On("shell.openRuntime", [](const Json& p, const CancelToken&) -> Json {
        if (auto runtime = runtime_check::Parse(Str(p, "runtime").value_or("")))
            process::Open(runtime_check::Page(*runtime));
        return nullptr;
    });
    s.On("shell.openNotice", [](const Json&, const CancelToken&) -> Json {
        fs::path notice = ExeDirectory() / L"DepotDownloader-NOTICE.txt";
        process::Open(FileExists(notice) ? notice.wstring() : Widen(SteamDownload::SourceUrl));
        return nullptr;
    });
    s.On(
        "shell.browseFolder",
        [this](const Json& p, const CancelToken&) -> Json {
            std::wstring initial = TrimW(Widen(Str(p, "initial").value_or("")));
            if (!DirExists(initial) && Bool(p, "parentFallback")) {
                fs::path parent = fs::path(initial).parent_path();
                if (!parent.empty() && DirExists(parent)) initial = parent.wstring();
            }
            std::wstring chosen = BrowseFolder(shell_->Hwnd(), Widen(Str(p, "title").value_or("")), initial);
            return chosen.empty() ? Json(nullptr) : Json(Narrow(chosen));
        },
        true);
    s.On(
        "shell.exit",
        [this](const Json&, const CancelToken&) -> Json {
            Quit();
            return nullptr;
        },
        true);
    s.On(
        "shell.showFromTray",
        [this](const Json&, const CancelToken&) -> Json {
            shell_->ShowFromTray();
            return nullptr;
        },
        true);

    s.On("setup.resolveTarget", [](const Json& p, const CancelToken&) -> Json {
        try {
            return {{"target", Narrow(Installation::ResolveTarget(Widen(Str(p, "folder").value_or(""))).wstring())}};
        } catch (const Error&) {
            return {{"target", nullptr}};
        }
    });
    s.On("setup.install", [this](const Json& p, const CancelToken&) -> Json {
        fs::path exe = Installation::Install(
            Widen(Str(p, "folder").value_or("")), Bool(p, "desktop"), Bool(p, "startMenu"),
            [this](const std::string& stage) { shell_->Emit("setup.progress", {{"text", stage + "..."}}); });
        shell_->Emit("setup.progress", {{"text", "Done. Starting RWND..."}});
        process::Start(exe, {L"--after", std::to_wstring(GetCurrentProcessId())}, exe.parent_path());
        PostToUi([this] { Quit(); });
        return nullptr;
    });
    s.On("setup.openInstalled", [this](const Json&, const CancelToken&) -> Json {
        if (auto existing = Installation::RegisteredDirectory())
            process::Start(Installation::ExeIn(*existing), {}, *existing);
        PostToUi([this] { Quit(); });
        return nullptr;
    });

    s.On("session.snapshot", [this](const Json&, const CancelToken&) -> Json { return Snapshot(); });
    s.On("accounts.select", [this](const Json& p, const CancelToken&) -> Json {
        std::lock_guard lock(sessionMutex_);
        accounts_->Select(RequireId(p));
        return Snapshot();
    });
    s.On("accounts.signIn", [this](const Json& p, const CancelToken& cancel) -> Json {
        auto expected = GetGuid(p, "expected");
        SignInProvider provider = SignInProvider::Discord;
        if (const Json* name = Field(p, "provider"); name && !name->is_null()) {
            if (*name == "steam")
                provider = SignInProvider::Steam;
            else if (*name != "discord")
                Throw(ErrorKind::Argument, "Unknown sign-in provider.");
        }
        bool remembered = accounts_->Add(expected, cancel, provider);
        return {{"remembered", remembered}};
    });
    s.On("accounts.providers", [this](const Json&, const CancelToken& cancel) -> Json {
        if (mode_ == StartMode::Preview) return {{"steam", previewSteam_.load()}};
        return {{"steam", api_->Providers(cancel).steam}};
    });
    s.On("accounts.signOut", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        if (GameInstanceGuard::Running(Instances()).contains(id))
            Throw(ErrorKind::InvalidOperation, "Close this account's game before signing out.");
        return {{"revoked", accounts_->Remove(id, cancel)}};
    });
    s.On("accounts.profile", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        LoginSession login = accounts_->Session(id, cancel);
        PlayerProfile profile = api_->Me(login, cancel);
        if (profile.id == id && !busy_) accounts_->UpdateIdentity(profile);
        if (profile.id == id && accounts_->Selected() == id) OutbreakLive(login, cancel);
        return profile.ToJson();
    });
    s.On("news.announcements",
         [this](const Json&, const CancelToken& cancel) -> Json { return api_->Announcements(cancel); });
    s.On("polls.pending", [this](const Json& p, const CancelToken& cancel) -> Json {
        auto id = GetGuid(p, "id");
        if (!id || !accounts_->CanSignInSilently(*id)) return nullptr;
        try {
            return api_->PendingPoll(accounts_->Session(*id, cancel), cancel);
        } catch (const Error&) {
            return nullptr;
        }
    });
    s.On("social.load", [this](const Json& p, const CancelToken& cancel) -> Json {
        Json presence = nullptr;
        const std::string season = Str(p, "season").value_or("");
        std::thread presenceThread([&] {
            try {
                presence = api_->Presence(cancel, season);
            } catch (const Error&) {
            }
        });
        Json friends = nullptr, note = nullptr;
        bool canceled = false;
        auto id = GetGuid(p, "id");
        if (id && accounts_->CanSignInSilently(*id)) {
            try {
                friends = api_->Friends(accounts_->Session(*id, cancel), cancel);
            } catch (const Error& e) {
                if (e.kind == ErrorKind::LoginRequired)
                    note = "Sign in to see your friends.";
                else if (e.kind == ErrorKind::Canceled)
                    canceled = true;
                else
                    note = "Friends are unavailable right now.";
            }
        } else
            note = "Sign in to see your friends.";
        presenceThread.join();
        return {{"friends", friends}, {"note", note}, {"presence", presence}, {"canceled", canceled}};
    });
    s.On("social.search", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        if (!accounts_->CanSignInSilently(id)) ThrowLoginRequired();
        return api_->SearchPlayers(accounts_->Session(id, cancel), Str(p, "query").value_or(""), cancel);
    });
    s.On("social.action", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        api_->FriendAction(accounts_->Session(id, cancel), Str(p, "action").value_or(""),
                           Str(p, "username").value_or(""), cancel);
        if (mode_ != StartMode::Preview) Chat(id).RefreshSoon();
        return nullptr;
    });

    s.On("servers.get", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        if (mode_ == StartMode::Preview) {
            std::lock_guard lock(sessionMutex_);
            if (!previewServers_.is_object()) return {{"available", false}};
            Json out = previewServers_;
            out["available"] = true;
            return out;
        }
        if (!accounts_->CanSignInSilently(id)) return {{"available", false}};
        try {
            auto choice = api_->Servers(accounts_->Session(id, cancel), cancel);
            if (!choice) return {{"available", false}};
            (*choice)["available"] = true;
            return *choice;
        } catch (const Error& e) {
            if (e.kind == ErrorKind::Canceled) throw;
            return {{"available", false}};
        }
    });
    s.On("servers.set", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        std::vector<std::string> allowed;
        if (const Json* list = Field(p, "allowed"); list && list->is_array())
            for (const auto& a : *list)
                if (a.is_string() && allowed.size() < 8) allowed.push_back(a.get<std::string>());
        if (allowed.empty()) Throw(ErrorKind::Argument, "Pick at least one server.");
        if (mode_ == StartMode::Preview) {
            std::lock_guard lock(sessionMutex_);
            Json sample = previewServers_.is_object() ? previewServers_ : Json::object();
            Json list = Json::array();
            for (const auto& a : allowed) list.push_back(a);
            sample["allowed"] = list;
            previewServers_ = AccountClient::ServerChoice(sample);
            Json out = previewServers_;
            out["available"] = true;
            return out;
        }
        Json out = api_->SetServers(accounts_->Session(id, cancel), allowed, cancel);
        out["available"] = true;
        return out;
    });

    s.On("seasons.list", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        if (mode_ == StartMode::Preview) {
            std::lock_guard lock(sessionMutex_);
            if (!previewSeasons_.is_array()) return {{"available", false}};
            return {{"available", true}, {"seasons", previewSeasons_}};
        }
        if (!accounts_->CanSignInSilently(id)) return {{"available", false}};
        try {
            auto list = api_->Seasons(accounts_->Session(id, cancel), cancel);
            if (!list) return {{"available", false}};
            Preferences prefs = Prefs();
            return {{"available", true},
                    {"seasons", seasons::Describe(seasons::Parse(*list), [&prefs](const std::string& season) {
                         auto it = prefs.seasons.find(season);
                         return it != prefs.seasons.end() && !it->second.gamePath.empty() &&
                                FileExists(fs::path(Widen(it->second.gamePath)) / L"RainbowSix.exe");
                     })}};
        } catch (const Error& e) {
            if (e.kind == ErrorKind::Canceled) throw;
            return {{"available", false}};
        }
    });
    s.On("seasons.settings.update", [this](const Json& p, const CancelToken&) -> Json {
        const season_game::Target* target = SeasonTarget(p);
        if (!target) Throw(ErrorKind::Argument, "Unknown season.");
        std::optional<std::optional<double>> mouse;
        if (const Json* m = Field(p, "mouseMultiplier")) {
            if (m->is_null())
                mouse = std::optional<double>();
            else {
                auto value = first_run::ParseMouseMultiplier(m->is_string() ? m->get<std::string>() : std::string());
                if (!value) Throw(ErrorKind::Argument, "Enter a number from 0.001 to 0.1.");
                mouse = value;
            }
        }
        std::optional<int> fps;
        if (const Json* f = Field(p, "fpsLimit"); f && !f->is_null()) {
            std::string text = f->is_number_integer() ? std::to_string(f->get<int64_t>())
                               : f->is_string()       ? f->get<std::string>()
                                                      : std::string("x");
            if (Trim(text) == "0")
                fps = 0;
            else if (auto value = first_run::ParseFpsLimit(text))
                fps = *value;
            else
                Throw(ErrorKind::Argument, "Enter a whole number from 30 to 1000.");
        }
        const DisplayChange display = ParseDisplayChange(p);
        const std::optional<bool> vulkan = GetBool(p, "vulkan");
        if (vulkan && !target->vulkanExe) Throw(ErrorKind::Argument, "This game has no Vulkan version.");
        const bool vulkanAsked = GetBool(p, "vulkanAsked").value_or(false);
        SavePrefs([&](Preferences& prefs) {
            auto& season = prefs.seasons[target->id];
            if (vulkan) season.vulkan = *vulkan;
            if (vulkan || vulkanAsked) season.vulkanAsked = true;
            if (mouse) season.mouseMultiplier = *mouse;
            if (fps) season.fpsLimit = *fps;
            if (display.windowMode) season.windowMode = *display.windowMode;
            if (display.resolution) season.resolution = *display.resolution;
        });
        return Snapshot();
    });
    s.On("seasons.play", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        std::string which = Str(p, "season").value_or("");
        if (which == seasons::Current || !seasons::Find(which)) Throw(ErrorKind::Argument, "Unknown season.");
        if (mode_ == StartMode::Preview) Throw(ErrorKind::InvalidOperation, "Not in a preview.");
        auto list = api_->Seasons(accounts_->Session(id, cancel), cancel);
        if (!list) Throw(ErrorKind::InvalidOperation, "Seasons aren't available right now.");
        bool access = false;
        for (auto& s : seasons::Parse(*list))
            if (s.id == which) access = s.access;
        if (!access) Throw(ErrorKind::InvalidOperation, "Not open yet.");
        if (which == sl_play::Season) return PlaySeason(id, sl_play::ShadowLegacyRules(), cancel);
        if (which == sl_play::WhiteNoiseRules().season) return PlaySeason(id, sl_play::WhiteNoiseRules(), cancel);
        Throw(ErrorKind::InvalidOperation, "Not open yet.");
    });

    s.On("home.extras", [this](const Json& p, const CancelToken& cancel) -> Json {
        Json out = {{"matches", nullptr}};
        auto id = GetGuid(p, "id");
        if (mode_ == StartMode::Preview || !id) return out;
        try {
            out["matches"] = api_->RecentMatches(*id, cancel, Str(p, "season").value_or(""));
        } catch (const Error& e) {
            if (e.kind == ErrorKind::Canceled) throw;
        }
        return out;
    });
    s.On("leaderboard.top", [this](const Json& p, const CancelToken& cancel) -> Json {
        if (mode_ == StartMode::Preview) {
            Json sample;
            {
                std::lock_guard lock(sessionMutex_);
                sample = previewLeaderboard_;
            }
            if (!sample.is_object()) return {{"loading", true}};
            return sample;
        }
        return api_->Leaderboard(Str(p, "search").value_or(""), cancel, Str(p, "season").value_or(""));
    });
    s.On("motd.get", [this](const Json&, const CancelToken& cancel) -> Json {
        if (mode_ == StartMode::Preview) {
            std::lock_guard lock(sessionMutex_);
            return previewMotd_;
        }
        return AccountClient::Motd(*WinHttp(), settings::String("websiteUrl").value_or(""), cancel);
    });

    s.On("chat.state", [this](const Json& p, const CancelToken&) -> Json {
        Guid id = RequireId(p);
        if (mode_ == StartMode::Preview)
            return {{"id", id.D()}, {"available", false}, {"connected", false}, {"friends", Json::array()}};
        Json state = Chat(id).State();
        state["id"] = id.D();
        return state;
    });
    s.On("chat.history", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        auto before = GetInt(p, "before");
        return Chat(id).History(Str(p, "with").value_or(""), before && *before > 0 ? before : std::nullopt, cancel);
    });
    s.On("chat.send", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        std::string text = Str(p, "text").value_or("");
        if (text.size() > ChatClient::MaxText * 4) Throw(ErrorKind::Argument, "That message is too long.");
        return Chat(id).Send(Str(p, "to").value_or(""), text, cancel);
    });
    s.On("chat.read", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        Chat(id).Read(Str(p, "with").value_or(""), GetInt(p, "upTo").value_or(0), cancel);
        return nullptr;
    });
    s.On("chat.notify", [this](const Json& p, const CancelToken&) -> Json {
        if (Prefs().messageNotifications) Notify(Str(p, "title").value_or(""), Str(p, "text").value_or(""));
        return nullptr;
    });

    s.On("game.play", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        auto step = [this](const std::string& title, const std::string& detail) {
            shell_->Emit("play.step", {{"title", title}, {"detail", detail}});
        };
        auto account = accounts_->Find(id);
        if (!account) Throw(ErrorKind::InvalidOperation, "Unknown account.");
        try {
            step("Checking your account", "Confirming " + account->displayName + " with RWND...");
            fs::path source = FullPath(Trim(Prefs().gamePath));
            {
                std::vector<fs::path> seasons;
                {
                    std::lock_guard lock(seasonRootMutex_);
                    seasons = seasonRoots_;
                }
                bool seasonRunning = false;
                for (auto& season : seasons) try {
                        seasonRunning = seasonRunning || GameInstanceGuard::Running(season).contains(id);
                    } catch (const Error&) {
                    }
                if (seasonRunning)
                    Throw(ErrorKind::InvalidOperation, "Close " + account->displayName + "'s game first.");
            }
            int port = GameInstanceGuard::CheckAndChoosePort(Instances(), id, source);
            LoginSession login = accounts_->Session(id, cancel);
            PlayerProfile profile = api_->Me(login, cancel);
            if (profile.id != id)
                Throw(ErrorKind::InvalidData, "The account profile does not match the selected account.");
            shell_->Emit("play.profile", profile.ToJson());
            auto devices = profile.deviceIdentity
                               ? device_identity::Begin(device_identity::ParseExtra(profile.deviceKinds))
                               : nullptr;
            play_content::LiveAnswer outbreakAnswer = OutbreakAnswer(login, cancel);
            bool outbreakOn = outbreakAnswer.on;
            bool outbreakPending = false;
            if (outbreakOn && (outbreakInstalling_ || !outbreak::Ready())) {
                if (api_->NeedsInvite(login, cancel))
                    Throw(ErrorKind::InvalidOperation, AccountClient::InviteOnlyMessage);
                outbreakOn = false;
                outbreakPending = true;
            }
            AccountManager* manager = accounts_.get();
            PatchFiles::Configure(api_->ApiBaseUrl(),
                                  [manager, id](const CancelToken& c) { return manager->Session(id, c).token; });
            game_dlls::RemoveDownloads(InstanceFolders::DataDirectory());
            fs::path root;
            bool prepared = false;
            std::vector<std::wstring> arguments;
            std::shared_lock playing(retention::PlayLock());
            std::vector<std::pair<std::wstring, std::wstring>> environment;
            if (!prepared) {
                step("Preparing game folder",
                     "Linking " + profile.displayName + "'s copy. The first launch can take a minute.");
                root = InstanceFolders::Prepare(source, Instances(), id);
            }
            try {
                first_run::LinkIntoCopy(root, source, first_run::ParseSize(Prefs().downloadSize));
            } catch (const Error& e) {
                if (e.kind == ErrorKind::Canceled) throw;
            }
            RefreshLogKey(root, login, cancel);
            log_vault::Seal(root, "leftover");
            HANDLE gate =
                CreateFileW(LongPath(root / (L"." + season_names::Name(root, season_names::LaunchLock))).c_str(),
                            GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, 0, nullptr);
            if (gate == INVALID_HANDLE_VALUE) ThrowLastError("Another launch is using this account's game copy");
            struct Gate {
                HANDLE h;
                ~Gate() { CloseHandle(h); }
            } gateHolder{gate};
            retention::CleanCopy(root, crash_reports::NeededBundles(CrashQueueDirectory()));
            if (!prepared) {
                step(play_content::VerifyingStep, play_content::VerifyingDetail);
                play_content::ContentLog content;
                content.Line("play launcher=" + DisplayVersion() + " outbreak=" +
                             (outbreakOn        ? "yes"
                              : outbreakPending ? "pending"
                                                : "no") +
                             " source=" + play_content::SourceName(outbreakAnswer.source) +
                             " checks=" + std::to_string(outbreakAnswer.attempts) +
                             (outbreakAnswer.last.empty() ? "" : " last=" + outbreakAnswer.last));
                content.Line(play_content::SaveFolderLine(root));
                play_content::Outcome outcome;
                try {
                    outcome =
                        play_content::Prepare(outbreakOn, play_content::RealSteps(root, source, step, cancel), content);
                } catch (const Error& e) {
                    content.Line("launch=failed step error " + play_content::ErrorText(e));
                    content.Write(root);
                    throw;
                }
                content.Write(root);
                if (!outcome.launch) {
                    log_vault::Seal(root, "content-refused");
                    Throw(ErrorKind::InvalidOperation, play_content::RepairMessage);
                }
            }
            auto refuseIfBlocked = [&](const char* when, std::optional<uint32_t> exitCode = std::nullopt) {
                auto file = app_control::Refused(root);
                if (!file && exitCode != app_control::PolicyViolation) return;
                auto state = app_control::SmartAppControlState();
                play_content::ContentLog blocked;
                blocked.Line(std::string("launch=blocked app-control ") + when + " file=" + file.value_or("unknown") +
                             " sac=" + (state ? std::to_string(*state) : "none"));
                blocked.Write(root);
                log_vault::Seal(root, "launch-blocked", exitCode);
                Throw(ErrorKind::InvalidOperation, app_control::Message(state));
            };
            refuseIfBlocked("before-start");
            {
                play_content::ContentLog saveLog;
                saveLog.Line(save_recovery::BeforeRun(root, save_recovery::Clock::now()));
                saveLog.Write(root);
            }
            {
                Preferences prefs = Prefs();
                first_run::Size size = first_run::ParseSize(prefs.downloadSize);
                bool settingsBlocked = false;
                const fs::path settingsIni = season_ini::InUse(id.D());
                if (const std::string line = season_ini::BeforePlay(
                        settingsIni, season_ini::CopiesFolder(InstanceFolders::DataDirectory(), id.D()), "parabellum");
                    !line.empty()) {
                    play_content::ContentLog copyLog;
                    copyLog.Line(line);
                    copyLog.Write(root);
                }
                if (size != first_run::Size::Full || prefs.mouseMultiplier || prefs.fpsLimit || prefs.windowMode ||
                    prefs.resolution) {
                    try {
                        std::string before = FileExists(settingsIni) ? ReadAllText(settingsIni) : std::string();
                        const std::string capped = first_run::CapTexturePreset(before, size);
                        std::string after = capped;
                        if (prefs.mouseMultiplier)
                            after = first_run::SetIniValue(after, "INPUT", "MouseSensitivityMultiplierUnit",
                                                           first_run::FormatMouseMultiplier(*prefs.mouseMultiplier));
                        if (prefs.fpsLimit)
                            after =
                                first_run::SetIniValue(after, "DISPLAY", "FPSLimit", std::to_string(*prefs.fpsLimit));
                        after = first_run::ApplyDisplay(after, prefs.windowMode, prefs.resolution);
                        if (after != before && !first_run::WriteGameSettings(settingsIni, after))
                            settingsBlocked = capped != before;
                    } catch (const Error& e) {
                        if (e.kind == ErrorKind::Canceled) throw;
                    }
                }
                if (settingsBlocked) Throw(ErrorKind::InvalidOperation, first_run::SettingsBlockedMessage);
            }
            if (auto key = Prefs().overlayKey) {
                try {
                    overlay_key::Apply(root, *key);
                } catch (const Error& e) {
                    if (e.kind == ErrorKind::Canceled) throw;
                }
            }
            step("Starting Parabellum", "Waiting for the game to connect to RWND...");
            LaunchTicket ticket = api_->Ticket(login, cancel, device_identity::Finish(devices, 5000));
            StartedGame game;
            try {
                game = game_launcher::Start(root, profile, ticket.ticket, api_->ApiBaseUrl(), port, cancel, arguments,
                                            environment);
            } catch (const game_launcher::ExitedBeforeConnection& e) {
                refuseIfBlocked("exit", e.code);
                if (e.code >= 0x0AC00001u && e.code <= 0x0AC00003u) {
                    log_vault::Seal(root, "anticheat-missing", e.code);
                    Throw(ErrorKind::InvalidOperation,
                          "RWND protection is missing or damaged. Restart RWND and press Play again.");
                }
                if (crash_reports::UnexpectedExit(e.code, FileExists(root / log_vault::DumpName)))
                    QueueGameCrash(id, profile.displayName, root, e.code);
                else
                    LaunchFailed(id, profile.displayName, root, e.code, false);
                throw;
            } catch (const Error& e) {
                LaunchFailed(id, profile.displayName, root, std::nullopt, e.kind == ErrorKind::Canceled);
                throw;
            } catch (...) {
                log_vault::Seal(root, "launch-failed");
                throw;
            }
            playing.unlock();
            std::thread([this, game, id, name = profile.displayName, root] {
                Observe(game.process, id, name, game.sessionId, root);
            }).detach();
            return {{"displayName", profile.displayName}};
        } catch (const Error& e) {
            if (IsDiskFull(e)) Throw(e.kind, play_content::DiskFullMessage, e.status);
            if (e.kind == ErrorKind::Http && (e.status == 401 || e.status == 403)) {
                accounts_->Invalidate(id);
                ThrowLoginRequired();
            }
            throw;
        }
    });
#ifndef RWND_RELEASE
    s.On("dev.prepare", [this](const Json& p, const CancelToken& cancel) -> Json {
        Guid id = RequireId(p);
        fs::path source = FullPath(Trim(Prefs().gamePath));
        accounts_->Session(id, cancel);
        AccountManager* manager = accounts_.get();
        PatchFiles::Configure(api_->ApiBaseUrl(),
                              [manager, id](const CancelToken& c) { return manager->Session(id, c).token; });
        int64_t started = UtcNowTicks();
        fs::path root = InstanceFolders::Prepare(source, Instances(), id);
        port_installer::Install(root);
        Json hashes = Json::object();
        for (auto name :
             {L"rewind.dll", L"defaultargs.dll", L"uplay_r1_loader64.dll", L"steam_api64.dll", L"rwnd_overlay.dll", L"rwnd_ac.dll"})
            if (FileExists(root / name)) hashes[Narrow(name)] = Sha256File(root / name);
        return {{"root", Narrow(root.wstring())},
                {"seconds", (UtcNowTicks() - started) / TicksPerSecond},
                {"hashes", hashes}};
    });
#endif
    s.On("game.stop", [this](const Json& p, const CancelToken&) -> Json {
        Guid id = RequireId(p);
        auto running = Running();
        if (auto game = running.find(id); game != running.end()) GameInstanceGuard::Stop(game->second);
        return nullptr;
    });

    s.On("prefs.update", [this](const Json& p, const CancelToken&) -> Json {
        std::optional<std::optional<double>> mouse;
        if (const Json* m = Field(p, "mouseMultiplier")) {
            if (m->is_null())
                mouse = std::optional<double>();
            else {
                auto value = first_run::ParseMouseMultiplier(m->is_string() ? m->get<std::string>() : std::string());
                if (!value) Throw(ErrorKind::Argument, "Enter a number from 0.001 to 0.1.");
                mouse = value;
            }
        }
        std::optional<int> fps;
        if (const Json* f = Field(p, "fpsLimit"); f && !f->is_null()) {
            std::string text = f->is_number_integer() ? std::to_string(f->get<int64_t>())
                               : f->is_string()       ? f->get<std::string>()
                                                      : std::string("x");
            if (Trim(text) == "0")
                fps = 0;
            else if (auto value = first_run::ParseFpsLimit(text))
                fps = *value;
            else
                Throw(ErrorKind::Argument, "Enter a whole number from 30 to 1000.");
        }
        const DisplayChange display = ParseDisplayChange(p);
        std::optional<std::string> overlayKey;
        if (const Json* k = Field(p, "overlayKey"); k && !k->is_null())
            overlayKey = k->is_string() ? k->get<std::string>() : std::string();
        const Json* tracker = Field(p, "tracker");
        auto keysAndAddons = [&](Preferences& prefs) {
            if (overlayKey) prefs.SetOverlayKey(*overlayKey);
            if (tracker) prefs.ChangeTracker(*tracker);
        };
        {
            Preferences tried = Prefs();
            keysAndAddons(tried);
        }
        SavePrefs([&](Preferences& prefs) {
            keysAndAddons(prefs);
            if (mouse) prefs.mouseMultiplier = *mouse;
            if (fps) prefs.fpsLimit = *fps;
            if (display.windowMode) prefs.windowMode = *display.windowMode;
            if (display.resolution) prefs.resolution = *display.resolution;
            if (auto v = GetBool(p, "friendNotifications")) prefs.friendNotifications = *v;
            if (auto v = GetBool(p, "messageNotifications")) prefs.messageNotifications = *v;
            if (auto v = GetBool(p, "keepInTray")) prefs.keepInTray = *v;
            if (auto v = GetBool(p, "updateNotifications")) prefs.updateNotifications = *v;
            if (auto v = GetBool(p, "setupSkipped")) prefs.setupSkipped = *v;
        });
        return Snapshot();
    });
    s.On("startup.get", [](const Json&, const CancelToken&) -> Json {
        bool installed = Installation::IsReleaseBuild() && Installation::IsInstalledHere();
        return {{"available", installed}, {"enabled", installed && Installation::StartsWithWindows()}};
    });
    s.On("startup.set", [](const Json& p, const CancelToken&) -> Json {
        try {
            Installation::SetStartsWithWindows(Bool(p, "enabled"));
        } catch (const Error& e) {
            if (e.kind != ErrorKind::UnauthorizedAccess) throw;
            Throw(ErrorKind::UnauthorizedAccess, "Windows didn't allow changing startup apps.");
        }
        return {{"enabled", Installation::StartsWithWindows()}};
    });
    s.On("uninstall.start", [this](const Json&, const CancelToken&) -> Json {
        process::Start(Installation::InstalledExe(),
                       {L"--after", std::to_wstring(GetCurrentProcessId()), L"--uninstall"}, ExeDirectory());
        PostToUi([this] { Quit(); });
        return nullptr;
    });
    s.On("uninstall.items", [this](const Json&, const CancelToken&) -> Json {
        if (mode_ == StartMode::Preview) return {{"items", Json::array()}, {"running", false}};
        auto items = UninstallItems(uninstall_pick::SystemGuard());
        Json list = Json::array();
        std::vector<fs::path> folders;
        for (auto& item : items) {
            list.push_back({{"id", item.id},
                            {"name", item.name},
                            {"path", Narrow(item.path.wstring())},
                            {"bytes", item.bytes},
                            {"blocked", item.blocked.empty() ? Json(nullptr) : Json(item.blocked)}});
            if (item.id != "launcher") folders.push_back(item.path);
        }
        bool running = !Running().empty();
        try {
            running = running || uninstall_pick::GameRunsIn(folders);
        } catch (const Error&) {
        }
        return {{"items", list}, {"running", running}};
    });
    s.On("uninstall.run", [this](const Json& p, const CancelToken&) -> Json {
        if (mode_ == StartMode::Preview) Throw(ErrorKind::InvalidOperation, "Not in a preview.");
        std::set<std::string> picked;
        if (p.contains("items") && p["items"].is_array())
            for (auto& id : p["items"])
                if (id.is_string()) picked.insert(id.get<std::string>());
        if (picked.empty()) Throw(ErrorKind::Argument, "Pick something to uninstall.");
        if (SteamDownloadRunning() || task_.exchange(true))
            Throw(ErrorKind::InvalidOperation, "Wait for the current task to finish.");
        struct Task {
            Controller* c;
            ~Task() { c->task_ = false; }
        } task{this};
        auto items = UninstallItems(uninstall_pick::SystemGuard());
        std::vector<uninstall_pick::Item*> chosen;
        std::vector<fs::path> folders;
        for (auto& id : picked) {
            auto it =
                std::find_if(items.begin(), items.end(), [&](const uninstall_pick::Item& i) { return i.id == id; });
            if (it == items.end()) Throw(ErrorKind::InvalidOperation, "The list changed. Open Uninstall again.");
            if (!it->blocked.empty()) Throw(ErrorKind::InvalidOperation, it->name + ": " + it->blocked);
            chosen.push_back(&*it);
            if (it->id != "launcher") folders.push_back(it->path);
        }
        if (!Running().empty() || uninstall_pick::GameRunsIn(folders))
            Throw(ErrorKind::InvalidOperation, "Close the game first.");
        busy_ = true;
        struct Idle {
            Controller* c;
            ~Idle() { c->busy_ = false; }
        } idle{this};
        int64_t freed = 0;
        bool launcher = false;
        for (auto* item : chosen) {
            if (item->id == "launcher") {
                launcher = true;
                continue;
            }
            freed += first_run::Uninstall(item->plan).bytes;
            if (item->id == seasons::Current)
                SavePrefs([](Preferences& prefs) {
                    prefs.gamePath.clear();
                    prefs.gameSetupFor.reset();
                    prefs.downloadStop.reset();
                });
            else
                SavePrefs([id = item->id](Preferences& prefs) {
                    auto& s = prefs.seasons[id];
                    s.gamePath.clear();
                    s.steamDownloadFolder.reset();
                });
        }
        if (launcher && Installation::IsReleaseBuild() && Installation::IsInstalledHere()) {
            process::Start(Installation::InstalledExe(),
                           {L"--after", std::to_wstring(GetCurrentProcessId()), L"--uninstall", L"--picked"},
                           ExeDirectory());
            PostToUi([this] { Quit(); });
        }
        return {{"freed", freed}, {"launcher", launcher}};
    });

    s.On("gameSetup.verify", [this](const Json& p, const CancelToken& cancel) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("gameSetup.verify", *target, p, cancel);
        BuildCheck result = game_build::Verify(Widen(Str(p, "folder").value_or("")), cancel);
        fs::path full;
        try {
            full = FullPath(TrimW(Widen(Str(p, "folder").value_or(""))));
        } catch (const Error&) {
        }
        bool unfinished = false;
        try {
            unfinished = !full.empty() && DirExists(full / L".DepotDownloader");
        } catch (const Error&) {
        }
        auto stop = first_run::StopFor(Prefs().downloadStop, full);
        std::string kind = first_run::CheckKind(result, unfinished, stop);
        Json out = {
            {"ok", result.ok}, {"title", result.title}, {"reason", result.reason}, {"folder", nullptr}, {"kind", kind}};
        if (kind == "partial") {
            out["stopTitle"] = first_run::StopTitle;
            out["stopReason"] = first_run::StopReason(stop, SteamDownloadRunning());
        }
        if (result.ok) out["folder"] = Narrow(full.wstring());
        if (result.ok && stop && stop->kind != "done" && !SteamDownloadRunning()) try {
                SavePrefs([](Preferences& prefs) {
                    if (prefs.downloadStop) {
                        prefs.downloadStop->kind = "done";
                        prefs.downloadStop->text.clear();
                    }
                });
            } catch (const Error&) {
            }
        return out;
    });
    s.On("gameSetup.finish", [this](const Json& p, const CancelToken&) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("gameSetup.finish", *target, p, CancelToken::None());
        std::string folder = Str(p, "folder").value_or("");
        SavePrefs([&](Preferences& prefs) {
            auto unfinished = prefs.steamDownloadFolder;
            prefs.gamePath = folder;
            prefs.gameSetupFor = Preferences::SetupKey();
            prefs.steamDownloadFolder = unfinished && IEquals(FullPath(Widen(*unfinished)).wstring(), Widen(folder))
                                            ? std::nullopt
                                            : unfinished;
        });
        return Snapshot();
    });
    s.On("gameSetup.detect", [this](const Json& p, const CancelToken& cancel) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("gameSetup.detect", *target, p, cancel);
        Preferences prefs = Prefs();
        auto candidates = first_run::FolderCandidates(prefs.gamePath, prefs.steamDownloadFolder,
                                                      DefaultDownloadFolder(), first_run::FixedDriveRoots());
        auto found = first_run::DetectGameFolder(
            candidates, [&cancel](const fs::path& folder) { return game_build::Verify(folder.wstring(), cancel).ok; });
        return {{"folder", found ? Json(Narrow(found->wstring())) : Json(nullptr)}};
    });
    s.On("gameFiles.verify", [this](const Json& p, const CancelToken& cancel) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("gameFiles.verify", *target, p, cancel);
        std::string folder = Str(p, "folder").value_or(Prefs().gamePath);
        fs::path root = FullPath(TrimW(Widen(folder)));
        auto report = game_files::Verify(
            root, Instances(),
            [this](const std::string& stage, std::optional<double> fraction, const std::string& detail) {
                shell_->Emit(
                    "gameFiles.progress",
                    {{"stage", stage}, {"fraction", fraction ? Json(*fraction) : Json(nullptr)}, {"detail", detail}});
            },
            cancel,
            [size = first_run::ParseSize(Prefs().downloadSize)](std::wstring_view path) {
                return first_run::LeftOut(path, size);
            });
        Json problems = Json::array();
        for (auto& problem : report.folder) problems.push_back({{"path", problem.path}, {"issue", problem.issue}});
        return {{"folder", Narrow(root.wstring())},
                {"checked", report.checked},
                {"problems", problems},
                {"copies", report.copies.copies},
                {"fixed", report.copies.fixed},
                {"fixedFiles", report.copies.fixedFiles}};
    });
    s.On("gameFiles.uninstall", [this](const Json& p, const CancelToken&) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("gameFiles.uninstall", *target, p, CancelToken::None());
        if (task_.exchange(true) || SteamDownloadRunning())
            Throw(ErrorKind::InvalidOperation, "Wait for the current task to finish.");
        struct Task {
            Controller* c;
            ~Task() { c->task_ = false; }
        } task{this};
        if (!Running().empty()) Throw(ErrorKind::InvalidOperation, "Close the game first.");
        std::string path = Prefs().gamePath;
        fs::path game = path.empty() ? fs::path() : FullPath(TrimW(Widen(path)));
        std::vector<fs::path> roots = {Instances(), fs::path(InstanceFolders::DataDirectory()) / L"Instances"};
#ifdef RWND_RELEASE
        const bool gameFolder = first_run::FreesGameFolder(true, false);
#else
        const bool gameFolder = first_run::FreesGameFolder(false, settings::Env(L"RWND_DEV_DATA_DIR").has_value());
#endif
        auto plan = first_run::UninstallFiles(game, roots, fs::path(InstanceFolders::StorageDirectory()) / L"Content",
                                              gameFolder);
        if (!Bool(p, "confirm"))
            return {{"result", "confirm"}, {"bytes", first_run::FreedBytes(plan.files)}, {"gameFolder", gameFolder}};
        busy_ = true;
        struct Idle {
            Controller* c;
            ~Idle() { c->busy_ = false; }
        } idle{this};
        auto freed = first_run::Uninstall(plan);
        SavePrefs([](Preferences& prefs) {
            prefs.gamePath.clear();
            prefs.gameSetupFor.reset();
            prefs.downloadStop.reset();
        });
        InstanceFolders::SetGameFolder(L"");
        return {{"result", "removed"}, {"freed", freed.bytes}, {"removed", freed.removed}};
    });
    s.On("gameFiles.move", [this](const Json& p, const CancelToken& cancel) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("gameFiles.move", *target, p, cancel);
        Throw(ErrorKind::InvalidOperation, "Not available for Para Bellum.");
    });
    s.On("gameFiles.setSize", [this](const Json& p, const CancelToken& cancel) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("gameFiles.setSize", *target, p, cancel);
        fs::path game = FullPath(TrimW(Widen(Prefs().gamePath)));
        if (Prefs().gamePath.empty() || !DirExists(game))
            Throw(ErrorKind::InvalidOperation, "The game folder isn't there. Choose it again.");
        if (!Running().empty()) Throw(ErrorKind::InvalidOperation, "Close the game first.");
        first_run::Size from = first_run::ParseSize(Prefs().downloadSize),
                        to = first_run::ParseSize(Str(p, "size").value_or(""));
        std::vector<fs::path> roots = {Instances(), fs::path(InstanceFolders::DataDirectory()) / L"Instances"};
        if (static_cast<int>(to) >= static_cast<int>(from)) {
#ifdef RWND_RELEASE
            constexpr bool release = true;
            constexpr bool devData = false;
#else
            constexpr bool release = false;
            const bool devData = settings::Env(L"RWND_DEV_DATA_DIR").has_value();
#endif
            const bool gameFolder = first_run::FreesGameFolder(release, devData);
            auto files = first_run::SwitchDownFiles(game, roots, to, gameFolder);
            if (!Bool(p, "confirm"))
                return {{"result", "confirm"}, {"bytes", first_run::FreedBytes(files)}, {"gameFolder", gameFolder}};
            auto freed = first_run::RemoveFiles(files);
            SavePrefs([to](Preferences& prefs) { prefs.downloadSize = first_run::SizeName(to); });
            return {{"result", "switched"}, {"freed", freed.bytes}, {"removed", freed.removed}};
        }
        auto missing = first_run::MissingFiles(game, game_files::ManifestFor(game), to);
        int64_t needed = 0;
        for (auto& e : missing) needed += static_cast<int64_t>(e.size);
        if (!missing.empty()) {
            if (!Bool(p, "steam")) return {{"result", "steam"}, {"bytes", needed}};
            bool qr = Bool(p, "qr");
            std::optional<std::string> user = qr ? std::nullopt : std::optional(Trim(Str(p, "user").value_or("")));
            if (user && user->empty()) Throw(ErrorKind::Argument, "Enter your Steam account name.");
            ULARGE_INTEGER freeBytes{};
            GetDiskFreeSpaceExW(PathRoot(game).c_str(), &freeBytes, nullptr, nullptr);
            if (needed > static_cast<int64_t>(freeBytes.QuadPart))
                Throw(ErrorKind::Argument, "Not enough space on " + DriveText(PathRoot(game)) + ". The textures need " +
                                               Gigabytes(needed) + ".");
            SteamJob job = SteamJob::ParaBellum();
            job.fileList = fs::path(InstanceFolders::DataDirectory()) / L"steam-switch-filelist.txt";
            CreateDirectories(job.fileList->parent_path());
            WriteAllText(*job.fileList, first_run::MissingFileList(missing));
            SteamDownload download;
            WireSteam(download);
            LogSteamLines(download, game);
            {
                std::lock_guard lock(steamMutex_);
                download_ = &download;
            }
            struct Clear {
                Controller* c;
                ~Clear() {
                    std::lock_guard lock(c->steamMutex_);
                    c->download_ = nullptr;
                }
            } clear{this};
            busy_ = true;
            struct Idle {
                Controller* c;
                ~Idle() { c->busy_ = false; }
            } idle{this};
            download.Run(job, user, Str(p, "password"), game, Bool(p, "remember"), cancel);
        }
        first_run::LinkIntoCopies(game, roots, to);
        for (auto& account : accounts_->Entries()) {
            try {
                const std::string player = account.playerId.D();
                const fs::path ini = season_ini::FileOf(
                    season_ini::InUse(player), season_ini::CopiesFolder(InstanceFolders::DataDirectory(), player),
                    "parabellum");
                if (!FileExists(ini)) continue;
                std::string before = ReadAllText(ini), after = first_run::LiftTexturePreset(before, from, to);
                if (after != before) first_run::WriteGameSettings(ini, after);
            } catch (const Error&) {
            }
        }
        SavePrefs([to](Preferences& prefs) { prefs.downloadSize = first_run::SizeName(to); });
        return {{"result", missing.empty() ? "switched" : "downloaded"}};
    });
    s.On("gameFiles.sizes", [this](const Json& p, const CancelToken& cancel) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("gameFiles.sizes", *target, p, cancel);
        Json out = Json::object();
        for (auto size : {first_run::Size::Full, first_run::Size::Medium, first_run::Size::Small})
            out[first_run::SizeName(size)] =
                game_build::SteamBytes - first_run::LeftOutBytes(game_files::Manifest(), size);
        return out;
    });
    s.On("gameSetup.resolveDownload", [this](const Json& p, const CancelToken& cancel) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("gameSetup.resolveDownload", *target, p, cancel);
        try {
            return DownloadTargetJson(ResolveDownloadTarget(Widen(Str(p, "folder").value_or(""))),
                                      mode_ == StartMode::Preview);
        } catch (const Error&) {
            return {{"target", nullptr}};
        }
    });
    s.On("steam.download", [this](const Json& p, const CancelToken& cancel) -> Json {
        if (auto target = SeasonTarget(p)) return SeasonCall("steam.download", *target, p, cancel);
        bool qr = Bool(p, "qr");
        std::optional<std::string> user = qr ? std::nullopt : std::optional(Trim(Str(p, "user").value_or("")));
        std::optional<std::string> password = Str(p, "password");
        fs::path target;
        try {
            target = ResolveDownloadTarget(Widen(Str(p, "folder").value_or("")));
        } catch (const Error&) {
            Throw(ErrorKind::Argument, "Choose a valid download folder.");
        }
        if (user && user->empty()) Throw(ErrorKind::Argument, "Enter your Steam account name.");
        const std::string typed = password.value_or("");
        auto run = [&]() -> Json {
            fs::path drive = PathRoot(target);
            if (std::string problem = InstanceFolders::DriveProblem(target); !problem.empty())
                Throw(ErrorKind::Argument, problem);
            bool repair = Bool(p, "repair");
            if (!repair && DirExists(target) && FileExists(target / L"RainbowSix.exe") &&
                game_build::Verify(target.wstring()).ok) {
                if (first_run::StopFor(Prefs().downloadStop, target)) RememberDownload(target, "done");
                return {{"result", "alreadyGood"}, {"target", Narrow(target.wstring())}};
            }
            first_run::Size size =
                first_run::ParseSize(repair ? Prefs().downloadSize : Str(p, "size").value_or(Prefs().downloadSize));
            int64_t needed = game_build::SteamBytes - first_run::LeftOutBytes(game_files::Manifest(), size) -
                             static_cast<int64_t>(FolderBytes(target));
            ULARGE_INTEGER freeBytes{};
            GetDiskFreeSpaceExW(drive.c_str(), &freeBytes, nullptr, nullptr);
            int64_t free = static_cast<int64_t>(freeBytes.QuadPart);
            if (needed > free)
                Throw(ErrorKind::Argument, "Not enough space on " + DriveText(drive) + ". The download needs " +
                                               Gigabytes(needed) + " more and " + Gigabytes(free) + " is free.");
            if (!repair)
                SavePrefs([&](Preferences& prefs) {
                    prefs.steamDownloadFolder = Narrow(target.wstring());
                    prefs.downloadSize = first_run::SizeName(size);
                });
            shell_->Emit("steam.started", {{"target", Narrow(target.wstring())}});
            RememberDownload(target, "running", repair ? "repair" : "");
            SteamDownload download;
            WireSteam(download);
            LogSteamLines(download, target);
            {
                std::lock_guard lock(steamMutex_);
                download_ = &download;
            }
            struct Clear {
                Controller* c;
                ~Clear() {
                    std::lock_guard lock(c->steamMutex_);
                    c->download_ = nullptr;
                }
            } clear{this};
            try {
                if (!repair) FirstRunOutbreak(download, user, password, Bool(p, "remember"), target, needed, cancel);
                download.Run(GameJob(size), user, password, target, Bool(p, "remember"), cancel);
            } catch (const Error& e) {
                if (e.kind == ErrorKind::Canceled && !closing_.Token().IsCanceled()) {
                    bool partial = DirExists(target / L".DepotDownloader");
                    if (!DirExists(target) || IsDirectoryEmpty(target)) {
                        if (DirExists(target)) RemoveDirectoryW(LongPath(target).c_str());
                        SavePrefs([](Preferences& prefs) {
                            prefs.steamDownloadFolder.reset();
                            prefs.downloadStop.reset();
                        });
                        download_log::Append(download_log::File(), download_log::Line(UtcNowTicks(), "stopped by you",
                                                                                      target, "nothing downloaded"));
                        return {{"result", "cancelledEmpty"}, {"target", Narrow(target.wstring())}, {"partial", false}};
                    }
                    RememberDownload(target, "stopped");
                    return {{"result", "paused"}, {"target", Narrow(target.wstring())}, {"partial", partial}};
                }
                if (e.kind == ErrorKind::Http && e.status == 0)
                    Throw(ErrorKind::Http,
                          "Couldn't get the Steam downloader from GitHub. Check your connection and try again.");
                if (e.kind == ErrorKind::Http)
                    Throw(ErrorKind::Http,
                          "Couldn't get the Steam downloader from GitHub. Check your connection and try again.",
                          e.status);
                if (e.kind == ErrorKind::Canceled) throw;
                Throw(e.kind, download.Redact(e.what()), e.status);
            }
            RememberDownload(target, "done");
            return {{"result", "done"},
                    {"target", Narrow(target.wstring())},
                    {"partial", DirExists(target / L".DepotDownloader")}};
        };
        try {
            return run();
        } catch (const Error& e) {
            if (e.kind != ErrorKind::Canceled)
                RememberDownload(target, "error", download_log::Clean(e.what(), {typed}), e.status);
            throw;
        }
    });
    s.On("outbreak.install", [this](const Json& p, const CancelToken& cancel) -> Json {
        auto id = accounts_->Selected();
        if (!id || !accounts_->CanSignInSilently(*id)) ThrowLoginRequired();
        if (outbreakInstalling_) Throw(ErrorKind::InvalidOperation, "The Outbreak update is already running.");
        bool needsInvite = false;
        try {
            needsInvite = api_->NeedsInvite(accounts_->Session(*id, cancel), cancel);
        } catch (const Error& e) {
            if (e.kind == ErrorKind::Canceled || e.kind == ErrorKind::LoginRequired) throw;
        }
        if (needsInvite) Throw(ErrorKind::InvalidOperation, AccountClient::InviteOnlyMessage);
        if (outbreakInstalling_.exchange(true))
            Throw(ErrorKind::InvalidOperation, "The Outbreak update is already running.");
        struct Done {
            Controller* c;
            ~Done() { c->outbreakInstalling_ = false; }
        } done{this};
        fs::path drive = PathRoot(InstanceFolders::StorageDirectory());
        int64_t needed = outbreak::InstallBytes - outbreak::StoreBytes();
        ULARGE_INTEGER freeBytes{};
        GetDiskFreeSpaceExW(drive.c_str(), &freeBytes, nullptr, nullptr);
        int64_t free = static_cast<int64_t>(freeBytes.QuadPart);
        if (needed > free)
            Throw(ErrorKind::Argument, "Not enough space on " + DriveText(drive) + ". Outbreak needs " +
                                           Gigabytes(needed) + " more and " + Gigabytes(free) + " is free.");
        AccountManager* manager = accounts_.get();
        outbreak::Remote remote{api_->ApiBaseUrl(), [manager, account = *id](const CancelToken& c) {
                                    return manager->Session(account, c).token;
                                }};
        auto progress = [this](const std::string& stage, std::optional<double> fraction, const std::string& detail) {
            shell_->Emit(
                "outbreak.progress",
                {{"stage", stage}, {"fraction", fraction ? Json(*fraction) : Json(nullptr)}, {"detail", detail}});
        };
        if (!Bool(p, "steam"))
            return {{"result", outbreak::Install(nullptr, std::nullopt, std::nullopt, false, remote, progress, cancel)
                                   ? "done"
                                   : "steam"}};
        bool qr = Bool(p, "qr");
        std::optional<std::string> user = qr ? std::nullopt : std::optional(Trim(Str(p, "user").value_or("")));
        if (user && user->empty()) Throw(ErrorKind::Argument, "Enter your Steam account name.");
        SteamDownload download;
        download.onPrompt = [this](const SteamPrompt& prompt) {
            static const char* kinds[] = {"password", "appCode", "emailCode", "mobileApproval"};
            shell_->Emit("steam.prompt", {{"kind", kinds[static_cast<int>(prompt.kind)]},
                                          {"email", prompt.email ? Json(*prompt.email) : Json(nullptr)},
                                          {"retry", prompt.retry}});
        };
        download.onProgress = [progress](const SteamProgress& s) {
            progress(s.stage == "Downloading" ? "Downloading Outbreak" : s.stage, s.fraction, s.detail.value_or(""));
        };
        download.onQrCode = [this](const std::vector<std::vector<bool>>& modules) {
            Json rows = Json::array();
            for (auto& row : modules) {
                std::string line;
                for (bool dark : row) line += dark ? '1' : '0';
                rows.push_back(line);
            }
            shell_->Emit("steam.qr", {{"rows", rows}});
        };
        LogSteamLines(download, fs::path(InstanceFolders::StorageDirectory()) / L"Content");
        {
            std::lock_guard lock(steamMutex_);
            download_ = &download;
        }
        struct Clear {
            Controller* c;
            ~Clear() {
                std::lock_guard lock(c->steamMutex_);
                c->download_ = nullptr;
            }
        } clear{this};
        outbreak::Install(&download, user, Str(p, "password"), Bool(p, "remember"), remote, progress, cancel);
        return {{"result", "done"}};
    });
    s.On("steam.answer", [this](const Json& p, const CancelToken&) -> Json {
        std::lock_guard lock(steamMutex_);
        if (download_) download_->Answer(Str(p, "text").value_or(""));
        return nullptr;
    });

    s.On("update.check", [](const Json&, const CancelToken& cancel) -> Json {
        if (!Installation::IsReleaseBuild() || !Installation::IsInstalledHere()) return nullptr;
        auto release = updater::Check(cancel);
        return release ? Release(*release) : Json(nullptr);
    });
    s.On("update.install", [this](const Json& p, const CancelToken& cancel) -> Json {
        auto release = updater::Check(cancel);
        if (!release) return {{"restarting", false}};
        std::string bearer;
        if (accounts_ && updater::SendsSignIn(release->url)) {
            if (auto id = accounts_->Selected(); id && accounts_->CanSignInSilently(*id)) {
                try {
                    bearer = accounts_->Session(*id, cancel).token;
                } catch (const Error& e) {
                    if (e.kind == ErrorKind::Canceled) throw;
                }
            }
        }
        busy_ = true;
        shell_->Emit("update.downloading", Release(*release));
        try {
            fs::path file = updater::Download(
                *release, [this](double fraction) { shell_->Emit("update.progress", {{"fraction", fraction}}); },
                cancel, nullptr, bearer);
            shell_->Emit("update.progress", {{"fraction", 1.0}, {"restarting", true}});
            updater::ApplyAndRestart(file, Bool(p, "stayInTray"));
        } catch (...) {
            busy_ = false;
            throw;
        }
        PostToUi([this] { Quit(); });
        return {{"restarting", true}};
    });

    s.On(
        "preview.start",
        [this](const Json&, const CancelToken&) -> Json {
            PreviewNext();
            return nullptr;
        },
        true);
    s.On("preview.session", [this](const Json& p, const CancelToken&) -> Json {
        NewSession(static_cast<int>(GetInt(p, "accounts").value_or(0)), Str(p, "gamePath").value_or(""));
        const Json* sample = Field(p, "outbreak");
        previewOutbreak_ = sample && sample->is_object() ? *sample : Json(nullptr);
        previewSteam_ = Bool(p, "steam");
        previewEarlySeasons_ = Bool(p, "earlySeasons");
        if (auto size = Str(p, "downloadSize")) {
            std::lock_guard lock(sessionMutex_);
            prefs_.downloadSize = *size;
        }
        if (auto mouse = GetDouble(p, "mouseMultiplier")) {
            std::lock_guard lock(sessionMutex_);
            prefs_.mouseMultiplier = *mouse;
        }
        if (auto fps = GetInt(p, "fpsLimit")) {
            std::lock_guard lock(sessionMutex_);
            prefs_.fpsLimit = static_cast<int>(*fps);
        }
        if (auto mode = GetInt(p, "windowMode")) {
            std::lock_guard lock(sessionMutex_);
            prefs_.windowMode = static_cast<int>(*mode);
        }
        if (auto res = Str(p, "resolution")) {
            std::lock_guard lock(sessionMutex_);
            prefs_.resolution = *res;
        }
        if (auto key = Str(p, "overlayKey")) {
            std::lock_guard lock(sessionMutex_);
            prefs_.overlayKey = overlay_key::Normalize(*key);
        }
        if (const Json* t = Field(p, "tracker"); t && t->is_object()) {
            std::lock_guard lock(sessionMutex_);
            prefs_.tracker = TrackerPrefs::FromJson(*t);
        }
        {
            const Json* sample = Field(p, "seasonSettings");
            std::lock_guard lock(sessionMutex_);
            prefs_.seasons.clear();
            if (sample && sample->is_object()) prefs_.seasons["shadowlegacy"] = SeasonPrefs::FromJson(*sample);
            if (const Json* wn = Field(p, "whitenoiseSettings"); wn && wn->is_object())
                prefs_.seasons["whitenoise"] = SeasonPrefs::FromJson(*wn);
        }
        {
            const Json* servers = Field(p, "servers");
            std::lock_guard lock(sessionMutex_);
            previewServers_ = servers && servers->is_object() ? AccountClient::ServerChoice(*servers) : Json(nullptr);
        }
        if (auto limit = GetInt(p, "accountLimit")) accounts_->SetLimit(static_cast<int>(*limit));
        {
            const Json* seasons = Field(p, "seasons");
            std::lock_guard lock(sessionMutex_);
            previewSeasons_ = seasons && seasons->is_array() ? *seasons : Json(nullptr);
        }
        {
            const Json* board = Field(p, "leaderboard");
            const Json* motd = Field(p, "motd");
            std::lock_guard lock(sessionMutex_);
            previewLeaderboard_ = board && board->is_object() ? *board : Json(nullptr);
            previewMotd_ = motd && motd->is_object() ? *motd : Json(nullptr);
        }
        return Snapshot();
    });
    s.On(
        "preview.rendered",
        [this](const Json& p, const CancelToken&) -> Json {
            std::string screen = Str(p, "screen").value_or("screen");
            fs::path file = fs::path(previewDirectory_) / (Widen(screen) + L".png");
            shell_->CapturePng(file.wstring(), [this](bool) {
                previewIndex_++;
                PreviewNext();
            });
            return nullptr;
        },
        true);
}

void Controller::LaunchFailed(Guid account, const std::string& name, const fs::path& root, std::optional<uint32_t> code,
                              bool canceled) {
    bool offer = false;
    if (!canceled) {
        std::lock_guard lock(crashMutex_);
        const int64_t now = UtcNowTicks();
        auto last = launchReportOffered_.find(account);
        if (last == launchReportOffered_.end() || now - last->second >= 600 * TicksPerSecond || now < last->second) {
            launchReportOffered_[account] = now;
            offer = true;
        }
    }
    if (offer)
        QueueGameCrash(account, name, root, code, "launch-failed");
    else
        log_vault::Seal(root, "launch-failed", code);
}

void Controller::QueueGameCrash(Guid account, const std::string& name, const fs::path& root,
                                std::optional<uint32_t> code, const std::string& kind) {
    crash_reports::Pending report{Guid::New(), account, name, code, {}, kind};
    auto bundles = log_vault::SealCrash(root, code, kind);
    if (bundles)
        report.bundles = std::move(*bundles);
    else if (kind != "crash")
        return;
    {
        std::lock_guard lock(crashMutex_);
        try {
            crash_reports::Save(CrashQueueDirectory(), report);
        } catch (const Error&) {
            unsavedCrashReports_.emplace(report.id, report);
        }
        crash_reports::Trim(CrashQueueDirectory(), retention::Keep);
    }
    PostToUi([this] {
        if (closing_.Token().IsCanceled()) return;
        shell_->ShowFromTray();
        if (!shell_->IsActive()) {
            FLASHWINFO attention{sizeof(FLASHWINFO), shell_->Hwnd(), FLASHW_TRAY, 3, 0};
            FlashWindowEx(&attention);
        }
    });
    shell_->Emit("game.crashReport", report.ForUi());
}

Json Controller::ResolveCrash(const Json& params, const CancelToken& cancel) {
    auto id = RequireId(params);
    const bool send = Bool(params, "send");

    std::optional<crash_reports::Pending> report;
    const auto directory = CrashQueueDirectory();
    {
        std::lock_guard lock(crashMutex_);
        if (const auto item = unsavedCrashReports_.find(id); item != unsavedCrashReports_.end())
            report = item->second;
        else
            report = crash_reports::Load(directory, id);
        Require(report.has_value() && resolvingCrashReports_.insert(id).second,
                "This crash report is no longer pending.");
    }
    auto release = [&] {
        std::lock_guard lock(crashMutex_);
        resolvingCrashReports_.erase(id);
    };
    try {
        std::optional<std::string> receipt;
        if (send) {
            const auto ui = report->ForUi();
            Require(Bool(ui, "canSend"), "The requested crash report is no longer available.");
            const bool includeDump = Bool(ui, "hasDump");
            const auto& path = includeDump ? report->bundles.withDump : report->bundles.log;
            File file(path, File::Mode::Read, true);
            const uint64_t length = file.Length();
            Require(length > 0 && length <= crash_reports::MaxUpload, "The crash report exceeds the upload limit.");
            std::string body(static_cast<size_t>(length), '\0');
            file.ReadExactly(body.data(), body.size());
            LoginSession login = accounts_->Session(report->account, cancel);
            receipt = api_->SubmitCrashReport(login, std::move(body), cancel);
        }
        {
            std::lock_guard lock(crashMutex_);
            DeleteFileIfExists(directory / (Widen(id.N()) + L".json"));
            unsavedCrashReports_.erase(id);
        }
        release();
        return {{"sent", receipt.has_value()}, {"reportId", receipt ? Json(*receipt) : Json(nullptr)}};
    } catch (...) {
        release();
        throw;
    }
}
void Controller::Observe(void* process, Guid id, std::string displayName, Guid sessionId, fs::path root,
                         bool paraBellum) {
    HANDLE handle = static_cast<HANDLE>(process);
    bool released = false, canceled = false;
    std::optional<uint32_t> exitCode;
    try {
        while (WaitForSingleObject(handle, 1000) == WAIT_TIMEOUT)
            if (closing_.Token().IsCanceled()) {
                canceled = true;
                break;
            }
        if (!canceled) {
            if (DWORD code = 0; GetExitCodeProcess(handle, &code) && code != STILL_ACTIVE) exitCode = code;
            if (paraBellum) {
                std::string route;
                try {
                    if (FileExists(root / L"rewind-native-route.log"))
                        route = ReadAllText(root / L"rewind-native-route.log");
                } catch (...) {
                }
                const bool abnormal = crash_reports::UnexpectedExit(exitCode, FileExists(root / log_vault::DumpName));
                play_content::ContentLog saveLog;
                saveLog.Line(save_recovery::AfterRun(root, abnormal, route, save_recovery::Clock::now()));
                saveLog.Write(root);
            }
            const bool hung = crash_reports::TakeHang(root, exitCode);
            if (hung || crash_reports::UnexpectedExit(exitCode, FileExists(root / log_vault::DumpName)))
                QueueGameCrash(id, displayName, root, exitCode);
            else {
                log_vault::Seal(root, "exit", exitCode);
                try {
                    DeleteFileIfExists(root / log_vault::DumpName);
                } catch (...) {
                }
            }
            if (paraBellum) {
                LoginSession login = accounts_->Session(id, closing_.Token());
                api_->RevokeGameSession(login, sessionId, closing_.Token());
            }
            released = true;
        }
    } catch (const Error& e) {
        canceled = e.kind == ErrorKind::Canceled || closing_.Token().IsCanceled();
    }
    CloseHandle(handle);
    if (!canceled)
        shell_->Emit("game.exited", {{"displayName", displayName},
                                     {"released", released},
                                     {"exitCode", exitCode && *exitCode != 0 ? Json(log_vault::ExitCodeText(*exitCode))
                                                                             : Json(nullptr)}});
}

Json Controller::PlaySeason(Guid id, const sl_play::Rules& rules, const CancelToken& cancel) {
    const bool shadowLegacy = &rules == &sl_play::ShadowLegacyRules();
    auto step = [this](const std::string& title, const std::string& detail) {
        shell_->Emit("play.step", {{"title", title}, {"detail", detail}});
    };
    auto account = accounts_->Find(id);
    if (!account) Throw(ErrorKind::InvalidOperation, "Unknown account.");
    const season_game::Target& target = rules.Target();
    try {
        step("Checking your account", "Confirming " + account->displayName + " with RWND...");
        std::string folder;
        {
            Preferences prefs = Prefs();
            if (auto it = prefs.seasons.find(target.id); it != prefs.seasons.end()) folder = Trim(it->second.gamePath);
        }
        if (folder.empty()) Throw(ErrorKind::InvalidOperation, "Install " + std::string(target.name) + " first.");
        if (moving_) Throw(ErrorKind::InvalidOperation, "Wait for the move to finish.");
        fs::path source = FullPath(Widen(folder));
        BuildCheck check = season_game::Check(target, source.wstring(), cancel);
        if (!check.ok) Throw(ErrorKind::InvalidOperation, check.title + ". " + check.reason);
        if (Running().contains(id))
            Throw(ErrorKind::InvalidOperation, "Close " + account->displayName + "'s game first.");
        const fs::path instances = sl_play::InstancesRoot(source.wstring(), rules);
        int port = GameInstanceGuard::CheckAndChoosePort(instances, id, source);
        LoginSession login = accounts_->Session(id, cancel);
        PlayerProfile profile = api_->Me(login, cancel);
        if (profile.id != id) Throw(ErrorKind::InvalidData, "The account profile does not match the selected account.");
        shell_->Emit("play.profile", profile.ToJson());
        auto devices =
            profile.deviceIdentity ? device_identity::Begin(device_identity::ParseExtra(profile.deviceKinds)) : nullptr;
        AccountManager* manager = accounts_.get();
        PatchFiles::Configure(api_->ApiBaseUrl(),
                              [manager, id](const CancelToken& c) { return manager->Session(id, c).token; });
        game_dlls::RemoveDownloads(InstanceFolders::DataDirectory());
        std::shared_lock playing(retention::PlayLock());
        step("Checking textures", "The first check can take a few minutes.");
        const season_game::TextureCheck textures =
            season_game::CheckTextures(target, source, instances.parent_path() / L"texture-check.json", cancel);
        if (textures.baseEmpty) Throw(ErrorKind::InvalidOperation, play_content::RepairMessage);
        step("Preparing game folder",
             "Linking " + profile.displayName + "'s " + target.name + " copy. The first launch can take a minute.");
        sl_play::CopySync synced;
        fs::path root = sl_play::Prepare(source, instances, id, &synced, rules);
        const bool vulkan = [&] {
            Preferences prefs = Prefs();
            auto it = prefs.seasons.find(target.id);
            return target.vulkanExe && it != prefs.seasons.end() && it->second.vulkan;
        }();
        if (vulkan) sl_play::PrepareVulkanExecutable(source, root);
        std::string namesLine;
        if (auto moved = season_names::MoveOldNames(root)) {
            std::lock_guard lock(crashMutex_);
            int records = crash_reports::MoveBundles(CrashQueueDirectory(), moved->from, moved->to);
            for (auto& [reportId, report] : unsavedCrashReports_)
                records += crash_reports::MoveBundles(report, moved->from, moved->to) ? 1 : 0;
            namesLine = "slnames moved logs reports=" + std::to_string(records);
        }
        RefreshLogKey(root, login, cancel);
        log_vault::Seal(root, "leftover");
        HANDLE gate = CreateFileW(LongPath(root / (L"." + season_names::Name(root, season_names::LaunchLock))).c_str(),
                                  GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, 0, nullptr);
        if (gate == INVALID_HANDLE_VALUE) ThrowLastError("Another launch is using this account's game copy");
        struct Gate {
            HANDLE h;
            ~Gate() { CloseHandle(h); }
        } gateHolder{gate};
        retention::CleanCopy(root, crash_reports::NeededBundles(CrashQueueDirectory()));
        step(play_content::VerifyingStep, play_content::VerifyingDetail);
        auto refuseIfBlocked = [&](const char* when, std::optional<uint32_t> exitCode = std::nullopt) {
            auto file = app_control::Refused(root);
            if (!file && exitCode != app_control::PolicyViolation) return;
            auto state = app_control::SmartAppControlState();
            play_content::ContentLog blocked;
            blocked.Line(std::string("launch=blocked app-control ") + when + " file=" + file.value_or("unknown") +
                         " sac=" + (state ? std::to_string(*state) : "none"));
            blocked.Write(root);
            log_vault::Seal(root, "launch-blocked", exitCode);
            Throw(ErrorKind::InvalidOperation, app_control::Message(state));
        };
        refuseIfBlocked("before-start");
        if (auto runtime =
                shadowLegacy ? runtime_check::Missing(root, vulkan) : runtime_check::MissingForWhiteNoise(root)) {
            play_content::ContentLog missing;
            missing.Line(std::string("launch=blocked runtime before-start ") + runtime_check::Name(*runtime));
            missing.Write(root);
            Throw(ErrorKind::InvalidOperation, runtime_check::Message(*runtime));
        }
        if (auto key = Prefs().overlayKey) {
            try {
                overlay_key::Apply(root, *key);
            } catch (const Error& e) {
                if (e.kind == ErrorKind::Canceled) throw;
            }
        }
        {
            Preferences prefs = Prefs();
            SeasonPrefs season;
            if (auto it = prefs.seasons.find(target.id); it != prefs.seasons.end()) season = it->second;
            first_run::Size size = season_game::Smaller(first_run::ParseSize(season.downloadSize), textures.onDisk);
            if (std::string_view(target.id) == "whitenoise") {
                try {
                    overlay_key::ApplyFrameLimit(root, season.fpsLimit.value_or(0));
                } catch (const Error& e) {
                    if (e.kind == ErrorKind::Canceled) throw;
                }
                try {
                    overlay_key::ApplyTracker(root, prefs.Tracker());
                } catch (const Error& e) {
                    if (e.kind == ErrorKind::Canceled) throw;
                }
            }
            std::string settingsLine;
            const fs::path settingsIni = season_ini::InUse(id.D());
            if (const std::string line = season_ini::BeforePlay(
                    settingsIni, season_ini::CopiesFolder(InstanceFolders::DataDirectory(), id.D()), target.id);
                !line.empty()) {
                play_content::ContentLog copyLog;
                copyLog.Line(line);
                copyLog.Write(root);
            }
            if (size != first_run::Size::Full || season.mouseMultiplier || season.fpsLimit || season.windowMode ||
                season.resolution) {
                try {
                    std::string before = FileExists(settingsIni) ? ReadAllText(settingsIni) : std::string();
                    const std::string capped = first_run::CapTexturePreset(before, size);
                    const std::string after = season_ini::WithSettings(before, target.id, season, size);
                    if (after != before) {
                        const bool written = first_run::WriteGameSettings(settingsIni, after);
                        if (capped != before)
                            settingsLine =
                                written ? "settings texture-cap written" : "launch=blocked settings texture-cap";
                    }
                } catch (const Error& e) {
                    if (e.kind == ErrorKind::Canceled) throw;
                }
            }
            if (!settingsLine.empty()) {
                play_content::ContentLog settingsLog;
                settingsLog.Line(settingsLine);
                settingsLog.Write(root);
                if (settingsLine.starts_with("launch=blocked"))
                    Throw(ErrorKind::InvalidOperation, first_run::SettingsBlockedMessage);
            }
        }
        step("Starting " + std::string(target.name), "Waiting for the game to connect to RWND...");
        LaunchTicket ticket = api_->Ticket(login, rules.season, cancel, device_identity::Finish(devices, 5000));
        StartedGame game;
        try {
            std::vector<std::pair<std::wstring, std::wstring>> environment;
            if (shadowLegacy)
                environment.push_back({L"R6REWIND_SL_BOOT_LOGIN", settings::Flag("slBootLogin") ? L"1" : L"0"});
            if (vulkan)
                for (auto& variable : sl_play::VulkanEnvironment(root)) environment.push_back(std::move(variable));
            game = game_launcher::Start(
                root, profile, ticket.ticket, rules.apiBase, port, cancel,
                {}, environment, {},
                vulkan ? std::wstring(target.vulkanExe) : std::wstring(L"RainbowSix.exe"));
        } catch (const game_launcher::ExitedBeforeConnection& e) {
            refuseIfBlocked("exit", e.code);
            if (e.code >= 0x0AC00001u && e.code <= 0x0AC00003u) {
                log_vault::Seal(root, "anticheat-missing", e.code);
                Throw(ErrorKind::InvalidOperation,
                      "RWND protection is missing or damaged. Restart RWND and press Play again.");
            }
            if (e.code == runtime_check::DllNotFound) {
                auto runtime =
                    shadowLegacy ? runtime_check::Missing(root, vulkan) : runtime_check::MissingForWhiteNoise(root);
                play_content::ContentLog missing;
                missing.Line(std::string("launch=blocked runtime exit ") +
                             (runtime ? runtime_check::Name(*runtime) : "other"));
                missing.Write(root);
                LaunchFailed(id, profile.displayName, root, e.code, false);
                Throw(ErrorKind::InvalidOperation,
                      runtime ? runtime_check::Message(*runtime) : runtime_check::OtherMessage);
            }
            if (crash_reports::UnexpectedExit(e.code, FileExists(root / log_vault::DumpName)))
                QueueGameCrash(id, profile.displayName, root, e.code);
            else
                LaunchFailed(id, profile.displayName, root, e.code, false);
            throw;
        } catch (const Error& e) {
            LaunchFailed(id, profile.displayName, root, std::nullopt, e.kind == ErrorKind::Canceled);
            throw;
        } catch (...) {
            log_vault::Seal(root, "launch-failed");
            throw;
        }
        playing.unlock();
        game.process = game_launcher::LimitGameHandle(game.process);
        std::thread([this, game, id, name = profile.displayName, root] {
            Observe(game.process, id, name, game.sessionId, root, false);
        }).detach();
        return {{"displayName", profile.displayName},
                {"texturesRemoved", textures.removed + textures.failed}};
    } catch (const Error& e) {
        if (IsDiskFull(e)) Throw(e.kind, play_content::DiskFullMessage, e.status);
        if (e.kind == ErrorKind::Http && (e.status == 401 || e.status == 403)) {
            accounts_->Invalidate(id);
            ThrowLoginRequired();
        }
        throw;
    }
}

std::vector<uninstall_pick::Item> Controller::UninstallItems(const uninstall_pick::Guard& guard) {
    std::vector<uninstall_pick::Item> items;
    Preferences prefs = Prefs();
    for (const auto& known : seasons::KnownSeasons) {
        const season_game::Target* target = season_game::Find(known.id);
        if (!target) continue;
        auto it = prefs.seasons.find(known.id);
        if (it == prefs.seasons.end()) continue;
        std::string saved =
            !it->second.gamePath.empty() ? it->second.gamePath : it->second.steamDownloadFolder.value_or("");
        if (TrimW(Widen(saved)).empty()) continue;
        fs::path game;
        try {
            game = FullPath(TrimW(Widen(saved)));
        } catch (const Error&) {
            continue;
        }
        std::vector<fs::path> copies;
        auto plan = uninstall_pick::SeasonPlan(
            *target, game, sl_play::InstancesRoot(game.wstring(), sl_play::RulesOf(known.id)), copies);
        if (plan.files.empty() && !DirExists(game)) continue;
        std::vector<fs::path> folders = {game};
        folders.insert(folders.end(), copies.begin(), copies.end());
        items.push_back(uninstall_pick::GameItem(known.id, target->name, game, std::move(plan), folders, guard));
    }
    {
        fs::path game;
        if (!TrimW(Widen(prefs.gamePath)).empty()) try {
                game = FullPath(TrimW(Widen(prefs.gamePath)));
            } catch (const Error&) {
            }
        std::vector<fs::path> roots = {Instances(), fs::path(InstanceFolders::DataDirectory()) / L"Instances"};
#ifdef RWND_RELEASE
        const bool gameFolder = first_run::FreesGameFolder(true, false);
#else
        const bool gameFolder = first_run::FreesGameFolder(false, settings::Env(L"RWND_DEV_DATA_DIR").has_value());
#endif
        fs::path content = fs::path(InstanceFolders::StorageDirectory()) / L"Content";
        auto plan = first_run::UninstallFiles(game, roots, content, gameFolder);
        if (!plan.files.empty() || (!game.empty() && DirExists(game))) {
            std::vector<fs::path> folders = first_run::AccountCopies(game, roots);
            folders.push_back(content);
            if (!game.empty()) folders.push_back(game);
            items.push_back(uninstall_pick::GameItem(
                seasons::Current, "Para Bellum", game.empty() ? fs::path(InstanceFolders::StorageDirectory()) : game,
                std::move(plan), folders, guard));
        }
    }
    if (Installation::IsReleaseBuild() && Installation::IsInstalledHere()) {
        uninstall_pick::Item launcher;
        launcher.id = "launcher";
        launcher.name = "RWND launcher";
        launcher.path = ExeDirectory();
        launcher.bytes = static_cast<int64_t>(FolderBytes(launcher.path));
        items.push_back(std::move(launcher));
    }
    return items;
}

Json Controller::SeasonGamesJson() {
    Json out = Json::object();
    for (const auto& known : seasons::KnownSeasons) {
        auto it = prefs_.seasons.find(known.id);
        SeasonPrefs season = it != prefs_.seasons.end() ? it->second : SeasonPrefs();
        out[known.id] = {
            {"gamePath", season.gamePath},
            {"downloadSize", season.downloadSize},
            {"steamDownloadFolder", season.steamDownloadFolder ? Json(*season.steamDownloadFolder) : Json(nullptr)},
            {"mouseMultiplier", season.mouseMultiplier ? Json(*season.mouseMultiplier) : Json(nullptr)},
            {"fpsLimit", season.fpsLimit ? Json(*season.fpsLimit) : Json(nullptr)},
            {"windowMode", season.windowMode ? Json(*season.windowMode) : Json(nullptr)},
            {"resolution", season.resolution ? Json(*season.resolution) : Json(nullptr)},
            {"vulkanOffered", season_game::Find(known.id)->vulkanExe != nullptr},
            {"vulkan", season.vulkan && season_game::Find(known.id)->vulkanExe != nullptr},
            {"vulkanAsked", season.vulkanAsked},
            {"defaultFolder", Narrow(season_game::DefaultFolder(*season_game::Find(known.id)).wstring())}};
    }
    return out;
}

Json Controller::SeasonCall(const std::string& method, const season_game::Target& t, const Json& p,
                            const CancelToken& cancel) {
    const std::string id = t.id;
    static const std::set<std::string> waitForMove = {"steam.download", "gameFiles.setSize", "gameFiles.uninstall",
                                                      "gameFiles.verify", "gameSetup.finish"};
    if (moving_ && waitForMove.contains(method)) Throw(ErrorKind::InvalidOperation, "Wait for the move to finish.");
    auto saved = [this, &id] {
        Preferences prefs = Prefs();
        return prefs.seasons[id];
    };
    auto running = [](const fs::path& folder) {
        for (auto name : {L"RainbowSix.exe", L"RainbowSix_BE.exe", L"RainbowSix_Vulkan.exe"})
            for (auto& process : ProcessesByName(name, false))
                if (!folder.empty() && InstanceFolders::Within(process.exePath, folder.wstring())) return true;
        return false;
    };
    if (method == "gameSetup.verify") {
        std::wstring folder = Widen(Str(p, "folder").value_or(""));
        BuildCheck result = season_game::Check(t, folder, cancel);
        fs::path full;
        try {
            full = FullPath(TrimW(folder));
        } catch (const Error&) {
        }
        bool partial = !result.ok && !full.empty() && DirExists(full / L".DepotDownloader");
        Json out = {{"ok", result.ok},
                    {"title", result.title},
                    {"reason", result.reason},
                    {"folder", nullptr},
                    {"kind", partial     ? "partial"
                             : result.ok ? "ok"
                                         : result.kind}};
        if (partial) {
            out["stopTitle"] = first_run::StopTitle;
            out["stopReason"] = "Picks up where it stopped.";
        }
        if (result.ok) out["folder"] = Narrow(full.wstring());
        return out;
    }
    if (method == "gameSetup.finish") {
        std::string folder = Str(p, "folder").value_or("");
        SavePrefs([&](Preferences& prefs) {
            auto& season = prefs.seasons[id];
            season.gamePath = folder;
            if (season.steamDownloadFolder &&
                IEquals(FullPath(Widen(*season.steamDownloadFolder)).wstring(), Widen(folder)))
                season.steamDownloadFolder.reset();
        });
        return Snapshot();
    }
    if (method == "gameSetup.detect") {
        SeasonPrefs season = saved();
        std::vector<fs::path> candidates;
        if (!season.gamePath.empty()) candidates.push_back(Widen(season.gamePath));
        if (season.steamDownloadFolder) candidates.push_back(Widen(*season.steamDownloadFolder));
        candidates.push_back(season_game::DefaultFolder(t));
        for (auto& drive : first_run::FixedDriveRoots())
            candidates.push_back(drive / L"Games" / L"RWND" / t.folderName);
        for (auto& folder : candidates)
            if (season_game::Check(t, folder.wstring(), cancel).ok)
                return {{"folder", Narrow(FullPath(folder).wstring())}};
        return {{"folder", nullptr}};
    }
    if (method == "gameSetup.resolveDownload") {
        try {
            return DownloadTargetJson(season_game::ResolveDownloadTarget(t, Widen(Str(p, "folder").value_or(""))),
                                      mode_ == StartMode::Preview);
        } catch (const Error&) {
            return {{"target", nullptr}};
        }
    }
    if (method == "gameFiles.sizes") {
        Json out = Json::object();
        for (auto size : {first_run::Size::Full, first_run::Size::Medium, first_run::Size::Small})
            out[first_run::SizeName(size)] = season_game::Bytes(t, size);
        return out;
    }
    auto runSteam = [this, &t, &p, &cancel, &id](const fs::path& folder,
                                                 const std::optional<std::string>& fileListText) {
        bool qr = Bool(p, "qr");
        std::optional<std::string> user = qr ? std::nullopt : std::optional(Trim(Str(p, "user").value_or("")));
        if (user && user->empty()) Throw(ErrorKind::Argument, "Enter your Steam account name.");
        std::optional<fs::path> list;
        if (fileListText && !fileListText->empty()) {
            list = fs::path(InstanceFolders::DataDirectory()) / (L"steam-" + Widen(id) + L"-filelist.txt");
            CreateDirectories(list->parent_path());
            WriteAllText(*list, *fileListText);
        }
        SteamDownload download;
        WireSteam(download);
        LogSteamLines(download, folder);
        {
            std::lock_guard lock(steamMutex_);
            download_ = &download;
        }
        struct Clear {
            Controller* c;
            ~Clear() {
                std::lock_guard lock(c->steamMutex_);
                c->download_ = nullptr;
            }
        } clear{this};
        auto log = [&](const char* what, const std::string& text) {
            if (mode_ != StartMode::Preview)
                download_log::Append(download_log::File(), download_log::Line(UtcNowTicks(), what, folder, text));
        };
        log("start", std::string(t.name) + (list ? " (file list)" : "") + (user ? " password sign-in" : " QR sign-in"));
        try {
            download.Run(season_game::Job(t, list), user, Str(p, "password"), folder, Bool(p, "remember"), cancel);
        } catch (const Error& e) {
            if (e.kind == ErrorKind::Canceled)
                log("stopped by you", "");
            else
                log("error", download.Redact(e.what()) + (e.status ? " (code " + std::to_string(e.status) + ")" : ""));
            if (e.kind == ErrorKind::Http)
                Throw(ErrorKind::Http,
                      "Couldn't get the Steam downloader from GitHub. Check your connection and try again.", e.status);
            if (e.kind == ErrorKind::Canceled) throw;
            Throw(e.kind, download.Redact(e.what()), e.status);
        }
        log("done", "");
    };
    if (method == "steam.download") {
        fs::path target;
        try {
            target = season_game::ResolveDownloadTarget(t, Widen(Str(p, "folder").value_or("")));
        } catch (const Error&) {
            Throw(ErrorKind::Argument, "Choose a valid download folder.");
        }
        if (std::string problem = InstanceFolders::DriveProblem(target); !problem.empty())
            Throw(ErrorKind::Argument, problem);
        bool repair = Bool(p, "repair");
        if (!repair && season_game::Check(t, target.wstring(), cancel).ok)
            return {{"result", "alreadyGood"}, {"target", Narrow(target.wstring())}};
        first_run::Size size =
            first_run::ParseSize(repair ? saved().downloadSize : Str(p, "size").value_or(saved().downloadSize));
        fs::path drive = PathRoot(target);
        int64_t needed = season_game::Bytes(t, size) - static_cast<int64_t>(FolderBytes(target));
        ULARGE_INTEGER freeBytes{};
        GetDiskFreeSpaceExW(drive.c_str(), &freeBytes, nullptr, nullptr);
        int64_t free = static_cast<int64_t>(freeBytes.QuadPart);
        if (needed > free)
            Throw(ErrorKind::Argument, "Not enough space on " + DriveText(drive) + ". The download needs " +
                                           Gigabytes(needed) + " more and " + Gigabytes(free) + " is free.");
        if (!repair)
            SavePrefs([&](Preferences& prefs) {
                auto& season = prefs.seasons[id];
                season.steamDownloadFolder = Narrow(target.wstring());
                season.downloadSize = first_run::SizeName(size);
            });
        shell_->Emit("steam.started", {{"target", Narrow(target.wstring())}});
        try {
            runSteam(target, season_game::FileList(size));
        } catch (const Error& e) {
            if (e.kind == ErrorKind::Canceled && !closing_.Token().IsCanceled()) {
                if (!DirExists(target) || IsDirectoryEmpty(target)) {
                    if (DirExists(target)) RemoveDirectoryW(LongPath(target).c_str());
                    SavePrefs([&](Preferences& prefs) { prefs.seasons[id].steamDownloadFolder.reset(); });
                    return {{"result", "cancelledEmpty"}, {"target", Narrow(target.wstring())}, {"partial", false}};
                }
                return {{"result", "paused"},
                        {"target", Narrow(target.wstring())},
                        {"partial", DirExists(target / L".DepotDownloader")}};
            }
            throw;
        }
        return {{"result", "done"},
                {"target", Narrow(target.wstring())},
                {"partial", DirExists(target / L".DepotDownloader")}};
    }
    SeasonPrefs season = saved();
    fs::path game = season.gamePath.empty() ? fs::path() : FullPath(TrimW(Widen(season.gamePath)));
    if (method == "gameFiles.verify") {
        fs::path root = FullPath(TrimW(Widen(Str(p, "folder").value_or(season.gamePath))));
        first_run::Size size = first_run::ParseSize(season.downloadSize);
        int checked = 0;
        for (auto& e : t.files)
            if (!season_game::LeftOut(e.path, size)) checked++;
        auto problems = season_game::Verify(
            t, root, size,
            [this](const std::string& stage, std::optional<double> fraction, const std::string& detail) {
                shell_->Emit(
                    "gameFiles.progress",
                    {{"stage", stage}, {"fraction", fraction ? Json(*fraction) : Json(nullptr)}, {"detail", detail}});
            },
            cancel);
        Json list = Json::array();
        for (auto& problem : problems) list.push_back({{"path", problem.path}, {"issue", problem.issue}});
        return {
            {"folder", Narrow(root.wstring())}, {"checked", checked}, {"problems", list}, {"copies", 0}, {"fixed", 0},
            {"fixedFiles", Json::array()}};
    }
    if (method == "gameFiles.uninstall") {
        if (task_.exchange(true) || SteamDownloadRunning())
            Throw(ErrorKind::InvalidOperation, "Wait for the current task to finish.");
        struct Task {
            Controller* c;
            ~Task() { c->task_ = false; }
        } task{this};
        if (game.empty() || !DirExists(game)) Throw(ErrorKind::InvalidOperation, "It isn't installed.");
        auto plan = season_game::UninstallFiles(t, game);
        if (!Bool(p, "confirm"))
            return {{"result", "confirm"}, {"bytes", first_run::FreedBytes(plan.files)}, {"gameFolder", true}};
        if (running(game)) Throw(ErrorKind::InvalidOperation, "Close the game first.");
        auto freed = first_run::Uninstall(plan);
        SavePrefs([&](Preferences& prefs) {
            auto& s = prefs.seasons[id];
            s.gamePath.clear();
            s.steamDownloadFolder.reset();
        });
        return {{"result", "removed"}, {"freed", freed.bytes}, {"removed", freed.removed}};
    }
    if (method == "gameFiles.move") {
        fs::path copies = game.empty() ? fs::path() : sl_play::InstancesRoot(game.wstring(), sl_play::RulesOf(t.id));
        auto plan = game_move::Check(t, game, Widen(Str(p, "folder").value_or("")), uninstall_pick::SystemGuard(),
                                     {copies, fs::path(InstanceFolders::DataDirectory())});
        if (plan.problem.empty() &&
            InstanceFolders::Within(sl_play::InstancesRoot(plan.to.wstring(), sl_play::RulesOf(t.id)).wstring(),
                                    plan.to.wstring()))
            plan.problem = game_move::RefusedText;
        Json info = {{"target", plan.to.empty() ? Json(nullptr) : Json(Narrow(plan.to.wstring()))},
                     {"bytes", plan.bytes},
                     {"sameDrive", plan.sameDrive},
                     {"free", plan.free ? Json(*plan.free) : Json(nullptr)},
                     {"problem", plan.problem.empty() ? Json(nullptr) : Json(plan.problem)}};
        if (!Bool(p, "confirm")) {
            info["result"] = "check";
            return info;
        }
        if (!plan.problem.empty()) Throw(ErrorKind::Argument, plan.problem);
        if (task_.exchange(true) || SteamDownloadRunning())
            Throw(ErrorKind::InvalidOperation, "Wait for the current task to finish.");
        struct Task {
            Controller* c;
            ~Task() { c->task_ = false; }
        } task{this};
        std::vector<fs::path> old = first_run::AccountCopies(game, {copies});
        std::vector<fs::path> folders = {game, copies};
        if (!Running().empty() || uninstall_pick::GameRunsIn(folders))
            Throw(ErrorKind::InvalidOperation, "Close the game first.");
        BuildCheck before = season_game::Check(t, game.wstring(), cancel);
        if (!before.ok) Throw(ErrorKind::InvalidOperation, before.title + ". " + before.reason);
        moving_ = true;
        busy_ = true;
        struct Idle {
            Controller* c;
            ~Idle() {
                c->moving_ = false;
                c->busy_ = false;
            }
        } idle{this};
        auto progress = [this](const std::string& stage, std::optional<double> fraction, const std::string& detail) {
            shell_->Emit(
                "gameMove.progress",
                {{"stage", stage}, {"fraction", fraction ? Json(*fraction) : Json(nullptr)}, {"detail", detail}});
        };
        game_move::Move(
            plan, progress,
            [&](const fs::path& staged) {
                BuildCheck check = season_game::Check(t, staged.wstring(), cancel);
                return check.ok ? std::string() : check.title + ".";
            },
            cancel);
        SavePrefs([&](Preferences& prefs) {
            auto& season = prefs.seasons[id];
            season.gamePath = Narrow(plan.to.wstring());
            season.steamDownloadFolder.reset();
        });
        progress("Removing the old files", std::nullopt, "");
        for (auto& copy : old) try {
                first_run::Uninstall(first_run::WholeFolder(copy));
            } catch (const Error&) {
            }
        int left = 0;
        try {
            left = game_move::RemoveOld(t, plan.from);
        } catch (const Error&) {
        }
        if (mode_ != StartMode::Preview)
            download_log::Append(download_log::File(),
                                 download_log::Line(UtcNowTicks(), "moved", plan.from,
                                                    "to " + Narrow(plan.to.wstring()) +
                                                        (plan.sameDrive ? " (same drive)" : "") +
                                                        "; old files left: " + std::to_string(left)));
        return {{"result", "moved"}, {"target", Narrow(plan.to.wstring())}, {"left", left}};
    }
    if (method == "gameFiles.setSize") {
        if (game.empty() || !DirExists(game))
            Throw(ErrorKind::InvalidOperation, "The game folder isn't there. Choose it again.");
        if (running(game)) Throw(ErrorKind::InvalidOperation, "Close the game first.");
        first_run::Size from = first_run::ParseSize(season.downloadSize),
                        to = first_run::ParseSize(Str(p, "size").value_or(""));
        if (static_cast<int>(to) >= static_cast<int>(from)) {
            auto files = season_game::SwitchDownFiles(t, game, to);
            if (!Bool(p, "confirm"))
                return {{"result", "confirm"}, {"bytes", first_run::FreedBytes(files)}, {"gameFolder", true}};
            auto freed = first_run::RemoveFiles(files);
            SavePrefs([&](Preferences& prefs) { prefs.seasons[id].downloadSize = first_run::SizeName(to); });
            return {{"result", "switched"}, {"freed", freed.bytes}, {"removed", freed.removed}};
        }
        auto missing = season_game::Missing(t, game, to);
        int64_t needed = 0;
        for (auto& e : missing) needed += static_cast<int64_t>(e.size);
        if (!missing.empty()) {
            if (!Bool(p, "steam")) return {{"result", "steam"}, {"bytes", needed}};
            ULARGE_INTEGER freeBytes{};
            GetDiskFreeSpaceExW(PathRoot(game).c_str(), &freeBytes, nullptr, nullptr);
            if (needed > static_cast<int64_t>(freeBytes.QuadPart))
                Throw(ErrorKind::Argument, "Not enough space on " + DriveText(PathRoot(game)) + ". The textures need " +
                                               Gigabytes(needed) + ".");
            busy_ = true;
            struct Idle {
                Controller* c;
                ~Idle() { c->busy_ = false; }
            } idle{this};
            runSteam(game, season_game::MissingFileList(missing));
        }
        for (auto& account : accounts_->Entries()) {
            try {
                const std::string player = account.playerId.D();
                const fs::path ini = season_ini::FileOf(
                    season_ini::InUse(player), season_ini::CopiesFolder(InstanceFolders::DataDirectory(), player), id);
                if (!FileExists(ini)) continue;
                const std::string before = ReadAllText(ini), after = first_run::LiftTexturePreset(before, from, to);
                if (after != before) first_run::WriteGameSettings(ini, after);
            } catch (const Error&) {
            }
        }
        SavePrefs([&](Preferences& prefs) { prefs.seasons[id].downloadSize = first_run::SizeName(to); });
        return {{"result", missing.empty() ? "switched" : "downloaded"}};
    }
    Throw(ErrorKind::Argument, "Not available for " + std::string(t.name) + ".");
}

void Controller::PreviewNext() {
    static std::vector<std::string> screens = {"1-setup",
                                               "1b-game-folder",
                                               "1c-game-folder-wrong",
                                               "1d-steam",
                                               "1d2-steam-password",
                                               "1e-steam-guard",
                                               "1f-steam-progress",
                                               "2-login",
                                               "2b-login-steam",
                                               "3-login-known",
                                               "4-home",
                                               "4h-home",
                                               "5-home-menu",
                                               "7-update-available",
                                               "6-settings",
                                               "8-outbreak-update",
                                               "8b-outbreak-steam",
                                               "8c-outbreak-progress",
                                               "00-installer-unchanged",
                                               "01-sign-in",
                                               "02-game-folder-not-installed",
                                               "03-game-folder-found",
                                               "04-game-folder-other-siege-version",
                                               "05-download-size",
                                               "05b-download-size-steam-sign-in",
                                               "06-download-size-steam-password",
                                               "07-download-outbreak-first",
                                               "07b-download-steam-guard-code",
                                               "08-download-second-steam-sign-in",
                                               "09-download-game",
                                               "10-home-play-gear",
                                               "11-home-play-gear-hover",
                                               "12-gear-menu",
                                               "13-gear-download-size-page",
                                               "14-confirm-medium-to-small",
                                               "15-small-to-full-steam-sign-in",
                                               "16-small-to-full-progress",
                                               "17-home-outbreak-background",
                                               "18-home-outbreak-get",
                                               "19-outbreak-steam-sign-in",
                                               "20-settings",
                                               "22-gear-mouse-multiplier",
                                               "23-gear-fps-limit-on",
                                               "23-gear-fps-limit-off",
                                               "9-messages",
                                               "9b-home-unread",
                                               "25-servers-global",
                                               "26-servers-open",
                                               "27-servers-eu-only",
                                               "28-servers-launch-progress",
                                               "02b-download-stopped-error",
                                               "02c-download-stopped-by-you",
                                               "29-home-season-vote",
                                               "30-seasons-player",
                                               "31-seasons-tester",
                                               "32-seasons-tester-install",
                                               "33-seasons-tester-installed",
                                               "34-seasons-tester-gear",
                                               "m1-player-parabellum",
                                               "m2-tester-shadowlegacy",
                                               "m3-tester-shadowlegacy-gear",
                                               "m4-developer-home",
                                               "m5-developer-account-menu",
                                               "35-settings-overlay-key",
                                               "36-seasons-preinstall",
                                               "37-seasons-preinstalled-locked",
                                               "38-seasons-gear-settings",
                                               "39-season-install-folder",
                                               "40-season-install-size",
                                               "41-season-size-switch",
                                               "42-vulkan-ask",
                                               "s1-home-sl",
                                               "s2-home-sl-install",
                                               "s3-home-pb-ended",
                                               "s4-leaderboard",
                                               "s5-leaderboard-loading",
                                               "s6-home-loading",
                                               "s7-blocked",
                                               "s8-motd",
                                               "s9-play-hover",
                                               "w1-whitenoise-player",
                                               "w2-whitenoise-owner",
                                               "w3-whitenoise-installed-locked",
                                               "w4-whitenoise-open",
                                               "w5-whitenoise-gear",
                                               "w6-whitenoise-size",
                                               "w7-whitenoise-install",
                                               "x01-move-game",
                                               "x02-move-progress",
                                               "x03-verify-running",
                                               "x04-verify-good",
                                               "x05-verify-damaged",
                                               "x06-game-running",
                                               "x07-stop-confirm",
                                               "x08-sign-in-needed",
                                               "x09-news",
                                               "x10-news-empty",
                                               "x11-news-error",
                                               "x12-toast",
                                               "x13-toast-action",
                                               "x14-toast-long",
                                               "x15-tooltip-long",
                                               "x16-leaderboard-error",
                                               "x17-friends-empty",
                                               "x18-friends-search",
                                               "x19-friends-online",
                                               "x20-friends-requests-open",
                                               "x21-crash",
                                               "x22-launch-failed",
                                               "x23-uninstall-game",
                                               "x24-account-menu-player",
                                               "x25-settings-bottom",
                                               "x26-gear-invalid",
                                               "x27-messages-empty",
                                               "x28-messages-off",
                                               "x29-update-downloading",
                                               "x30-recent-matches",
                                               "x31-login-waiting",
                                               "x32-login-error",
                                               "x33-login-again",
                                               "x34-long-names",
                                               "x35-change-folder",
                                               "n1-first-open",
                                               "n2-first-open-install",
                                               "n3-shadow-legacy",
                                               "n4-no-answer",
                                               "n5-leaderboard",
                                               "a1-addons-off",
                                               "a2-addons-on",
                                               "a3-addons-key",
                                               "a4-addons-key-clash",
                                               "a5-addons-own",
                                               "a6-settings-key-clash",
                                               "a7-sign-in-tower",
                                               "a8-home-whitenoise",
                                               "a9-addons-key-covered",
                                               "a10-settings-key-covered",
                                               "u0-settings-uninstall-row",
                                               "u1-uninstall-pick",
                                               "u2-uninstall-confirm",
                                               "u3-uninstall-refused",
                                               "23z-legal",
                                               "24-cant-reach-rwnd"};
    static const std::string only = [] {
        wchar_t b[2048];
        DWORD n = GetEnvironmentVariableW(L"RWND_PREVIEW_ONLY", b, 2048);
        return n && n < 2048 ? "," + Narrow(std::wstring(b, n)) + "," : std::string();
    }();
    while (!only.empty() && previewIndex_ < screens.size() &&
           only.find("," + screens[previewIndex_] + ",") == std::string::npos)
        previewIndex_++;
    if (previewIndex_ >= screens.size()) {
        Quit();
        return;
    }
    shell_->Emit("preview.show", {{"screen", screens[previewIndex_]}});
}

int RunPreview(const std::wstring& directory) {
    CreateDirectories(directory);
    Controller controller(StartMode::Preview, false, FullPath(directory).wstring());
    return controller.Run();
}

}
