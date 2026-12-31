#!/usr/bin/env python3
"""Keep title-derived shader tables out of the redistributable runtime.

The neutral GLSL decompiler translates shaders supplied by the user's title at
runtime. GPU drivers still compile the resulting GLSL/SPIR-V normally.

Neutral hosts also restore TriAevum's hybrid uber-shader fallback using
runtime-compiled (and disk-cached) vertex SPIR-V paired with the engine's
clean-room built-in uber/parametric fragment SPIR-V modules, avoiding
synchronous first-encounter fragment shader compilation stalls (issue #56).
"""
from pathlib import Path
import re


def _replace_once(path, before, after, label):
    text = path.read_text()
    if after in text:
        return
    if text.count(before) != 1:
        raise ValueError(f'{label} context changed')
    path.write_text(text.replace(before, after, 1))


def apply_startup_preparation(root):
    source = Path(root) / 'tools/oot3d/native_game_runtime/oot3d_native_a32_window_setup.cpp'
    before = '''  if (programPreparation != nullptr &&
      (launch.PicaParametricTev || alwaysAvailablePrograms)) {'''
    after = '''  if (programPreparation != nullptr &&
      !Oot3dNativeGame::NativePicaVertexProgramFamily().empty() &&
      (launch.PicaParametricTev || alwaysAvailablePrograms)) {'''
    # A neutral host has no precompiled title vertex family. Draw-time shader
    # generation remains available; only the optional family prewarm is skipped.
    _replace_once(source, before, after, 'Native shader startup preparation')


def apply_neutral_hybrid_uber_shaders(root):
    """Allow hybrid uber-shader fallback without embedded title vertex packs.

    ResolveUberNativePicaProgram() previously required built-in title vertex
    artifacts, so neutral hosts failed with VertexNotBuiltIn on every draw and
    fell through to blocking render-thread fragment compilation. Resolve vertex
    SPIR-V from the disk-backed shader cache instead, and keep Hybrid mode
    active whenever NRI owned draws are available (both GPL and non-GPL
    Vulkan drivers).
    """
    root = Path(root)
    backends = root / 'runtime/three_ds_recomp'
    if not backends.exists():
        return

    header = backends / 'include/fast/backends/gfx_vulkan.h'
    _replace_once(
        header,
        '''    std::map<std::tuple<uint64_t, uint64_t, uint64_t, uint8_t>, UberSupersetArtifact>
        mUberSupersetArtifacts;''',
        '''    std::map<std::tuple<uint64_t, uint64_t, uint64_t, uint8_t>, UberSupersetArtifact>
        mUberSupersetArtifacts;
    std::map<std::tuple<uint64_t, uint64_t, uint64_t>, std::vector<uint32_t>>
        mUberVertexSpirvCache;''',
        'Vulkan uber vertex cache header',
    )

    pica = backends / 'src/fast/backends/gfx_vulkan_pica.cpp'
    _replace_once(
        pica,
        '    destroyShaderCache(mUberNativePicaShaders);\n',
        '    destroyShaderCache(mUberNativePicaShaders);\n'
        '    mUberVertexSpirvCache.clear();\n',
        'Vulkan uber vertex cache cleanup',
    )

    shaders = backends / 'src/fast/backends/gfx_vulkan_shaders.cpp'
    _replace_once(
        shaders,
        '        const auto vertex = Renderer3ds::FindPicaVertexArtifact(draw.VertexArtifacts, variant.VertexShaderSource);\n',
        '''        const auto vertex = Renderer3ds::FindPicaVertexArtifact(draw.VertexArtifacts, variant.VertexShaderSource);
        std::span<const uint32_t> vertexSpirv = vertex.Spirv;
        if (vertexSpirv.empty()) {
            const auto vertexKey = std::make_tuple(
                variant.VertexShaderSourceIdentity.Id,
                variant.VertexShaderSourceIdentity.SecondaryHash,
                variant.VertexShaderSourceIdentity.Size);
            auto cached = mUberVertexSpirvCache.find(vertexKey);
            if (cached == mUberVertexSpirvCache.end()) {
                std::vector<uint32_t> compiled;
                try {
                    compiled = ResolveNativePicaShaderSpirv(
                        variant.VertexShaderSource, Oot3d::PicaAotShaderStage::Vertex,
                        true, "native_pica_uber.vert");
                } catch (const std::exception&) {
                    compiled.clear();
                }
                cached = mUberVertexSpirvCache.emplace(vertexKey, std::move(compiled)).first;
            }
            vertexSpirv = cached->second;
        }
''',
        'Vulkan uber vertex SPIR-V resolution',
    )
    _replace_once(
        shaders,
        '        else if (vertex.Spirv.empty()) unavailable = NativePicaUberUnavailable::VertexNotBuiltIn;\n',
        '        else if (vertexSpirv.empty()) unavailable = NativePicaUberUnavailable::VertexNotBuiltIn;\n',
        'Vulkan uber vertex availability check',
    )
    _replace_once(
        shaders,
        '            shader.NriVertexSpirv.assign(vertex.Spirv.begin(), vertex.Spirv.end());\n',
        '            shader.NriVertexSpirv.assign(vertexSpirv.begin(), vertexSpirv.end());\n',
        'Vulkan uber vertex SPIR-V assignment',
    )

    lifecycle = backends / 'src/fast/backends/gfx_vulkan_lifecycle.cpp'
    _replace_once(
        lifecycle,
        '''    if ((mNativePicaPreparationMode == NativePicaPreparationMode::Hybrid ||
         mNativePicaPreparationMode == NativePicaPreparationMode::Uber) &&
        (!mGraphicsPipelineLibrariesEnabled || !mNriPicaPipelineBridge.OwnedDrawsEnabled())) {
        // No prepared parts to link: specialized programs complete instead.
        mNativePicaPreparationMode = NativePicaPreparationMode::Complete;
    }''',
        '''    if ((mNativePicaPreparationMode == NativePicaPreparationMode::Hybrid ||
         mNativePicaPreparationMode == NativePicaPreparationMode::Uber) &&
        !mNriPicaPipelineBridge.OwnedDrawsEnabled()) {
        // No NRI pipeline bridge to own uber draws: specialized programs complete instead.
        mNativePicaPreparationMode = NativePicaPreparationMode::Complete;
    }''',
        'Vulkan hybrid mode availability on non-GPL drivers',
    )


