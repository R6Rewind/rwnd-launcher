#include "core/depot_state.h"

#include <miniz.h>

#include <cstdlib>
#include <vector>

namespace rwnd::depot_state {

namespace {
constexpr size_t MaxFile = 1u << 20;
constexpr size_t MaxInflated = 1u << 20;

bool Varint(std::span<const uint8_t> b, size_t& at, uint64_t& value) {
    value = 0;
    for (int shift = 0; shift < 64 && at < b.size(); shift += 7) {
        uint8_t byte = b[at++];
        value |= static_cast<uint64_t>(byte & 0x7F) << shift;
        if ((byte & 0x80) == 0) return true;
    }
    return false;
}

bool Skip(std::span<const uint8_t> b, size_t& at, uint64_t wire) {
    uint64_t n = 0;
    switch (wire) {
        case 0:
            return Varint(b, at, n);
        case 1:
            if (b.size() - at < 8) return false;
            at += 8;
            return true;
        case 2:
            if (!Varint(b, at, n) || n > b.size() - at) return false;
            at += static_cast<size_t>(n);
            return true;
        case 5:
            if (b.size() - at < 4) return false;
            at += 4;
            return true;
        default:
            return false;
    }
}

std::optional<std::map<uint32_t, uint64_t>> ParseMessage(std::span<const uint8_t> b) {
    std::map<uint32_t, uint64_t> out;
    size_t at = 0;
    while (at < b.size()) {
        uint64_t tag = 0;
        if (!Varint(b, at, tag)) return std::nullopt;
        uint64_t field = tag >> 3, wire = tag & 7;
        if (field != 1 || wire != 2) {
            if (!Skip(b, at, wire)) return std::nullopt;
            continue;
        }
        uint64_t length = 0;
        if (!Varint(b, at, length) || length > b.size() - at) return std::nullopt;
        std::span<const uint8_t> entry = b.subspan(at, static_cast<size_t>(length));
        at += static_cast<size_t>(length);
        uint64_t key = 0, value = 0;
        size_t e = 0;
        while (e < entry.size()) {
            uint64_t t = 0;
            if (!Varint(entry, e, t)) return std::nullopt;
            if ((t >> 3) == 1 && (t & 7) == 0) {
                if (!Varint(entry, e, key)) return std::nullopt;
            } else if ((t >> 3) == 2 && (t & 7) == 0) {
                if (!Varint(entry, e, value)) return std::nullopt;
            } else if (!Skip(entry, e, t & 7))
                return std::nullopt;
        }
        if (key > UINT32_MAX) return std::nullopt;
        out[static_cast<uint32_t>(key)] = value;
    }
    return out;
}
}

std::optional<std::map<uint32_t, uint64_t>> Parse(std::span<const uint8_t> fileBytes) {
    if (fileBytes.empty() || fileBytes.size() > MaxFile) return std::nullopt;
    size_t length = 0;
    void* inflated = tinfl_decompress_mem_to_heap(fileBytes.data(), fileBytes.size(), &length, 0);
    if (!inflated) return std::nullopt;
    std::vector<uint8_t> message;
    if (length <= MaxInflated)
        message.assign(static_cast<uint8_t*>(inflated), static_cast<uint8_t*>(inflated) + length);
    mz_free(inflated);
    if (length > MaxInflated) return std::nullopt;
    return ParseMessage(message);
}

bool Unfinished(const fs::path& root) {
    fs::path config = root / L".DepotDownloader" / L"depot.config";
    try {
        if (!FileExists(config) || FileLength(config) > MaxFile) return false;
        auto manifests = Parse(ReadAllBytes(config));
        if (!manifests) return false;
        for (auto& [depot, manifest] : *manifests)
            if (manifest == UnfinishedManifest) return true;
    } catch (const Error&) {
    }
    return false;
}

}
