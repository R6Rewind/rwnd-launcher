#include "core/seasons.h"

#include <algorithm>

#include "core/util.h"

namespace rwnd::seasons {

const Known* Find(const std::string& id) {
    for (const auto& k : KnownSeasons)
        if (id == k.id) return &k;
    return nullptr;
}

static bool IdShape(const std::string& id) {
    if (id.empty() || id.size() > 32) return false;
    for (char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}

static std::string Short(const Json& object, std::string_view name, size_t max) {
    std::string value = GetString(object, name).value_or("");
    if (value.size() > max) value.resize(max);
    for (char& c : value)
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    return value;
}

std::vector<Season> Parse(const Json& body) {
    std::vector<Season> out;
    const Json* list = body.is_object() ? Field(body, "seasons") : nullptr;
    if (!list || !list->is_array()) return out;
    for (const auto& s : *list) {
        if (out.size() >= 16) break;
        if (!s.is_object()) continue;
        Season season;
        season.id = Short(s, "id", 32);
        if (!IdShape(season.id)) continue;
        season.name = Short(s, "name", 40);
        season.code = Short(s, "code", 8);
        season.current = GetBool(s, "current").value_or(false);
        season.access = season.current || GetBool(s, "access").value_or(false);
        season.preinstall = !season.current && GetBool(s, "preinstall").value_or(false);
        season.open = !season.current && GetBool(s, "open").value_or(false);
        season.access = season.access || season.open;
        season.ended = GetBool(s, "ended").value_or(false);
        if (!season.current && !Find(season.id)) continue;
        out.push_back(std::move(season));
    }
    std::stable_partition(out.begin(), out.end(), [](const Season& s) { return s.current; });
    return out;
}

Json Describe(const std::vector<Season>& seasons, const std::function<bool(const std::string&)>& installed) {
    Json out = Json::array();
    for (const auto& s : seasons) {
        bool here = s.current || (installed && installed(s.id));
        out.push_back({{"id", s.id},
                       {"name", s.name},
                       {"code", s.code},
                       {"current", s.current},
                       {"access", s.access},
                       {"installed", here},
                       {"version", nullptr},
                       {"canInstall", !s.current && (s.access || s.preinstall)},
                       {"open", s.open},
                       {"ended", s.ended}});
    }
    return out;
}

}