def apply(root):
    root = Path(root)
    apply_startup_preparation(root)
    apply_neutral_hybrid_uber_shaders(root)
    frontend = root / 'tools/oot3d/native_pica_frontend'
    source = frontend / 'oot3d_native_pica_shader_gen.cpp'
    text = source.read_text()
    text = text.replace('#include "oot3d_translated_vertex_programs.h"\n', '')
    start = text.find('    if (requireTranslatedProgram) {')
    if start != -1:
        end = text.index('    if (body.empty()) {\n        SetError(error, "PICA vertex program could not be decompiled");', start)
        text = text[:start] + '''    // ReTuned never embeds translated title shader bodies. The packet comes
    // from the user's locally prepared title; retain the generic decompiler.
    (void)requireTranslatedProgram;
    body = Pica::Shader::Generator::GLSL::DecompileProgram(
        packet.VertexShader.Program.Values(),
        packet.VertexShader.Swizzles.Values(),
        state.ShaderInterface.VertexMainOffset, InputRegisterName,
        OutputRegisterName, kAccuratePicaMultiplication);
''' + text[end:]
    if 'kTranslatedVertexPrograms' in text:
        raise ValueError('Embedded title shader lookup remains')
    source.write_text(text)
    (frontend / 'oot3d_native_vertex_binaries.cpp').write_text('''// Neutral host: title shader artifacts are generated from user-supplied data.
#include "oot3d_native_vertex_binaries.h"
namespace Oot3dNativeGame {
std::span<const Fast::Renderer3ds::PicaVertexArtifact> TitleVertexArtifacts() { return {}; }
std::span<const Fast::Renderer::PassShaderArtifact> TitlePassArtifacts() { return {}; }
}
''')
    cmake = root / 'CMake/oot3d/pica.cmake'
    text = cmake.read_text()
    pattern = r'triaevum_add_spirv_pack\((\S+)\s+tools/oot3d/native_pica_frontend/oot3d_native_vertex_binaries\.cpp\s+tools/oot3d/native_pica_frontend/oot3d_native_vertex\.spvpack\)'
    text, count = re.subn(pattern, r'target_sources(\1 PRIVATE tools/oot3d/native_pica_frontend/oot3d_native_vertex_binaries.cpp)', text)
    if count not in (0, 3):
        raise ValueError('Unexpected title pack CMake registrations')
    if 'oot3d_native_vertex.spvpack' in text:
        raise ValueError('Title shader pack build dependency remains')
    cmake.write_text(text)
    # Missing inputs expose accidental future embedding during a clean build.
    for name in ('oot3d_translated_vertex_programs.h', 'oot3d_native_vertex.spvpack'):
        (frontend / name).unlink(missing_ok=True)
