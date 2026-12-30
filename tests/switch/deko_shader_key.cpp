// SPDX-License-Identifier: GPL-2.0-or-later
#include "tools/native/switch/deko_backend/shader_key.h"
#include <cassert>
#include <string>
#include <string_view>
#include <unordered_map>

int main() {
    using namespace RetunedDeko;
    std::unordered_map<ShaderKey, int, ShaderKeyHash, ShaderKeyEqual> cache;
    cache.emplace(ShaderKey{0, "#version 450\nvoid main(){}"}, 11);
    cache.emplace(ShaderKey{1, "#version 450\nvoid main(){}"}, 22);

    // Zero-copy lookup using string_view must find exact stage+source.
    std::string_view src = "#version 450\nvoid main(){}";
    auto v = cache.find(ShaderKeyView{0, src});
    assert(v != cache.end() && v->second == 11);
    auto f = cache.find(ShaderKeyView{1, src});
    assert(f != cache.end() && f->second == 22);
    assert(cache.find(ShaderKeyView{2, src}) == cache.end());
    assert(cache.find(ShaderKeyView{0, "#version 450\n// other"}) == cache.end());

    // NativeTextureKey equality and hashing.
    std::unordered_map<NativeTextureKey, int, NativeTextureKeyHash> tex;
    NativeTextureKey a{0x123456789abcdef0ULL, 0x18000000u, 128u, 128u, 0u};
    NativeTextureKey b{0x123456789abcdef0ULL, 0x18000000u, 128u, 128u, 1u};
    tex.emplace(a, 1);
    tex.emplace(b, 2);
    assert(tex.at(a) == 1);
    assert(tex.at(b) == 2);
    assert(tex.size() == 2);
    return 0;
}
