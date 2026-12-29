// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <deko3d.h>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <set>
#include "shader_key.h"
namespace RetunedDeko {
struct Module {
    DkShader shader{};
    std::map<unsigned,unsigned> uniforms, textures, images;
    std::set<unsigned> integerTextures;
};
struct CompilerWorker;
class Shaders {
    std::unique_ptr<CompilerWorker> compiler;
    DkDevice device{};
    DkMemBlock code{};
    unsigned cursor=0;
    std::unordered_map<ShaderKey,Module,ShaderKeyHash,ShaderKeyEqual> modules;
public:
    explicit Shaders(DkDevice);
    ~Shaders();
    Module& Get(DkStage stage, std::string_view source);
};
}
