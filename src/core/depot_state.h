#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <span>

#include "core/util.h"

namespace rwnd::depot_state {

inline constexpr uint64_t UnfinishedManifest = UINT64_MAX;

std::optional<std::map<uint32_t, uint64_t>> Parse(std::span<const uint8_t> fileBytes);
bool Unfinished(const fs::path& root);

}
