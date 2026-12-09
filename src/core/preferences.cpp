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
    WriteAllText(FilePath(), rwnd::ToJson(ToJson()));
}

}
