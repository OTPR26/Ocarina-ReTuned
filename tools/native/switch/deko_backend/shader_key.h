// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace RetunedDeko {

struct ShaderKeyView {
    int stage = 0;
    std::string_view source;
};

struct ShaderKey {
    int stage = 0;
    std::string source;
};

inline size_t HashBytes(std::string_view data, uint64_t seed = 14695981039346656037ULL) noexcept {
    uint64_t h = seed;
    for (unsigned char c : data) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return static_cast<size_t>(h);
}

struct ShaderKeyHash {
    using is_transparent = void;
    size_t operator()(const ShaderKey& key) const noexcept {
        return HashBytes(key.source, 14695981039346656037ULL ^ static_cast<uint64_t>(key.stage) * 0x9e3779b97f4a7c15ULL);
    }
    size_t operator()(const ShaderKeyView& key) const noexcept {
        return HashBytes(key.source, 14695981039346656037ULL ^ static_cast<uint64_t>(key.stage) * 0x9e3779b97f4a7c15ULL);
    }
};

struct ShaderKeyEqual {
    using is_transparent = void;
    bool operator()(const ShaderKey& a, const ShaderKey& b) const noexcept {
        return a.stage == b.stage && a.source == b.source;
    }
    bool operator()(const ShaderKey& a, const ShaderKeyView& b) const noexcept {
        return a.stage == b.stage && a.source == b.source;
    }
    bool operator()(const ShaderKeyView& a, const ShaderKey& b) const noexcept {
        return a.stage == b.stage && a.source == b.source;
    }
};

struct NativeTextureKey {
    uint64_t contentHash = 0;
    uint32_t physicalAddress = 0;
    unsigned width = 0;
    unsigned height = 0;
    unsigned formatAndType = 0;
    bool operator==(const NativeTextureKey&) const noexcept = default;
};

struct NativeTextureKeyHash {
    size_t operator()(const NativeTextureKey& k) const noexcept {
        uint64_t h = k.contentHash;
        h ^= static_cast<uint64_t>(k.physicalAddress) * 0x9e3779b97f4a7c15ULL;
        h ^= (static_cast<uint64_t>(k.width) << 32 | k.height) * 0xbf58476d1ce4e5b9ULL;
        h ^= static_cast<uint64_t>(k.formatAndType) * 0x94d049bb133111ebULL;
        h ^= h >> 30;
        h *= 0xbf58476d1ce4e5b9ULL;
        h ^= h >> 27;
        return static_cast<size_t>(h);
    }
};

} // namespace RetunedDeko
