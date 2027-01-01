#include "core/preferences.h"

#include "core/installation.h"
#include "core/instance_folders.h"

namespace rwnd {

static fs::path FilePath() {
    return fs::path(InstanceFolders::DataDirectory()) / L"preferences.json";
}

std::string Preferences::SetupKey() {
    if (Installation::IsReleaseBuild() && Installation::IsInstalledHere())
        return Installation::InstallId().value_or("installed");
    return "development";
}

SeasonPrefs SeasonPrefs::FromJson(const Json& json) {
    SeasonPrefs p;
    p.gamePath = GetString(json, "GamePath").value_or("");
    std::string size = GetString(json, "DownloadSize").value_or("full");
    p.downloadSize = size == "medium" || size == "small" ? size : "full";
    p.steamDownloadFolder = GetString(json, "SteamDownloadFolder");
    p.mouseMultiplier = GetDouble(json, "MouseSensitivityMultiplier");
    if (auto fps = GetInt(json, "FpsLimit")) p.fpsLimit = static_cast<int>(*fps);
    if (auto mode = GetInt(json, "WindowMode"); mode && *mode >= 0 && *mode <= 2)
        p.windowMode = static_cast<int>(*mode);
    p.resolution = GetString(json, "Resolution");
    p.vulkan = GetBool(json, "Vulkan").value_or(false);
    p.vulkanAsked = GetBool(json, "VulkanAsked").value_or(false) || p.vulkan;
    return p;
}

Json SeasonPrefs::ToJson() const {
    Json j = Json::object();
    j["GamePath"] = gamePath;
    j["DownloadSize"] = downloadSize;
    j["SteamDownloadFolder"] = steamDownloadFolder ? Json(*steamDownloadFolder) : Json(nullptr);
    j["MouseSensitivityMultiplier"] = mouseMultiplier ? Json(*mouseMultiplier) : Json(nullptr);
    j["FpsLimit"] = fpsLimit ? Json(*fpsLimit) : Json(nullptr);
    if (windowMode) j["WindowMode"] = *windowMode;
    if (resolution) j["Resolution"] = *resolution;
    if (vulkan) j["Vulkan"] = true;
    if (vulkanAsked) j["VulkanAsked"] = true;
    return j;
}

TrackerPrefs TrackerPrefs::FromJson(const Json& json) {
    TrackerPrefs t;
    if (!json.is_object()) return t;
    auto flag = [&](const char* name) -> std::optional<bool> {
        auto it = json.find(name);
        return it != json.end() && it->is_boolean() ? std::optional(it->get<bool>()) : std::nullopt;
    };
    t.on = flag("On").value_or(false);
    if (auto it = json.find("Key"); it != json.end() && it->is_string())
        t.key = overlay_key::Normalize(it->get<std::string>());
    if (!t.key || overlay_key::CanHold(*t.key)) t.hold = flag("Hold");
    if (auto it = json.find("Size"); it != json.end() && it->is_number_integer())
        if (const int64_t size = it->get<int64_t>();
            size >= overlay_key::TrackerMinSize && size <= overlay_key::TrackerMaxSize)
            t.size = static_cast<int>(size);
    t.tip = flag("Tip");
    return t;
}

Json TrackerPrefs::ToJson() const {
    Json j = Json::object();
    if (on) j["On"] = true;
    if (key) j["Key"] = *key;
    if (hold) j["Hold"] = *hold;
    if (size) j["Size"] = *size;
    if (tip) j["Tip"] = *tip;
    return j;
}

static std::string TrackerKey(const TrackerPrefs& tracker, const std::string& overlay) {
    const std::string key =
        overlay_key::Normalize(tracker.key.value_or("")).value_or(overlay_key::TrackerKeyFor(overlay));
    return overlay_key::Covers(overlay, key) ? overlay_key::TrackerKeyFor(overlay) : key;
}

overlay_key::Tracker Preferences::Tracker() const {
    overlay_key::Tracker t;
    t.on = tracker.on;
    t.key = TrackerKey(tracker, OverlayKey());
    t.hold = tracker.hold.value_or(false) && overlay_key::CanHold(t.key);
    t.size = tracker.size.value_or(overlay_key::TrackerDefaultSize);
    t.tip = tracker.tip.value_or(true);
    return t;
}

void Preferences::SetOverlayKey(const std::string& text) {
    auto key = overlay_key::Normalize(text);
    if (!key) Throw(ErrorKind::Argument, overlay_key::Refusal(text));
    if (tracker.on)
        if (const std::string used = Tracker().key; overlay_key::Covers(*key, used))
            Throw(ErrorKind::Argument,
                  *key == used ? "The stats tracker uses that one." : "The stats tracker uses " + used + ".");
    overlayKey = *key;
}

void Preferences::ChangeTracker(const Json& change) {
    if (!change.is_object()) Throw(ErrorKind::Argument, "Nothing to change.");
    TrackerPrefs next = tracker;
    auto flag = [&](const char* name) -> std::optional<bool> {
        auto it = change.find(name);
        if (it == change.end()) return std::nullopt;
        if (!it->is_boolean()) Throw(ErrorKind::Argument, "Pick on or off.");
        return it->get<bool>();
    };
    if (auto on = flag("on")) next.on = *on;
    if (auto hold = flag("hold")) next.hold = *hold;
    if (auto tip = flag("tip")) next.tip = *tip;
    if (auto it = change.find("size"); it != change.end()) {
        const int64_t size = it->is_number_integer() ? it->get<int64_t>() : 0;
        if (size < overlay_key::TrackerMinSize || size > overlay_key::TrackerMaxSize)
            Throw(ErrorKind::Argument, "Pick a size from 80 to 125 percent.");
        next.size = static_cast<int>(size);
    }
    if (auto it = change.find("key"); it != change.end()) {
        if (it->is_null())
            next.key.reset();
        else {
            const std::string text = it->is_string() ? it->get<std::string>() : std::string();
            next.key = overlay_key::Normalize(text);
            if (!next.key) Throw(ErrorKind::Argument, overlay_key::Refusal(text));
            if (const std::string overlay = OverlayKey(); overlay_key::Covers(overlay, *next.key))
                Throw(ErrorKind::Argument,
                      *next.key == overlay ? "The overlay uses that one." : overlay + " already opens the overlay.");
        }
    }
    if ((change.contains("key") || change.contains("hold")) && next.hold.value_or(false) &&
        !overlay_key::CanHold(TrackerKey(next, OverlayKey())))
        Throw(ErrorKind::Argument, "Pause can't be held. Pick another key.");
    tracker = next;
    if (const std::string used = Tracker().key; tracker.on && used != tracker.key.value_or(overlay_key::TrackerDefault))
        tracker.key = used;
}

Preferences Preferences::FromJson(const Json& json) {
    Preferences p;
    p.gamePath = GetString(json, "GamePath").value_or("");
    p.trayHintShown = GetBool(json, "TrayHintShown").value_or(false);
    p.friendNotifications = GetBool(json, "FriendNotifications").value_or(true);
    p.keepInTray = GetBool(json, "KeepInTray").value_or(true);
    p.setupSkipped = GetBool(json, "SetupSkipped").value_or(false);
    p.gameSetupFor = GetString(json, "GameSetupFor");
    p.steamDownloadFolder = GetString(json, "SteamDownloadFolder");
    p.updateNotifications = GetBool(json, "UpdateNotifications").value_or(true);
    std::string size = GetString(json, "DownloadSize").value_or("full");
    p.mouseMultiplier = GetDouble(json, "MouseSensitivityMultiplier");
    if (auto fps = GetInt(json, "FpsLimit")) p.fpsLimit = static_cast<int>(*fps);
    if (auto mode = GetInt(json, "WindowMode"); mode && *mode >= 0 && *mode <= 2)
        p.windowMode = static_cast<int>(*mode);
    p.resolution = GetString(json, "Resolution");
    p.downloadSize = size == "medium" || size == "small" ? size : "full";
    p.messageNotifications = GetBool(json, "MessageNotifications").value_or(true);
    p.legalAccepted = GetString(json, "LegalAccepted").value_or("");
    p.overlayKey = GetString(json, "OverlayKey");
    if (auto it = json.find("Seasons"); it != json.end() && it->is_object())
        for (auto& [id, value] : it->items())
            if (value.is_object() && !id.empty() && id.size() <= 32) p.seasons[id] = SeasonPrefs::FromJson(value);
    if (auto it = json.find("Addons"); it != json.end() && it->is_object())
        if (auto t = it->find("StatsTracker"); t != it->end()) p.tracker = TrackerPrefs::FromJson(*t);
    if (auto it = json.find("DownloadStop"); it != json.end() && it->is_object()) {
        DownloadStop stop{GetString(*it, "Folder").value_or(""), GetString(*it, "Kind").value_or(""),
                          GetString(*it, "Text").value_or(""), GetString(*it, "At").value_or("")};
        if (!stop.folder.empty() && !stop.kind.empty()) p.downloadStop = stop;
    }
    return p;
}

Json Preferences::ToJson() const {
    Json j = Json::object();
    j["GamePath"] = gamePath;
    j["TrayHintShown"] = trayHintShown;
    j["FriendNotifications"] = friendNotifications;
    j["KeepInTray"] = keepInTray;
    if (setupSkipped) j["SetupSkipped"] = true;
    j["GameSetupFor"] = gameSetupFor ? Json(*gameSetupFor) : Json(nullptr);
    j["SteamDownloadFolder"] = steamDownloadFolder ? Json(*steamDownloadFolder) : Json(nullptr);
    j["UpdateNotifications"] = updateNotifications;
    j["DownloadSize"] = downloadSize;
    j["MouseSensitivityMultiplier"] = mouseMultiplier ? Json(*mouseMultiplier) : Json(nullptr);
    j["FpsLimit"] = fpsLimit ? Json(*fpsLimit) : Json(nullptr);
    if (windowMode) j["WindowMode"] = *windowMode;
    if (resolution) j["Resolution"] = *resolution;
    j["MessageNotifications"] = messageNotifications;
    if (!legalAccepted.empty()) j["LegalAccepted"] = legalAccepted;
    if (overlayKey) j["OverlayKey"] = *overlayKey;
    if (!seasons.empty()) {
        Json s = Json::object();
        for (auto& [id, value] : seasons) s[id] = value.ToJson();
        j["Seasons"] = s;
    }
    if (Json t = tracker.ToJson(); !t.empty()) j["Addons"] = Json{{"StatsTracker", t}};
    if (downloadStop)
        j["DownloadStop"] = Json{{"Folder", downloadStop->folder},
                                 {"Kind", downloadStop->kind},
                                 {"Text", downloadStop->text},
                                 {"At", downloadStop->at}};
    return j;
}

Preferences Preferences::Load() {
    try {
        if (FileExists(FilePath())) {
            Json json = ParseJson(ReadAllText(FilePath()));
            if (json.is_object()) return FromJson(json);
        }
    } catch (const Error& e) {
        if (e.kind != ErrorKind::IO && e.kind != ErrorKind::InvalidData && e.kind != ErrorKind::UnauthorizedAccess)
            throw;
    }
    return Preferences();
}

void Preferences::Save() const {
    CreateDirectories(InstanceFolders::DataDirectory());
    WriteAllTextReplace(FilePath(), rwnd::ToJson(ToJson()));
}

}
