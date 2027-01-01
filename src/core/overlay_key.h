#pragma once
#include <optional>
#include <string>

#include "core/util.h"

namespace rwnd::overlay_key {

inline constexpr const char* Default = "Shift+F2";

struct Key {
    bool ctrl = false, alt = false, shift = false;
    std::string name;
};

std::optional<Key> Parse(const std::string& text);
std::string Format(const Key& key);
std::optional<std::string> Normalize(const std::string& text);
std::string Refusal(const std::string& text);

fs::path SettingsFile(const fs::path& copyRoot);
bool Apply(const fs::path& copyRoot, const std::string& text);
std::string Applied(const fs::path& copyRoot);

bool ApplyFrameLimit(const fs::path& copyRoot, int fps);
int AppliedFrameLimit(const fs::path& copyRoot);

inline constexpr const char* TrackerDefault = "Shift+F3";
inline constexpr int TrackerMinSize = 80, TrackerMaxSize = 125, TrackerDefaultSize = 100;
struct Tracker {
    bool on = false;
    std::string key = TrackerDefault;
    bool hold = false;
    int size = TrackerDefaultSize;
    bool tip = true;
    bool operator==(const Tracker&) const = default;
};
bool Covers(const std::string& overlayKey, const std::string& key);
bool CanHold(const std::string& key);
std::string TrackerKeyFor(const std::string& overlayKey);
bool ApplyTracker(const fs::path& copyRoot, const Tracker& tracker);
Tracker AppliedTracker(const fs::path& copyRoot);

}
