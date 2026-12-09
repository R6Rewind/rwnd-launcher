#include "core/uninstall_pick.h"

#include <windows.h>
#include <shlobj.h>

#include "core/instance_folders.h"

namespace rwnd::uninstall_pick {
namespace {

std::wstring Key(const fs::path& path) {
    std::wstring full;
    try {
        full = FullPath(path).wstring();
    } catch (const Error&) {
        full = path.wstring();
    }
    for (auto& c : full)
        if (c == L'/') c = L'\\';
    return ToLowerW(TrimEndSeparator(full));
}

bool Inside(const fs::path& child, const fs::path& parent) {
    std::wstring c = Key(child), p = Key(parent);
    if (p.empty()) return false;
    return c == p ||
           (c.size() > p.size() && c.compare(0, p.size(), p) == 0 && (c[p.size()] == L'\\' || p.back() == L'\\'));
}

bool HasFolderNamed(const fs::path& path, std::wstring_view name) {
    std::wstring full = Key(path);
    std::wstring lower = ToLowerW(name);
    size_t start = 0;
    while (start <= full.size()) {
        size_t end = full.find(L'\\', start);
        if (end == std::wstring::npos) end = full.size();
        if (full.compare(start, end - start, lower) == 0 && end - start == lower.size()) return true;
        start = end + 1;
    }
    return false;
}

std::vector<fs::path> UbisoftInstalls() {
    std::vector<fs::path> out;
    for (auto view : {KEY_WOW64_32KEY, KEY_WOW64_64KEY}) {
        HKEY installs = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Ubisoft\\Launcher\\Installs", 0, KEY_READ | view,
                          &installs) != ERROR_SUCCESS)
            continue;
        for (DWORD i = 0;; i++) {
            wchar_t name[256];
            DWORD length = 256;
            if (RegEnumKeyExW(installs, i, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            wchar_t buffer[1024];
            DWORD size = sizeof buffer;
            if (RegGetValueW(installs, name, L"InstallDir", RRF_RT_REG_SZ, nullptr, buffer, &size) == ERROR_SUCCESS &&
                buffer[0])
                out.emplace_back(buffer);
        }
        RegCloseKey(installs);
    }
    return out;
}

}

Guard SystemGuard() {
    Guard guard;
    auto add = [](std::vector<fs::path>& list, const KNOWNFOLDERID& id) {
        try {
            list.push_back(KnownFolder(&id));
        } catch (...) {
        }
    };
    for (auto* id : {&FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramData, &FOLDERID_Profile,
                     &FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_Downloads, &FOLDERID_LocalAppData,
                     &FOLDERID_RoamingAppData, &FOLDERID_Public, &FOLDERID_UserProfiles})
        add(guard.exact, *id);
    try {
        guard.exact.emplace_back(InstanceFolders::DataDirectory());
    } catch (...) {
    }
    try {
        guard.exact.push_back(LocalAppData() / L"RWND");
    } catch (...) {
    }
    add(guard.within, FOLDERID_Windows);
    guard.ubisoft = UbisoftInstalls();
    return guard;
}

std::string Refusal(const fs::path& folder, const Guard& guard) {
    if (TrimW(folder.wstring()).empty()) return SystemText;
    fs::path full;
    try {
        full = FullPath(folder);
    } catch (const Error&) {
        return SystemText;
    }
    if (IEquals(TrimEndSeparator(full.wstring()), TrimEndSeparator(PathRoot(full).wstring()))) return DriveRootText;
    for (auto& f : guard.within)
        if (Inside(full, f)) return SystemText;
    for (auto& f : guard.exact)
        if (Key(full) == Key(f)) return SystemText;
    if (HasFolderNamed(full, L"steamapps")) return SteamText;
    if (HasFolderNamed(full, L"Ubisoft Game Launcher")) return UbisoftText;
    for (auto& f : guard.ubisoft)
        if (Inside(full, f) || Inside(f, full)) return UbisoftText;
    if (DirExists(full)) {
        try {
            if (IsReparsePoint(full)) return LinkText;
        } catch (const Error&) {
            return LinkText;
        }
        if (FileExists(full / L"uplay_install.state")) return UbisoftText;
    }
    return "";
}

Item GameItem(std::string id, std::string name, const fs::path& shown, first_run::UninstallPlan plan,
              const std::vector<fs::path>& folders, const Guard& guard) {
    Item item{std::move(id), std::move(name), shown, 0, "", std::move(plan)};
    for (auto& folder : folders) {
        item.blocked = Refusal(folder, guard);
        if (!item.blocked.empty()) break;
    }
    if (item.blocked.empty())
        for (auto& file : item.plan.files) {
            bool listed = false;
            for (auto& folder : folders)
                if (Inside(file, folder)) {
                    listed = true;
                    break;
                }
            if (!listed) {
                item.blocked = SystemText;
                break;
            }
        }
    if (item.blocked.empty())
        for (auto& dir : item.plan.folders) {
            bool listed = false;
            for (auto& folder : folders)
                if (Inside(dir, folder)) {
                    listed = true;
                    break;
                }
            if (!listed || !Refusal(dir, guard).empty()) {
                item.blocked = SystemText;
                break;
            }
        }
    item.bytes = first_run::FreedBytes(item.plan.files);
    return item;
}

first_run::UninstallPlan SeasonPlan(const season_game::Target& target, const fs::path& game, const fs::path& copiesRoot,
                                    std::vector<fs::path>& copies) {
    auto plan = season_game::UninstallFiles(target, game);
    copies = first_run::AccountCopies(game, {copiesRoot});
    for (auto& copy : copies) {
        auto whole = first_run::WholeFolder(copy);
        plan.files.insert(plan.files.end(), whole.files.begin(), whole.files.end());
        plan.folders.insert(plan.folders.end(), whole.folders.begin(), whole.folders.end());
    }
    return plan;
}

bool GameRunsIn(const std::vector<fs::path>& folders) {
    for (auto name : {L"RainbowSix.exe", L"RainbowSix_BE.exe", L"RainbowSix_Vulkan.exe"})
        for (auto& process : ProcessesByName(name, false))
            for (auto& folder : folders)
                if (!folder.empty() && (process.exePath.empty() || Inside(process.exePath, folder))) return true;
    return false;
}

}
