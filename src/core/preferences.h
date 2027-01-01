#pragma once
#include <map>
#include <optional>
#include <string>

#include "core/json.h"
#include "core/overlay_key.h"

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

struct TrackerPrefs {
    bool on = false;
    std::optional<std::string> key;
    std::optional<bool> hold;
    std::optional<int> size;
    std::optional<bool> tip;
    Json ToJson() const;
    static TrackerPrefs FromJson(const Json& json);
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
    TrackerPrefs tracker;

    std::string OverlayKey() const {
        return overlay_key::Normalize(overlayKey.value_or(overlay_key::Default)).value_or(overlay_key::Default);
    }
    overlay_key::Tracker Tracker() const;
    void SetOverlayKey(const std::string& text);
    void ChangeTracker(const Json& change);

    static Preferences Load();
    void Save() const;
    static std::string SetupKey();
    bool NeedsGameSetup() const { return gamePath.empty() || gameSetupFor != SetupKey(); }

    Json ToJson() const;
    static Preferences FromJson(const Json& json);
};

}
