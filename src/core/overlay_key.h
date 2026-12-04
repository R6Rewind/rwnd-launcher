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

}
