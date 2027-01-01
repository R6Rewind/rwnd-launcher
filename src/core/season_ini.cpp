#include "core/season_ini.h"

#include <windows.h>
#include <knownfolders.h>

namespace rwnd::season_ini {
namespace {

constexpr std::string_view WhiteNoise = "whitenoise", Others = "shadowlegacy";
constexpr uint64_t MaxBytes = 4ull << 20;

fs::path CopyOf(const fs::path& copies, const std::string& side) {
    return copies / Widen(side + ".ini");
}
fs::path PreviousOf(const fs::path& copies, const std::string& side) {
    return copies / Widen(side + ".previous.ini");
}
fs::path OwnerFile(const fs::path& copies) {
    return copies / L"owner.txt";
}

std::optional<Bytes> Read(const fs::path& path) {
    if (!FileExists(path)) return std::nullopt;
    const uint64_t length = FileLength(path);
    if (length == 0 || length > MaxBytes) return std::nullopt;
    return ReadAllBytes(path);
}

void Write(const fs::path& path, const Bytes& bytes) {
    const fs::path temporary = path.wstring() + L".rwnd-tmp";
    WriteAllBytes(temporary, bytes);
    if (ReadAllBytes(temporary) != bytes) Throw(ErrorKind::IO, "The copy of the game settings does not read back.");
    const DWORD attributes = GetFileAttributesW(LongPath(path).c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(LongPath(path).c_str(), attributes & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY));
    MoveReplace(temporary, path);
}

bool Known(std::string_view side) {
    return side == WhiteNoise || side == Others;
}

struct Owner {
    std::string side, next;
};
Owner ReadOwner(const fs::path& copies) {
    Owner owner{std::string(Others), ""};
    if (!FileExists(OwnerFile(copies))) return owner;
    const std::string text = Trim(ReadAllText(OwnerFile(copies)));
    const size_t arrow = text.find('>');
    const std::string side = text.substr(0, arrow), next = arrow == std::string::npos ? "" : text.substr(arrow + 1);
    if (Known(side)) owner.side = side;
    if (Known(next)) owner.next = next;
    return owner;
}
void WriteOwner(const fs::path& copies, const std::string& text) {
    CreateDirectories(copies);
    WriteAllTextReplace(OwnerFile(copies), text);
}

std::string OwnerNow(const fs::path& inUse, const fs::path& copies) {
    const Owner owner = ReadOwner(copies);
    if (owner.next.empty()) return owner.side;
    const auto current = Read(inUse);
    return !current || current == Read(CopyOf(copies, owner.side)) ? owner.side : owner.next;
}

}

fs::path InUse(const std::string& playerId) {
    return KnownFolder(&FOLDERID_Documents) / L"My Games" / L"Rainbow Six - Siege" / Widen(playerId) /
           L"GameSettings.ini";
}

fs::path CopiesFolder(const fs::path& data, const std::string& playerId) {
    return data / L"GameSettings" / Widen(playerId);
}

std::string SideOf(std::string_view season) {
    return std::string(season == WhiteNoise ? WhiteNoise : Others);
}

std::string BeforePlay(const fs::path& inUse, const fs::path& copies, std::string_view season) {
    const std::string side = SideOf(season);
    const char* doing = "reading";
    try {
        const std::string owner = OwnerNow(inUse, copies);
        if (owner == side) {
            if (FileExists(OwnerFile(copies)) && Trim(ReadAllText(OwnerFile(copies))) != side) WriteOwner(copies, side);
            return "";
        }
        doing = "keeping the copy";
        const fs::path kept = CopyOf(copies, owner);
        const auto current = Read(inUse);
        if (current) {
            CreateDirectories(copies);
            if (const auto old = Read(kept); old && *old != *current) Write(PreviousOf(copies, owner), *old);
            Write(kept, *current);
        }
        doing = "putting back";
        const auto own = Read(CopyOf(copies, side));
        if (own) {
            WriteOwner(copies, owner + ">" + side);
            CreateDirectories(inUse.parent_path());
            Write(inUse, *own);
        }
        WriteOwner(copies, side);
        return "settings-copy " + owner + "=" + (current ? "kept" : "none") + " " + side + "=" +
               (own       ? "put back"
                : current ? "taken over"
                          : "none");
    } catch (const Error& e) {
        if (e.kind == ErrorKind::Canceled) throw;
        try {
            DeleteFileIfExists(inUse.wstring() + L".rwnd-tmp");
        } catch (const Error&) {
        }
        return std::string("settings-copy failed ") + doing;
    }
}

fs::path FileOf(const fs::path& inUse, const fs::path& copies, std::string_view season) {
    const std::string side = SideOf(season);
    try {
        if (OwnerNow(inUse, copies) != side && FileExists(CopyOf(copies, side))) return CopyOf(copies, side);
    } catch (const Error&) {
    }
    return inUse;
}

std::string WithSettings(const std::string& ini, std::string_view season, const SeasonPrefs& prefs,
                         first_run::Size size) {
    std::string out = first_run::CapTexturePreset(ini, size);
    if (prefs.mouseMultiplier)
        out = first_run::SetIniValue(out, "INPUT", "MouseSensitivityMultiplierUnit",
                                     first_run::FormatMouseMultiplier(*prefs.mouseMultiplier));
    if (prefs.fpsLimit && season != WhiteNoise)
        out = first_run::SetIniValue(out, "DISPLAY", "FPSLimit", std::to_string(*prefs.fpsLimit));
    return first_run::ApplyDisplay(out, prefs.windowMode, prefs.resolution);
}

}
