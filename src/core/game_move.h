#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/season_game.h"
#include "core/uninstall_pick.h"
#include "core/util.h"

namespace rwnd::game_move {

struct Item {
    fs::path relative;
    uint64_t size = 0;
};

struct Plan {
    fs::path from, to;
    std::vector<Item> files;
    uint64_t bytes = 0;
    bool sameDrive = false;
    std::optional<uint64_t> free;
    std::string problem;
};

fs::path ResolveTarget(const season_game::Target& target, const std::wstring& chosen);

Plan Check(const season_game::Target& target, const fs::path& from, const std::wstring& chosen,
           const uninstall_pick::Guard& guard, const std::vector<fs::path>& avoid = {});
std::string SpaceProblem(const fs::path& to, uint64_t needed, std::optional<uint64_t> free);
std::string GbText(uint64_t bytes);

using ProgressFn =
    std::function<void(const std::string& stage, std::optional<double> fraction, const std::string& detail)>;
using VerifyFn = std::function<std::string(const fs::path& staged)>;
void Move(const Plan& plan, const ProgressFn& progress, const VerifyFn& verify, const CancelToken& cancel);

int RemoveOld(const season_game::Target& target, const fs::path& from);

inline constexpr const char* NotInstalledText = "Install the game first.";
inline constexpr const char* EmptyText = "Pick a folder.";
inline constexpr const char* FileText = "Pick a folder, not a file.";
inline constexpr const char* SameText = "The game is already there.";
inline constexpr const char* InsideText = "Pick a folder outside the game folder.";
inline constexpr const char* NotEmptyText = "That folder isn't empty. Pick another one.";
inline constexpr const char* RefusedText = "RWND can't use this folder. Pick another one.";
inline constexpr const char* SourceText = "RWND can't move this copy. Move it by hand.";
inline constexpr const char* NoListText = "RWND can't move this game yet.";

}
