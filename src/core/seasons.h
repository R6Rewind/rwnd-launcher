#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/json.h"

namespace rwnd::seasons {

inline constexpr const char* Current = "parabellum";

struct Known {
    const char* id;
};
inline constexpr Known KnownSeasons[] = {{"shadowlegacy"}, {"whitenoise"}};
const Known* Find(const std::string& id);

struct Season {
    std::string id, name, code;
    bool current = false, access = false, preinstall = false;
    bool open = false, ended = false;
};

std::vector<Season> Parse(const Json& body);

Json Describe(const std::vector<Season>& seasons, const std::function<bool(const std::string&)>& installed);

}
