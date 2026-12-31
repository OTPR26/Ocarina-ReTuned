// SPDX-License-Identifier: GPL-2.0-or-later
// Runtime game-derived UI icon atlases decoded directly from the player's own
// OoT3D RomFS (menu/<lang>/icon_item_menu00.ctxb and menu_okarina_parts00.ctxb).
// No game pixels are shipped in this repository; only container parsing, PICA
// texture decoding, and atlas UV coordinates are described here.
//
// ETC1 block decoding adapted from Scarlet (MIT).
// Copyright (c) 2016 xdaniel (Daniel R.) / DigitalZero Domain.
// Full notice: resources/licenses/scarlet-MIT.txt
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#if !defined(RETUNED_GAME_ICONS_PURE_ONLY)
#include "fast/Fast3dGui.h"
#include "ship/Context.h"
#include "ship/window/Window.h"
#include "ship/window/gui/resource/GuiTexture.h"
#include <imgui.h>
#endif

namespace RetunedFrontend {

struct DecodedGameTexture {
    uint32_t Width = 0;
    uint32_t Height = 0;
    std::vector<uint8_t> Rgba;
};

struct GameIconRect {
    float U0 = 0.f;
    float V0 = 0.f;
    float U1 = 0.f;
    float V1 = 0.f;
    float Aspect = 1.f;
    bool IsSongSheet = false;
    bool Valid = false;
};

namespace GameIconsDetail {

inline uint16_t ReadU16(const uint8_t* p) {
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

inline uint32_t ReadU32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

inline uint64_t ReadU64(const uint8_t* p) {
    return uint64_t(ReadU32(p)) | (uint64_t(ReadU32(p + 4)) << 32);
}

inline uint32_t Morton8x8(uint32_t x, uint32_t y) {
    return (x & 1u) | ((y & 1u) << 1) | ((x & 2u) << 1) |
           ((y & 2u) << 2) | ((x & 4u) << 2) | ((y & 4u) << 3);
}

inline uint8_t ClampU8(int v) {
    return static_cast<uint8_t>(std::clamp(v, 0, 255));
}

inline void DecodeEtc1Block(uint64_t block, std::array<std::array<uint8_t, 3>, 16>& out) {
    static constexpr int kModifiers[8][4] = {
        {2, 8, -2, -8},
        {5, 17, -5, -17},
        {9, 29, -9, -29},
        {13, 42, -13, -42},
        {18, 60, -18, -60},
        {24, 80, -24, -80},
        {33, 106, -33, -106},
        {47, 183, -47, -183},
    };
    const int table1 = int((block >> 37) & 7u);
    const int table2 = int((block >> 34) & 7u);
    const bool diff = ((block >> 33) & 1u) != 0;
    const bool flip = ((block >> 32) & 1u) != 0;

    int r1, g1, b1, r2, g2, b2;
    if (!diff) {
        r1 = int((block >> 60) & 15u) * 17;
        r2 = int((block >> 56) & 15u) * 17;
        g1 = int((block >> 52) & 15u) * 17;
        g2 = int((block >> 48) & 15u) * 17;
        b1 = int((block >> 44) & 15u) * 17;
        b2 = int((block >> 40) & 15u) * 17;
    } else {
        auto signed3 = [](int v) { return v >= 4 ? v - 8 : v; };
        const int r1n = int((block >> 59) & 31u);
        const int g1n = int((block >> 51) & 31u);
        const int b1n = int((block >> 43) & 31u);
        const int r2n = std::clamp(r1n + signed3(int((block >> 56) & 7u)), 0, 31);
        const int g2n = std::clamp(g1n + signed3(int((block >> 48) & 7u)), 0, 31);
        const int b2n = std::clamp(b1n + signed3(int((block >> 40) & 7u)), 0, 31);
        r1 = (r1n << 3) | (r1n >> 2);
        r2 = (r2n << 3) | (r2n >> 2);
        g1 = (g1n << 3) | (g1n >> 2);
        g2 = (g2n << 3) | (g2n >> 2);
        b1 = (b1n << 3) | (b1n >> 2);
        b2 = (b2n << 3) | (b2n >> 2);
    }

    for (int py = 0; py < 4; ++py) {
        for (int px = 0; px < 4; ++px) {
            const int bit = px * 4 + py;
            const int idx = int(((block >> bit) & 1u) | (((block >> (bit + 16)) & 1u) << 1));
            const bool first = (flip && py < 2) || (!flip && px < 2);
            const int mod = kModifiers[first ? table1 : table2][idx];
            const int cr = first ? r1 : r2;
            const int cg = first ? g1 : g2;
            const int cb = first ? b1 : b2;
            auto& dst = out[size_t(py * 4 + px)];
            dst[0] = ClampU8(cr + mod);
            dst[1] = ClampU8(cg + mod);
            dst[2] = ClampU8(cb + mod);
        }
    }
}

inline std::string ReadAsciiUtf16(const std::vector<uint8_t>& buf, size_t offset, size_t byteLen) {
    if ((byteLen & 1u) != 0 || offset > buf.size() || byteLen > buf.size() - offset) return {};
    std::string out;
    out.reserve(byteLen / 2);
    for (size_t i = 0; i < byteLen; i += 2) {
        if (buf[offset + i + 1] != 0 || buf[offset + i] > 127) return {};
        out.push_back(static_cast<char>(buf[offset + i]));
    }
    return out;
}

} // namespace GameIconsDetail

// Decode one single-texture OoT3D CTXB (ETC1, ETC1A4, RGBA4444, or RGBA8888) into linear RGBA8.
inline bool DecodeCtxbRgba(const std::vector<uint8_t>& data, DecodedGameTexture& out) {
    out = {};
    if (data.size() < 72 || data.size() > 9u * 1024u * 1024u) return false;
    if (std::memcmp(data.data(), "ctxb", 4) != 0) return false;

    const uint32_t totalSize = GameIconsDetail::ReadU32(data.data() + 4);
    const uint32_t count = GameIconsDetail::ReadU32(data.data() + 8);
    const uint32_t chunk = GameIconsDetail::ReadU32(data.data() + 16);
    const uint32_t payload = GameIconsDetail::ReadU32(data.data() + 20);
    if (totalSize != data.size() || count != 1 || chunk < 24 ||
        chunk + 48 > data.size() || chunk + 48 != payload)
        return false;
    if (std::memcmp(data.data() + chunk, "tex ", 4) != 0) return false;
    if (GameIconsDetail::ReadU32(data.data() + chunk + 4) != 48 ||
        GameIconsDetail::ReadU32(data.data() + chunk + 8) != 1)
        return false;

    const uint32_t length = GameIconsDetail::ReadU32(data.data() + chunk + 12);
    const uint16_t width = GameIconsDetail::ReadU16(data.data() + chunk + 20);
    const uint16_t height = GameIconsDetail::ReadU16(data.data() + chunk + 22);
    const uint16_t fmt = GameIconsDetail::ReadU16(data.data() + chunk + 24);
    const uint16_t dtype = GameIconsDetail::ReadU16(data.data() + chunk + 26);
    const uint32_t relative = GameIconsDetail::ReadU32(data.data() + chunk + 28);

    if (width < 8 || width > 2048 || height < 8 || height > 2048 ||
        (width % 8) != 0 || (height % 8) != 0 || relative != 0)
        return false;
    if (payload > data.size() || length > data.size() - payload) return false;

    out.Width = width;
    out.Height = height;
    out.Rgba.assign(size_t(width) * size_t(height) * 4u, 0);

    // ETC1 (0x675a) / ETC1A4 (0x675b)
    if (fmt == 0x675a || fmt == 0x675b) {
        const bool alpha4 = (fmt == 0x675b);
        const uint64_t expected = uint64_t(width) * uint64_t(height) / (alpha4 ? 1u : 2u);
        if (length < expected) { out = {}; return false; }
        size_t cursor = payload;
        std::array<std::array<uint8_t, 3>, 16> blockRgb{};
        for (uint32_t ty = 0; ty < height; ty += 8) {
            for (uint32_t tx = 0; tx < width; tx += 8) {
                for (uint32_t by = 0; by < 8; by += 4) {
                    for (uint32_t bx = 0; bx < 8; bx += 4) {
                        uint64_t alpha = ~uint64_t(0);
                        if (alpha4) {
                            alpha = GameIconsDetail::ReadU64(data.data() + cursor);
                            cursor += 8;
                        }
                        const uint64_t color = GameIconsDetail::ReadU64(data.data() + cursor);
                        cursor += 8;
                        GameIconsDetail::DecodeEtc1Block(color, blockRgb);
                        for (uint32_t y = 0; y < 4; ++y) {
                            for (uint32_t x = 0; x < 4; ++x) {
                                const size_t dst = (size_t(ty + by + y) * width + size_t(tx + bx + x)) * 4u;
                                const auto& rgb = blockRgb[size_t(y * 4 + x)];
                                const uint8_t a = uint8_t(((alpha >> ((x * 4 + y) * 4)) & 15u) * 17u);
                                out.Rgba[dst + 0] = rgb[0];
                                out.Rgba[dst + 1] = rgb[1];
                                out.Rgba[dst + 2] = rgb[2];
                                out.Rgba[dst + 3] = a;
                            }
                        }
                    }
                }
            }
        }
        return true;
    }

    // RGBA4444 (fmt=0x6752, dtype=0x8033)
    if (fmt == 0x6752 && dtype == 0x8033) {
        const uint64_t expected = uint64_t(width) * uint64_t(height) * 2u;
        if (length < expected) { out = {}; return false; }
        for (uint32_t y = 0; y < height; ++y) {
            for (uint32_t x = 0; x < width; ++x) {
                const uint32_t tiled = ((y / 8) * (width / 8) + (x / 8)) * 64u +
                                       GameIconsDetail::Morton8x8(x, y);
                const uint16_t v = GameIconsDetail::ReadU16(data.data() + payload + size_t(tiled) * 2u);
                const size_t dst = (size_t(y) * width + size_t(x)) * 4u;
                out.Rgba[dst + 0] = uint8_t(((v >> 12) & 15u) * 17u);
                out.Rgba[dst + 1] = uint8_t(((v >> 8) & 15u) * 17u);
                out.Rgba[dst + 2] = uint8_t(((v >> 4) & 15u) * 17u);
                out.Rgba[dst + 3] = uint8_t((v & 15u) * 17u);
            }
        }
        return true;
    }

    // RGBA8888 (fmt=0x6752, dtype=0x1401)
    if (fmt == 0x6752 && dtype == 0x1401) {
        const uint64_t expected = uint64_t(width) * uint64_t(height) * 4u;
        if (length < expected) { out = {}; return false; }
        for (uint32_t y = 0; y < height; ++y) {
            for (uint32_t x = 0; x < width; ++x) {
                const uint32_t tiled = ((y / 8) * (width / 8) + (x / 8)) * 64u +
                                       GameIconsDetail::Morton8x8(x, y);
                const uint8_t* src = data.data() + payload + size_t(tiled) * 4u;
                const size_t dst = (size_t(y) * width + size_t(x)) * 4u;
                // PICA RGBA8 stores ABGR in memory
                out.Rgba[dst + 0] = src[3];
                out.Rgba[dst + 1] = src[2];
                out.Rgba[dst + 2] = src[1];
                out.Rgba[dst + 3] = src[0];
            }
        }
        return true;
    }

    out = {};
    return false;
}

// Extract one menu/<lang>/<filename> asset from a 3DS Level-3 RomFS image.
inline bool ReadRomFsMenuFile(const std::filesystem::path& path, uint64_t offset, uint64_t size,
                              const std::string& filename, std::vector<uint8_t>& out) {
    out.clear();
    if (path.empty()) return false;
    std::error_code ec;
    const uint64_t fileSize = std::filesystem::file_size(path, ec);
    if (ec || offset > fileSize) return false;
    if (size == 0) size = fileSize - offset;
    if (size > fileSize - offset || size < 44) return false;

    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;

    auto readRange = [&](uint64_t at, uint64_t count, std::vector<uint8_t>& dst) -> bool {
        if (at > size || count > size - at || count > 16u * 1024u * 1024u) return false;
        dst.resize(static_cast<size_t>(count));
        stream.seekg(static_cast<std::streamoff>(offset + at));
        return static_cast<bool>(stream.read(reinterpret_cast<char*>(dst.data()),
                                             static_cast<std::streamsize>(count)));
    };

    std::vector<uint8_t> magic;
    if (!readRange(0, 4, magic)) return false;
    const uint64_t base = GameIconsDetail::ReadU32(magic.data()) == 0x43465649u ? 0x1000u : 0u;
    std::vector<uint8_t> header;
    if (!readRange(base, 40, header)) return false;
    if (GameIconsDetail::ReadU32(header.data()) != 40) return false;

    const uint32_t dirOff = GameIconsDetail::ReadU32(header.data() + 12);
    const uint32_t dirSz = GameIconsDetail::ReadU32(header.data() + 16);
    const uint32_t fileOff = GameIconsDetail::ReadU32(header.data() + 28);
    const uint32_t fileSz = GameIconsDetail::ReadU32(header.data() + 32);
    const uint64_t dataBase = base + GameIconsDetail::ReadU32(header.data() + 36);

    std::vector<uint8_t> dirs, files;
    if (!readRange(base + dirOff, dirSz, dirs) || !readRange(base + fileOff, fileSz, files))
        return false;

    std::map<uint32_t, std::pair<uint32_t, std::string>> dirMap;
    for (size_t p = 0; p + 24 <= dirs.size();) {
        const uint32_t parent = GameIconsDetail::ReadU32(dirs.data() + p);
        const uint32_t nameLen = GameIconsDetail::ReadU32(dirs.data() + p + 20);
        if (nameLen > dirs.size() - p - 24) break;
        dirMap.emplace(uint32_t(p),
                       std::make_pair(parent, GameIconsDetail::ReadAsciiUtf16(dirs, p + 24, nameLen)));
        const size_t step = (24u + nameLen + 3u) & ~size_t(3);
        if (step == 0 || step > dirs.size() - p) break;
        p += step;
    }

    // Prefer EU/US English, otherwise accept any menu/<lang>/ match (icons are identical across regions).
    int bestPriority = -1;
    uint64_t bestPayload = 0;
    uint64_t bestLength = 0;
    for (size_t p = 0; p + 32 <= files.size();) {
        const uint32_t parent = GameIconsDetail::ReadU32(files.data() + p);
        const uint64_t payload = GameIconsDetail::ReadU64(files.data() + p + 8);
        const uint64_t length = GameIconsDetail::ReadU64(files.data() + p + 16);
        const uint32_t nameLen = GameIconsDetail::ReadU32(files.data() + p + 28);
        if (nameLen > files.size() - p - 32) break;
        const std::string name = GameIconsDetail::ReadAsciiUtf16(files, p + 32, nameLen);
        if (name == filename && length > 0 && length <= 9u * 1024u * 1024u) {
            auto dirIt = dirMap.find(parent);
            if (dirIt != dirMap.end()) {
                auto ownerIt = dirMap.find(dirIt->second.first);
                if (ownerIt != dirMap.end() && ownerIt->second.second == "menu") {
                    int prio = 1;
                    if (dirIt->second.second == "02_EU_ENGLISH") prio = 3;
                    else if (dirIt->second.second == "01_US_ENGLISH") prio = 2;
                    if (prio > bestPriority) {
                        bestPriority = prio;
                        bestPayload = payload;
                        bestLength = length;
                    }
                }
            }
        }
        const size_t step = (32u + nameLen + 3u) & ~size_t(3);
        if (step == 0 || step > files.size() - p) break;
        p += step;
    }

    if (bestPriority < 0) return false;
    return readRange(dataBase + bestPayload, bestLength, out);
}

// Sprite UV rect for OoT3D item IDs (0x00..0x7B) inside icon_item_menu00.ctxb (512x512, 12x12 grid of 42x42).
inline GameIconRect GameItemIconRect(uint8_t itemId) {
    if (itemId > 0x7Bu) return {};
    const int col = int(itemId % 12u);
    const int row = int(itemId / 12u);
    constexpr float kW = 512.f, kH = 512.f, kCell = 42.f;
    GameIconRect r;
    r.U0 = (float(col) * kCell + 0.5f) / kW;
    r.V0 = (float(row) * kCell + 0.5f) / kH;
    r.U1 = (float(col + 1) * kCell - 0.5f) / kW;
    r.V1 = (float(row + 1) * kCell - 0.5f) / kH;
    r.Aspect = 1.f;
    r.IsSongSheet = false;
    r.Valid = true;
    return r;
}

// Sprite UV rect for each Ocarina Song tablet (by QuestItems bit) inside menu_okarina_parts00.ctxb (512x256).
inline GameIconRect GameSongIconRect(uint8_t questBit) {
    int col = -1, row = -1;
    switch (questBit) {
        case 12: col = 0; row = 0; break; // Zelda's Lullaby
        case 13: col = 0; row = 1; break; // Epona's Song
        case 14: col = 0; row = 2; break; // Saria's Song
        case 16: col = 0; row = 3; break; // Song of Time
        case 15: col = 1; row = 0; break; // Sun's Song
        case 17: col = 1; row = 1; break; // Song of Storms
        case 6:  col = 1; row = 2; break; // Minuet of Forest
        case 7:  col = 1; row = 3; break; // Bolero of Fire
        case 8:  col = 2; row = 0; break; // Serenade of Water
        case 9:  col = 2; row = 1; break; // Requiem of Spirit
        case 10: col = 2; row = 2; break; // Nocturne of Shadow
        case 11: col = 2; row = 3; break; // Prelude of Light
        default: return {};
    }
    constexpr float kW = 512.f, kH = 256.f;
    const float x0 = float(col * 64) + 1.f;
    const float y0 = float(row * 40) + 1.f;
    const float x1 = float(col * 64 + 64) - 1.f;
    const float y1 = float(row * 40 + 36) - 1.f;
    GameIconRect r;
    r.U0 = x0 / kW;
    r.V0 = y0 / kH;
    r.U1 = x1 / kW;
    r.V1 = y1 / kH;
    r.Aspect = (x1 - x0) / (y1 - y0);
    r.IsSongSheet = true;
    r.Valid = true;
    return r;
}

inline GameIconRect GameMusicNoteIconRect() {
    constexpr float kW = 512.f, kH = 256.f;
    GameIconRect r;
    r.U0 = 112.f / kW;
    r.V0 = 160.f / kH;
    r.U1 = 138.f / kW;
    r.V1 = 196.f / kH;
    r.Aspect = 26.f / 36.f;
    r.IsSongSheet = true;
    r.Valid = true;
    return r;
}

// Map Equipment bit (0..14) to its OoT3D icon_item_menu00 item ID.
inline uint8_t EquipmentBitToIconItemId(uint8_t bit) {
    switch (bit) {
        case 0:  return 0x3B; // Kokiri Sword
        case 1:  return 0x3C; // Master Sword
        case 2:  return 0x3D; // Biggoron's Sword
        case 4:  return 0x3E; // Deku Shield
        case 5:  return 0x3F; // Hylian Shield
        case 6:  return 0x40; // Mirror Shield
        case 8:  return 0x41; // Kokiri Tunic
        case 9:  return 0x42; // Goron Tunic
        case 10: return 0x43; // Zora Tunic
        case 12: return 0x44; // Kokiri Boots
        case 13: return 0x45; // Iron Boots
        case 14: return 0x46; // Hover Boots
        default: return 0xFF;
    }
}

// Map Spiritual Stone / Medallion / Quest bit to its OoT3D icon_item_menu00 item ID.
inline uint8_t QuestBitToIconItemId(uint8_t bit) {
    if (bit <= 5) return uint8_t(0x66 + bit);        // Forest..Light Medallions
    if (bit >= 18 && bit <= 20) return uint8_t(0x6C + (bit - 18)); // Emerald, Ruby, Sapphire
    if (bit == 21) return 0x6F;                      // Shard of Agony
    if (bit == 22) return 0x70;                      // Gerudo's Card
    return 0xFF;
}

// Map the 7 ComputeSaveProgress categories (0..6) to representative OoT3D icon rects.
inline GameIconRect ProgressCategoryIconRect(int categoryIndex) {
    switch (categoryIndex) {
        case 0: return GameItemIconRect(0x72); // Heart Containers
        case 1: return GameItemIconRect(0x71); // Gold Skulltulas
        case 2: return GameItemIconRect(0x6C); // Spiritual Stones (Kokiri's Emerald)
        case 3: return GameItemIconRect(0x66); // Medallions (Forest Medallion)
        case 4: return GameItemIconRect(0x08); // Ocarina Songs (Ocarina of Time)
        case 5: return GameItemIconRect(0x03); // Inventory Items (Fairy Bow)
        case 6: return GameItemIconRect(0x3C); // Equipment (Master Sword)
        default: return {};
    }
}

// Map the 6 Progress left-panel sections (0..5) to representative OoT3D icon rects.
inline GameIconRect ProgressSectionIconRect(int sectionIndex) {
    switch (sectionIndex) {
        case 0: return GameItemIconRect(0x6B); // Overall completion (Light Medallion)
        case 1: return GameItemIconRect(0x6C); // Stones & medallions (Kokiri's Emerald)
        case 2: return GameItemIconRect(0x08); // Ocarina songs (Ocarina of Time)
        case 3: return GameItemIconRect(0x03); // Inventory (Fairy Bow)
        case 4: return GameItemIconRect(0x3C); // Equipment (Master Sword)
        case 5: return GameItemIconRect(0x71); // Collectibles (Gold Skulltula)
        default: return {};
    }
}

#if !defined(RETUNED_GAME_ICONS_PURE_ONLY)

struct GameIconSprite {
    ImTextureID Texture = 0;
    ImVec2 Uv0{0.f, 0.f};
    ImVec2 Uv1{1.f, 1.f};
    float Aspect = 1.f;
    bool Valid() const { return Texture != 0; }
};

struct GameIconAtlasState {
    std::mutex Mutex;
    std::filesystem::path RomFsPath;
    uint64_t RomFsOffset = 0;
    uint64_t RomFsSize = 0;
    bool Configured = false;
    bool Attempted = false;
    ImTextureID ItemsTexture = 0;
    ImTextureID SongsTexture = 0;
};

inline GameIconAtlasState GameIconAtlas;

inline void ConfigureGameIcons(const std::filesystem::path& romFsPath,
                               uint64_t romFsOffset, uint64_t romFsSize) {
    std::lock_guard lock(GameIconAtlas.Mutex);
    GameIconAtlas.RomFsPath = romFsPath;
    GameIconAtlas.RomFsOffset = romFsOffset;
    GameIconAtlas.RomFsSize = romFsSize;
    GameIconAtlas.Configured = !romFsPath.empty();
    GameIconAtlas.Attempted = false;
    GameIconAtlas.ItemsTexture = 0;
    GameIconAtlas.SongsTexture = 0;
}

inline void EnsureGameIconsLoaded() {
    std::filesystem::path path;
    uint64_t offset = 0, size = 0;
    {
        std::lock_guard lock(GameIconAtlas.Mutex);
        if (GameIconAtlas.Attempted || !GameIconAtlas.Configured) return;
        GameIconAtlas.Attempted = true;
        path = GameIconAtlas.RomFsPath;
        offset = GameIconAtlas.RomFsOffset;
        size = GameIconAtlas.RomFsSize;
    }

    auto* ctx = Ship::Context::GetRawInstance();
    if (!ctx) return;
    auto window = ctx->GetWindow();
    if (!window) return;
    auto gui = std::dynamic_pointer_cast<Fast::Fast3dGui>(window->GetGui());
    if (!gui) return;

    auto uploadSheet = [&](const char* texName, const char* romfsFile) -> ImTextureID {
        if (gui->HasTextureByName(texName))
            return gui->GetTextureByName(texName);
        std::vector<uint8_t> raw;
        if (!ReadRomFsMenuFile(path, offset, size, romfsFile, raw)) return 0;
        DecodedGameTexture decoded;
        if (!DecodeCtxbRgba(raw, decoded) || decoded.Rgba.empty()) return 0;
        auto* pixels = static_cast<uint8_t*>(std::malloc(decoded.Rgba.size()));
        if (!pixels) return 0;
        std::memcpy(pixels, decoded.Rgba.data(), decoded.Rgba.size());
        auto texture = std::make_shared<Ship::GuiTexture>();
        texture->Data = pixels;
        texture->DataSize = decoded.Rgba.size();
        texture->Metadata.Width = static_cast<int32_t>(decoded.Width);
        texture->Metadata.Height = static_cast<int32_t>(decoded.Height);
        gui->LoadTextureFromResource(texName, texture);
        return gui->GetTextureByName(texName);
    };

    ImTextureID itemsTex = uploadSheet("retuned-icon-items", "icon_item_menu00.ctxb");
    ImTextureID songsTex = uploadSheet("retuned-icon-songs", "menu_okarina_parts00.ctxb");

    std::lock_guard lock(GameIconAtlas.Mutex);
    GameIconAtlas.ItemsTexture = itemsTex;
    GameIconAtlas.SongsTexture = songsTex;
}

inline GameIconSprite ResolveGameIcon(const GameIconRect& rect) {
    if (!rect.Valid) return {};
    EnsureGameIconsLoaded();
    ImTextureID tex = 0;
    {
        std::lock_guard lock(GameIconAtlas.Mutex);
        tex = rect.IsSongSheet ? GameIconAtlas.SongsTexture : GameIconAtlas.ItemsTexture;
    }
    if (!tex) return {};
    return {tex, ImVec2(rect.U0, rect.V0), ImVec2(rect.U1, rect.V1), rect.Aspect};
}

inline void DrawGameIconInBox(ImDrawList* draw, const GameIconSprite& icon,
                              ImVec2 boxMin, ImVec2 boxMax, bool collected = true) {
    if (!icon.Valid() || !draw) return;
    const float boxW = std::max(1.f, boxMax.x - boxMin.x);
    const float boxH = std::max(1.f, boxMax.y - boxMin.y);
    float drawW = boxW, drawH = boxH;
    const float aspect = std::max(0.1f, icon.Aspect);
    if (boxW / boxH > aspect) drawW = boxH * aspect;
    else drawH = boxW / aspect;
    const ImVec2 p0(boxMin.x + (boxW - drawW) * 0.5f, boxMin.y + (boxH - drawH) * 0.5f);
    const ImVec2 p1(p0.x + drawW, p0.y + drawH);
    const ImU32 tint = collected ? IM_COL32(255, 255, 255, 255) : IM_COL32(180, 192, 210, 96);
    draw->AddImage(icon.Texture, p0, p1, icon.Uv0, icon.Uv1, tint);
}

#endif // !defined(RETUNED_GAME_ICONS_PURE_ONLY)

} // namespace RetunedFrontend
