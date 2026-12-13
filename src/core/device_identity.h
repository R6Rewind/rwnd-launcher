#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rwnd::device_identity {

struct Component {
    std::string kind;
    std::string hash;
    bool operator==(const Component&) const = default;
};

struct Extra;
struct Pending;

struct Result {
    std::vector<Component> components;
};

std::string HashComponent(std::string_view kind, std::string_view normalized);
Extra ParseExtra(const std::vector<std::string>& names);
Result Collect(const Extra& extra);
std::shared_ptr<Pending> Begin(const Extra& extra);
std::vector<Component> Finish(const std::shared_ptr<Pending>& pending, int timeoutMs);

}
