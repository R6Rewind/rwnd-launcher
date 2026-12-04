#include "core/season_game.h"

#include <windows.h>

#include <algorithm>
#include <set>

#include "core/depot_state.h"
#include "core/instance_folders.h"
#include "core/season_names.h"

namespace rwnd::season_game {

namespace {

const game_files::Entry ShadowLegacyFiles[] = {
#include "core/season_shadowlegacy_files.inc"
};

std::wstring FileName(std::wstring_view relativePath) {
    std::wstring path = ToLowerW(relativePath);
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

int Tier(const std::wstring& name) {
    static const std::wstring marker = L"_textures", forge = L".forge";
    if (name.size() < marker.size() + 1 + forge.size() ||
        name.compare(name.size() - forge.size(), forge.size(), forge) != 0)
        return -1;
    size_t digit = name.size() - forge.size() - 1;
    wchar_t c = name[digit];
    if (c < L'0' || c > L'9' || name.compare(digit - marker.size(), marker.size(), marker) != 0) return -1;
    return c - L'0';
}

BuildCheck Fail(std::string title, std::string reason, std::string kind = "fix") {
    return {false, std::move(title), std::move(reason), std::move(kind)};
}

bool IsLink(const fs::path& path) {
    DWORD a = GetFileAttributesW(LongPath(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
}

}

const Target& ShadowLegacy() {
    static const Target target{
        "shadowlegacy",
        "Shadow Legacy",
        L"ShadowLegacy",
        359550,
        {{377238, 693505476132312360ull}, {377237, 3265954110064157115ull}, {359551, 5436378897406471956ull}},
        94'362'305'851,
        "d05efb276fdbcb28904e4be6aedd2ed0ebe646908845928f7e308d5a53b70e10",
        std::span<const game_files::Entry>(ShadowLegacyFiles)};
    return target;
}

const Target* Find(const std::string& id) {
    return id == ShadowLegacy().id ? &ShadowLegacy() : nullptr;
}

bool LeftOut(std::wstring_view relativePath, first_run::Size size) {
    if (size == first_run::Size::Full) return false;
    int tier = Tier(FileName(relativePath));
    return tier >= (size == first_run::Size::Medium ? 2 : 1);
}

int64_t Bytes(const Target& target, first_run::Size size) {
    int64_t total = 0;
    for (auto& e : target.files)
        if (!season_game::LeftOut(e.path, size)) total += static_cast<int64_t>(e.size);
    return total;
}

std::string FileList(first_run::Size size) {
    if (size == first_run::Size::Full) return "";
    return size == first_run::Size::Medium ? "regex:^(?!.*_textures[23]\\.forge$).*\n"
                                           : "regex:^(?!.*_textures[123]\\.forge$).*\n";
}

SteamJob Job(const Target& target, const std::optional<fs::path>& fileList) {
    SteamJob job;
    job.app = target.app;
    for (auto& [depot, manifest] : target.depots) job.depots.emplace_back(depot, manifest);
    job.fileList = fileList;
    return job;
}

fs::path DefaultFolder(const Target& target) {
    return PathRoot(InstanceFolders::DataDirectory()) / L"Games" / L"RWND" / target.folderName;
}

fs::path ResolveDownloadTarget(const Target& target, const std::wstring& chosen) {
    std::wstring trimmed = TrimW(chosen);
    if (trimmed.empty()) Throw(ErrorKind::Argument, "The path is empty.");
    fs::path full = FullPath(trimmed);
    if (FileExists(full)) Throw(ErrorKind::IO, "Choose a folder, not a file.");
    bool usable = !DirExists(full) || IsDirectoryEmpty(full) || DirExists(full / L".DepotDownloader") ||
                  FileExists(full / L"RainbowSix.exe");
    return usable ? full : full / target.folderName;
}

BuildCheck Check(const Target& target, const std::wstring& folder, const CancelToken& cancel) {
    const std::string name = target.name;
    if (TrimW(folder).empty()) return Fail("Choose a folder", "Pick the folder for " + name + ".", "missing");
    fs::path root;
    try {
        root = FullPath(TrimW(folder));
    } catch (const Error&) {
        return Fail("Not a valid folder", "Check the folder path and try again.");
    }
    if (!DirExists(root)) return Fail("Not installed yet", "That folder doesn't exist yet.", "missing");
    if (IsLink(root)) return Fail("Linked folder", "Pick the real game folder, not a shortcut, link or junction.");
    fs::path exe = root / L"RainbowSix.exe";
    BuildCheck unfinished = Fail("Not installed yet", "This folder doesn't have " + name + ".", "missing");
    unfinished.unfinished = true;
    if (!FileExists(exe)) return unfinished;
    try {
        if (Sha256File(exe, &cancel) != target.exeSha256) {
            if (DirExists(root / L".DepotDownloader")) return unfinished;
            return Fail("Wrong Siege version", "This RainbowSix.exe isn't the " + name + " build.", "other");
        }
        if (!FileExists(root / L"datapc64.forge")) {
            unfinished.title = "Game files missing";
            unfinished.reason = "Download it again.";
            return unfinished;
        }
        if (depot_state::Unfinished(root)) {
            unfinished.title = "Download not finished";
            unfinished.reason = "Finish the download, then press Play.";
            return unfinished;
        }
    } catch (const Error& e) {
        if (e.kind == ErrorKind::IO || e.kind == ErrorKind::UnauthorizedAccess)
            return Fail("Can't read the game",
                        "Windows didn't let RWND read the game files. Close the game and try again.");
        throw;
    }
    return {true, name, "Ready.", "ok"};
}

std::vector<game_files::Problem> Verify(const Target& target, const fs::path& root, first_run::Size size,
                                        const game_files::ProgressFn& progress, const CancelToken& cancel) {
    int64_t total = Bytes(target, size), done = 0;
    std::vector<game_files::Problem> problems;
    for (auto& e : target.files) {
        if (season_game::LeftOut(e.path, size)) continue;
        cancel.ThrowIfCanceled();
        fs::path file = root / e.path;
        std::string path = Narrow(e.path);
        if (progress)
            progress("Checking game files",
                     total > 0 ? std::optional<double>(static_cast<double>(done) / static_cast<double>(total))
                               : std::nullopt,
                     path);
        done += static_cast<int64_t>(e.size);
        if (!FileExists(file)) {
            problems.push_back({path, "missing"});
            continue;
        }
        std::error_code ec;
        if (fs::file_size(LongPath(file), ec) != e.size || ec) {
            problems.push_back({path, "wrong size"});
            continue;
        }
        if (Sha256File(file, &cancel) != e.sha256) problems.push_back({path, "damaged"});
    }
    if (progress) progress("Checking game files", 1.0, "");
    return problems;
}

std::vector<game_files::Entry> Missing(const Target& target, const fs::path& root, first_run::Size size) {
    std::vector<game_files::Entry> out;
    for (auto& e : target.files) {
        if (season_game::LeftOut(e.path, size)) continue;
        fs::path file = root / e.path;
        std::error_code ec;
        if (!FileExists(file) || fs::file_size(LongPath(file), ec) != e.size || ec) out.push_back(e);
    }
    return out;
}

std::string MissingFileList(std::span<const game_files::Entry> missing) {
    std::string list;
    for (auto& e : missing) {
        std::string path = Narrow(e.path);
        std::replace(path.begin(), path.end(), '\\', '/');
        list += path + "\n";
    }
    return list;
}

std::vector<fs::path> SwitchDownFiles(const Target& target, const fs::path& root, first_run::Size size) {
    std::vector<fs::path> out;
    for (auto& e : target.files)
        if (season_game::LeftOut(e.path, size) && FileExists(root / e.path)) out.push_back(root / e.path);
    return out;
}

first_run::UninstallPlan UninstallFiles(const Target& target, const fs::path& rootIn) {
    first_run::UninstallPlan plan;
    if (rootIn.empty() || !DirExists(rootIn) || IsLink(rootIn)) return plan;
    fs::path root = FullPath(rootIn);
    std::set<std::wstring> folders;
    for (auto& e : target.files) {
        fs::path file = root / e.path;
        if (FileExists(file)) plan.files.push_back(file);
        for (fs::path parent = file.parent_path(); parent.wstring().size() > root.wstring().size();
             parent = parent.parent_path())
            folders.insert(parent.wstring());
    }
    auto steam = first_run::WholeFolder(root / L".DepotDownloader");
    plan.files.insert(plan.files.end(), steam.files.begin(), steam.files.end());
    plan.folders.insert(plan.folders.end(), steam.folders.begin(), steam.folders.end());
    for (auto& f : ListFiles(root))
        if (season_names::IsOwn(f.filename().wstring())) plan.files.push_back(f);
    for (auto& d : ListDirectories(root)) {
        if (!season_names::IsOwn(d.filename().wstring()) || IsLink(d)) continue;
        auto own = first_run::WholeFolder(d);
        plan.files.insert(plan.files.end(), own.files.begin(), own.files.end());
        plan.folders.insert(plan.folders.end(), own.folders.begin(), own.folders.end());
    }
    std::vector<std::wstring> ordered(folders.begin(), folders.end());
    std::sort(ordered.begin(), ordered.end(),
              [](const std::wstring& a, const std::wstring& b) { return a.size() > b.size(); });
    for (auto& f : ordered) plan.folders.push_back(f);
    if (!IEquals(TrimEndSeparator(root.wstring()), TrimEndSeparator(PathRoot(root).wstring())))
        plan.folders.push_back(root);
    return plan;
}

}
