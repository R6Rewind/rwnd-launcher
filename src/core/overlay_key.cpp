#include "core/overlay_key.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <vector>

namespace rwnd::overlay_key {

namespace {

std::string Lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string TrimSpaces(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    return s.substr(a, b - a);
}

constexpr std::array<const char*, 8> Named = {"Insert", "Delete",   "Home",  "End",
                                              "PageUp", "PageDown", "Pause", "ScrollLock"};

std::optional<std::string> KeyName(const std::string& part) {
    const std::string low = Lower(part);
    if (low.size() >= 2 && low[0] == 'f') {
        const std::string digits = low.substr(1);
        if (digits.size() <= 2 && std::isdigit(static_cast<unsigned char>(digits[0])) &&
            (digits.size() == 1 || std::isdigit(static_cast<unsigned char>(digits[1])))) {
            const int n = std::stoi(digits);
            if (n >= 1 && n <= 12 && digits[0] != '0') return "F" + std::to_string(n);
        }
    }
    for (auto name : Named)
        if (low == Lower(name)) return std::string(name);
    if (low == "del") return std::string("Delete");
    if (low == "ins") return std::string("Insert");
    if (low.size() == 1 && std::isalnum(static_cast<unsigned char>(low[0])))
        return std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(low[0]))));
    return std::nullopt;
}

struct Parsed {
    std::optional<Key> key;
    std::string why;
};

Parsed Read(const std::string& text) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (;;) {
        size_t plus = text.find('+', start);
        parts.push_back(TrimSpaces(text.substr(start, plus == std::string::npos ? std::string::npos : plus - start)));
        if (plus == std::string::npos) break;
        start = plus + 1;
    }
    if (parts.empty() || parts.back().empty()) return {std::nullopt, "Pick a key."};
    Key key;
    for (size_t i = 0; i + 1 < parts.size(); i++) {
        const std::string m = Lower(parts[i]);
        bool* flag = m == "ctrl" || m == "control" ? &key.ctrl
                     : m == "alt"                  ? &key.alt
                     : m == "shift"                ? &key.shift
                                                   : nullptr;
        if (!flag || *flag) return {std::nullopt, "Use Ctrl, Alt or Shift with one key."};
        *flag = true;
    }
    auto name = KeyName(parts.back());
    if (!name) return {std::nullopt, "Use F1-F12, a letter, a number or Insert/Home/End/Page keys."};
    key.name = *name;
    const bool character = key.name.size() == 1;
    if (character && !key.ctrl && !key.alt) return {std::nullopt, "Letters and numbers need Ctrl or Alt."};
    if (key.alt && !key.ctrl && key.name == "F4") return {std::nullopt, "Alt+F4 closes the game."};
    if (key.ctrl && key.alt && key.name == "Delete") return {std::nullopt, "Windows uses that one."};
    if (!key.ctrl && !key.alt && !key.shift && key.name == "F12")
        return {std::nullopt, "F12 is Steam's screenshot key."};
    return {key, ""};
}

}

std::optional<Key> Parse(const std::string& text) {
    return Read(text).key;
}

std::string Format(const Key& key) {
    std::string out;
    if (key.ctrl) out += "Ctrl+";
    if (key.alt) out += "Alt+";
    if (key.shift) out += "Shift+";
    return out + key.name;
}

std::optional<std::string> Normalize(const std::string& text) {
    auto key = Parse(text);
    if (!key) return std::nullopt;
    return Format(*key);
}

std::string Refusal(const std::string& text) {
    return Read(text).why;
}

fs::path SettingsFile(const fs::path& copyRoot) {
    return copyRoot / L"rewind-overlay.ini";
}

bool Apply(const fs::path& copyRoot, const std::string& text) {
    auto canonical = Normalize(text);
    if (!canonical) return false;
    CreateDirectories(copyRoot);
    if (!WritePrivateProfileStringW(L"overlay", L"hotkey", Widen(*canonical).c_str(), SettingsFile(copyRoot).c_str()))
        ThrowLastError("Couldn't save the overlay key");
    return true;
}

