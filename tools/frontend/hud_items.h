// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <memory>
#include <span>
#include <vector>

namespace RetunedFrontend::HudItems {
// Legacy pack IDs for the patched camera interface and the inventory sheet.
// The inventory is a donor for one rectangle, never a replacement for the whole HUD.
inline constexpr uint64_t Camera = 0xC055B2EE3A0382DEULL;
inline constexpr uint64_t Inventory = 0xCF461E58E637A97AULL;
inline constexpr unsigned Width = 1024, Height = 512;
using Pixels = std::vector<uint8_t>;

template<class Index, class Request>
void IndexFallback(Index& index, uint64_t hash, bool modern, const Request& request) {
    if (modern || hash != Camera || index.contains(hash) ||
        request.Width != Width || request.Height != Height || request.MipLevel != 0 ||
        request.NativeRgba8.size() != Width * Height * 4) return;
    const auto source = index.find(Inventory);
    if (source == index.end() || !source->second.FlipPngFiles) return;
    // The renderer owns the request only until ResolveOrQueue returns. Keep a
    // snapshot for asynchronous decoding and subsequent cache evictions.
    auto entry = source->second;
    entry.HudBase = std::make_shared<const Pixels>(
        request.NativeRgba8.begin(), request.NativeRgba8.end());
    index.emplace(hash, std::move(entry));
}

// Both native sheets use twelve rows of twelve icons. The inventory has
// 42-pixel slots, the ReFramed HUD has 21-pixel slots starting at (256,256).
// In a 4096-wide inventory, the 504-pixel grid occupies 4032 pixels. Fit
// that grid into 1008 pixels on a 4096-wide HUD. Do not sample the padding.
inline Pixels Compose(std::span<const uint8_t> base, std::span<const uint8_t> items,
                      unsigned side) {
    if (side != 4096 || base.size() != Width * Height * 4 ||
        items.size() != std::size_t(side) * side * 4) return {};
    constexpr unsigned scale = 4, origin = 256 * scale, extent = 12 * 21 * scale;
    constexpr unsigned stride = Width * scale * 4;
    Pixels output(stride * Height * scale);
    for (unsigned y = 0; y < Height * scale; ++y) {
        auto* row = output.data() + y * stride;
        const bool icons = y >= origin && y < origin + extent;
        // Sample the existing HUD at pixel centers. Clamp edges so the atlas
        // doesn't wrap the opposite side into a button or number.
        const unsigned sy = std::max(2U, 2*y+1) - 2;
        const unsigned y0 = sy/8, y1 = std::min(y0+1, Height-1), fy = sy%8;
        const auto* top = base.data() + y0 * Width * 4;
        const auto* bottom = base.data() + y1 * Width * 4;
        for (unsigned x = 0; x < Width * scale; ++x) {
            if (icons && x == origin) {
                // Box filter in premultiplied space to keep the RGB of
                // transparent texels from introducing outlines.
                for (unsigned i = 0; i < extent; ++i) {
                    unsigned r = 0, g = 0, b = 0, alpha = 0;
                    for (unsigned dy = 0; dy < 4; ++dy) {
                        const auto* src = items.data() + ((4*(y-origin)+dy)*side + 4*i)*4;
                        for (unsigned dx = 0; dx < 4; ++dx, src += 4) {
                            r += src[0]*src[3];
                            g += src[1]*src[3];
                            b += src[2]*src[3];
                            alpha += src[3];
                        }
                    }
                    auto* dst = row + (x+i)*4;
                    dst[3] = static_cast<uint8_t>((alpha+8)/16);
                    const unsigned weight = std::max(1U, alpha);
                    dst[0] = static_cast<uint8_t>((r+alpha/2)/weight);
                    dst[1] = static_cast<uint8_t>((g+alpha/2)/weight);
                    dst[2] = static_cast<uint8_t>((b+alpha/2)/weight);
                }
                x += extent-1;
                continue;
            }
            const unsigned sx = std::max(2U, 2*x+1) - 2;
            const unsigned x0 = sx/8, x1 = std::min(x0+1, Width-1), fx = sx%8;
            for (unsigned c = 0; c < 4; ++c) {
                const auto a = top[x0*4+c]*(8-fx) + top[x1*4+c]*fx;
                const auto b = bottom[x0*4+c]*(8-fx) + bottom[x1*4+c]*fx;
                row[x*4+c] = static_cast<uint8_t>((a*(8-fy) + b*fy + 32)/64);
            }
        }
    }
    return output;
}
}
