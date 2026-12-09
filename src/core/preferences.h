#pragma once
#include <map>
#include <optional>
#include <string>

#include "core/json.h"

namespace rwnd {

struct DownloadStop {
    std::string folder, kind, text, at;
};

struct SeasonPrefs {
    std::string gamePath;
    std::string downloadSize = "full";
    std::optional<std::string> steamDownloadFolder;
    std::optional<double> mouseMultiplier;
    std::optional<int> fpsLimit;
    std::optional<int> windowMode;
    std::optional<std::string> resolution;
    bool vulkan = false;
    bool vulkanAsked = false;
    Json ToJson() const;
    static SeasonPrefs FromJson(const Json& json);
};

struct Preferences {
    std::string gamePath;
    bool trayHintShown = false;
    bool friendNotifications = true;
    bool messageNotifications = true;
    bool keepInTray = true;
    std::optional<std::string> gameSetupFor;
    std::optional<std::string> steamDownloadFolder;
    bool updateNotifications = true;
    std::optional<int> fpsLimit;
    std::optional<double> mouseMultiplier;
    std::optional<int> windowMode;
    std::optional<std::string> resolution;
    std::string legalAccepted;
    std::string downloadSize = "full";
    std::optional<DownloadStop> downloadStop;
    std::optional<std::string> overlayKey;
    bool setupSkipped = false;
    std::map<std::string, SeasonPrefs> seasons;

    static Preferences Load();
    void Save() const;
    static std::string SetupKey();
    bool NeedsGameSetup() const { return gamePath.empty() || gameSetupFor != SetupKey(); }

    Json ToJson() const;
    static Preferences FromJson(const Json& json);
};

}