std::string Applied(const fs::path& copyRoot) {
    wchar_t value[64]{};
    GetPrivateProfileStringW(L"overlay", L"hotkey", L"", value, 64, SettingsFile(copyRoot).c_str());
    return Narrow(value);
}

bool ApplyFrameLimit(const fs::path& copyRoot, int fps) {
    const int value = fps > 0 ? fps : 0;
    if (AppliedFrameLimit(copyRoot) == value) return false;
    CreateDirectories(copyRoot);
    if (!WritePrivateProfileStringW(L"game", L"fps_limit", std::to_wstring(value).c_str(),
                                    SettingsFile(copyRoot).c_str()))
        ThrowLastError("Couldn't save the FPS limit");
    return true;
}

int AppliedFrameLimit(const fs::path& copyRoot) {
    return static_cast<int>(GetPrivateProfileIntW(L"game", L"fps_limit", 0, SettingsFile(copyRoot).c_str()));
}

namespace {

std::wstring OverlayValue(const fs::path& copyRoot, const wchar_t* name) {
    wchar_t value[64]{};
    GetPrivateProfileStringW(L"overlay", name, L"", value, 64, SettingsFile(copyRoot).c_str());
    return value;
}

}

bool Covers(const std::string& overlayKey, const std::string& key) {
    const auto o = Parse(overlayKey), k = Parse(key);
    if (!o || !k || (o->ctrl && !k->ctrl) || (o->alt && !k->alt) || (o->shift && !k->shift)) return false;
    const auto breakKey = [](const Key& x) { return x.ctrl && (x.name == "Pause" || x.name == "ScrollLock"); };
    return o->name == k->name || (breakKey(*o) && breakKey(*k));
}

bool CanHold(const std::string& key) {
    const auto k = Parse(key);
    return k && k->name != "Pause";
}

std::string TrackerKeyFor(const std::string& overlayKey) {
    return Covers(overlayKey, TrackerDefault) ? "Shift+F4" : TrackerDefault;
}

bool ApplyTracker(const fs::path& copyRoot, const Tracker& tracker) {
    const std::string overlay = Normalize(Applied(copyRoot)).value_or(Default);
    std::string key = Normalize(tracker.key).value_or(TrackerKeyFor(overlay));
    if (Covers(overlay, key)) key = TrackerKeyFor(overlay);
    const std::pair<const wchar_t*, std::wstring> lines[] = {
        {L"tracker", tracker.on ? L"1" : L"0"},
        {L"tracker_key", Widen(key)},
        {L"tracker_hold", tracker.hold && CanHold(key) ? L"1" : L"0"},
        {L"tracker_size", std::to_wstring(std::clamp(tracker.size, TrackerMinSize, TrackerMaxSize))},
        {L"tracker_tip", tracker.tip ? L"1" : L"0"},
    };
    bool changed = false;
    for (auto& [name, value] : lines) {
        if (OverlayValue(copyRoot, name) == value) continue;
        if (!changed) CreateDirectories(copyRoot);
        if (!WritePrivateProfileStringW(L"overlay", name, value.c_str(), SettingsFile(copyRoot).c_str()))
            ThrowLastError("Couldn't save the stats tracker's settings");
        changed = true;
    }
    return changed;
}

Tracker AppliedTracker(const fs::path& copyRoot) {
    Tracker t;
    t.on = OverlayValue(copyRoot, L"tracker") == L"1";
    t.key = Normalize(Narrow(OverlayValue(copyRoot, L"tracker_key"))).value_or(TrackerDefault);
    t.hold = OverlayValue(copyRoot, L"tracker_hold") == L"1" && CanHold(t.key);
    const std::wstring size = OverlayValue(copyRoot, L"tracker_size");
    const bool number = !size.empty() && size.size() <= 6 &&
                        std::all_of(size.begin(), size.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
    t.size = number ? std::clamp(std::stoi(size), TrackerMinSize, TrackerMaxSize) : TrackerDefaultSize;
    t.tip = OverlayValue(copyRoot, L"tracker_tip") != L"0";
    return t;
}

}
