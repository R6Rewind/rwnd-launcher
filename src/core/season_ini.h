#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "core/first_run.h"
#include "core/preferences.h"
#include "core/util.h"

namespace rwnd::season_ini {

fs::path InUse(const std::string& playerId);
fs::path CopiesFolder(const fs::path& data, const std::string& playerId);

std::string SideOf(std::string_view season);

std::string BeforePlay(const fs::path& inUse, const fs::path& copies, std::string_view season);

fs::path FileOf(const fs::path& inUse, const fs::path& copies, std::string_view season);

std::string WithSettings(const std::string& ini, std::string_view season, const SeasonPrefs& prefs,
                         first_run::Size size);

}
