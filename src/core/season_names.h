#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "core/util.h"

namespace rwnd::season_names {

inline constexpr const wchar_t* ParaBellum = L"RWND-Parabellum";
inline constexpr const wchar_t* ShadowLegacy = L"RWND-ShadowLegacy";
inline constexpr const wchar_t* WhiteNoise = L"RWND-WhiteNoise";

inline constexpr const wchar_t* Logs = L"-logs";
inline constexpr const wchar_t* InstanceRecord = L"-instance.pid.json";
inline constexpr const wchar_t* LastLaunch = L"-last-launch.pid";
inline constexpr const wchar_t* LaunchLock = L"-launch.lock";

bool IsShadowLegacyCopy(const fs::path& root);
bool IsWhiteNoiseCopy(const fs::path& root);
const wchar_t* Prefix(const fs::path& root);
std::wstring Name(const fs::path& root, std::wstring_view item);
std::wstring OtherName(const fs::path& root, std::wstring_view item);
bool IsOwn(std::wstring_view name);
bool IsLogsFolder(std::wstring_view name);

struct Moved {
    fs::path from, to;
};
std::optional<Moved> MoveOldNames(const fs::path& root);

}
