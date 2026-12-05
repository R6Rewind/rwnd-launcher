#pragma once
#include <string>
#include <vector>

#include "core/first_run.h"
#include "core/season_game.h"
#include "core/util.h"

namespace rwnd::uninstall_pick {

struct Guard {
    std::vector<fs::path> exact;
    std::vector<fs::path> within;
    std::vector<fs::path> ubisoft;
};
Guard SystemGuard();

std::string Refusal(const fs::path& folder, const Guard& guard);
inline constexpr const char* DriveRootText = "A whole drive. Remove it by hand.";
inline constexpr const char* SteamText = "Steam's own copy. Remove it in Steam.";
inline constexpr const char* UbisoftText = "Ubisoft Connect's copy. Remove it there.";
inline constexpr const char* SystemText = "A Windows folder. Remove it by hand.";
inline constexpr const char* LinkText = "A linked folder. Remove it by hand.";

struct Item {
    std::string id;
    std::string name;
    fs::path path;
    int64_t bytes = 0;
    std::string blocked;
    first_run::UninstallPlan plan;
};

Item GameItem(std::string id, std::string name, const fs::path& shown, first_run::UninstallPlan plan,
              const std::vector<fs::path>& folders, const Guard& guard);

first_run::UninstallPlan SeasonPlan(const season_game::Target& target, const fs::path& game, const fs::path& copiesRoot,
                                    std::vector<fs::path>& copies);

bool GameRunsIn(const std::vector<fs::path>& folders);

}
