#include "core/season_names.h"

#include <windows.h>

namespace rwnd::season_names {

namespace {
bool IsCopyIn(const fs::path& rootIn, const wchar_t* season) {
    fs::path root = rootIn.lexically_normal();
    if (!root.has_filename()) root = root.parent_path();
    const fs::path instances = root.parent_path();
    return IEquals(instances.filename().wstring(), L"Instances") &&
           IEquals(instances.parent_path().filename().wstring(), season);
}
}

bool IsShadowLegacyCopy(const fs::path& root) {
    return IsCopyIn(root, L"ShadowLegacy");
}
bool IsWhiteNoiseCopy(const fs::path& root) {
    return IsCopyIn(root, L"WhiteNoise");
}

const wchar_t* Prefix(const fs::path& root) {
    return IsShadowLegacyCopy(root) ? ShadowLegacy : IsWhiteNoiseCopy(root) ? WhiteNoise : ParaBellum;
}

std::wstring Name(const fs::path& root, std::wstring_view item) {
    return std::wstring(Prefix(root)) + std::wstring(item);
}

std::wstring OtherName(const fs::path& root, std::wstring_view item) {
    return std::wstring(IsShadowLegacyCopy(root) || IsWhiteNoiseCopy(root) ? ParaBellum : ShadowLegacy) +
           std::wstring(item);
}

bool IsOwn(std::wstring_view name) {
    return IStartsWithW(name, ParaBellum) || IStartsWithW(name, ShadowLegacy) || IStartsWithW(name, WhiteNoise);
}

bool IsLogsFolder(std::wstring_view name) {
    return IEquals(name, std::wstring(ParaBellum) + Logs) || IEquals(name, std::wstring(ShadowLegacy) + Logs) ||
           IEquals(name, std::wstring(WhiteNoise) + Logs);
}

std::optional<Moved> MoveOldNames(const fs::path& root) {
    if (!IsShadowLegacyCopy(root)) return std::nullopt;
    for (auto item : {InstanceRecord, LastLaunch}) try {
            DeleteFileIfExists(root / OtherName(root, item));
        } catch (...) {
        }
    try {
        DeleteFileIfExists(root / (L"." + OtherName(root, LaunchLock)));
    } catch (...) {
    }
    try {
        const fs::path from = root / OtherName(root, Logs), to = root / Name(root, Logs);
        if (!DirExists(from) || IsReparsePoint(from)) return std::nullopt;
        if (!PathExists(to)) {
            MoveNoReplace(from, to);
            return Moved{from, to};
        }
        if (!DirExists(to) || IsReparsePoint(to)) return std::nullopt;
        bool moved = false;
        for (auto& file : ListFiles(from)) {
            if (PathExists(to / file.filename())) {
                if (IEquals(file.filename().wstring(), L"key.json")) try {
                        DeleteFileIfExists(file);
                    } catch (...) {
                    }
                continue;
            }
            try {
                MoveNoReplace(file, to / file.filename());
                moved = true;
            } catch (...) {
            }
        }
        if (IsDirectoryEmpty(from)) RemoveDirectoryW(LongPath(from).c_str());
        if (moved) return Moved{from, to};
    } catch (...) {
    }
    return std::nullopt;
}

}
