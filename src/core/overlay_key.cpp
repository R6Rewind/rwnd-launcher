#include "core/overlay_key.h"

#include <windows.h>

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

}
