// SPDX-License-Identifier: GPL-2.0-or-later
#include "hud_items.h"
#include <cassert>
#include <unordered_map>

using namespace RetunedFrontend::HudItems;
namespace {
struct Entry {
    int source;
    bool FlipPngFiles = true;
    std::shared_ptr<const Pixels> HudBase{};
};
struct Request {
    unsigned Width, Height, MipLevel;
    std::span<const uint8_t> NativeRgba8;
};
}
int main() {
    std::unordered_map<uint64_t, Entry> index;
    Pixels base(Width * Height * 4, 17);
    Request request{Width, Height, 0, base};
    IndexFallback(index, Camera, false, request);
    assert(index.empty());
    index.emplace(Inventory, Entry{1});
    IndexFallback(index, Camera, true, request);
    IndexFallback(index, Inventory, false, request);
    IndexFallback(index, Camera, false, Request{Width,Height,1,base});
    IndexFallback(index, Camera, false, Request{Width,Height,0,{}});
    index.at(Inventory).FlipPngFiles = false;
    IndexFallback(index, Camera, false, request);
    assert(!index.contains(Camera));
    index.at(Inventory).FlipPngFiles = true;
    index.emplace(Camera, Entry{2});
    IndexFallback(index, Camera, false, request);
    assert(index.at(Camera).source == 2 && !index.at(Camera).HudBase);
    index.erase(Camera);
    IndexFallback(index, Camera, false, request);
    base.front() = 25;
    const auto& saved = *index.at(Camera).HudBase;
    assert(saved.front() == 17 && !index.at(Inventory).HudBase);
    assert(Compose(saved, {}, 4096).empty());
    assert(Compose(saved, base, 1024).empty());

    constexpr unsigned width = 4096, first = 1024, last = 2031;
    Pixels inventory(width * width * 4, 255);
    const auto offset = [](unsigned x, unsigned y) { return 4*(y*width+x); };
    // One red pixel with 15 transparent white neighbors must retain its hue.
    for (unsigned y=0; y<4; ++y)
        for (unsigned x=0; x<4; ++x) inventory[offset(x,y)+3]=0;
    inventory[1]=inventory[2]=0;
    inventory[3]=255;
    inventory[offset(4032,4032)]=0;
    const auto output = Compose(saved,inventory,width);
    assert(output.size()==width*2048*4);
    const auto start = offset(first,first);
    assert(output[start]==255 && !output[start+1] && !output[start+2] && output[start+3]==16);
    assert(output[offset(last,last)]==255);
    assert(output[offset(first-1,first)]==17 && output[offset(first,first-1)]==17);
    assert(output[offset(last+1,last)]==17 && output[offset(last,last+1)]==17);
    assert(output.front()==17 && output.back()==17);
}
