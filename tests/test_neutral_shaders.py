import importlib.util
from pathlib import Path
import tempfile
import unittest

path = Path(__file__).resolve().parents[1] / 'tools/native/apply_neutral_shaders.py'
spec = importlib.util.spec_from_file_location('neutral_shader_port', path)
port = importlib.util.module_from_spec(spec)
spec.loader.exec_module(port)


class NeutralShaderTests(unittest.TestCase):
    def test_title_tables_are_removed_and_user_shader_translation_remains(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            frontend = root / 'tools/oot3d/native_pica_frontend'
            frontend.mkdir(parents=True)
            (root / 'CMake/oot3d').mkdir(parents=True)
            startup = root / 'tools/oot3d/native_game_runtime/oot3d_native_a32_window_setup.cpp'
            startup.parent.mkdir(parents=True)
            startup.write_text('''  if (programPreparation != nullptr &&
      (launch.PicaParametricTev || alwaysAvailablePrograms)) {
    programPreparation->PrepareNativePicaPrograms(
        Oot3dNativeGame::NativePicaVertexProgramFamily());
  }
''')
            shader = frontend / 'oot3d_native_pica_shader_gen.cpp'
            shader.write_text('#include "oot3d_translated_vertex_programs.h"\n    if (requireTranslatedProgram) {\n kTranslatedVertexPrograms;\n }\n    if (body.empty()) {\n        SetError(error, "PICA vertex program could not be decompiled");\n    }\n')
            for name in ('oot3d_translated_vertex_programs.h', 'oot3d_native_vertex.spvpack'):
                (frontend / name).write_bytes(b'private test sentinel')
            cmake = root / 'CMake/oot3d/pica.cmake'
            cmake.write_text(''.join('triaevum_add_spirv_pack('+target+'\n tools/oot3d/native_pica_frontend/oot3d_native_vertex_binaries.cpp\n tools/oot3d/native_pica_frontend/oot3d_native_vertex.spvpack)\n' for target in ('one','two','three')))
            port.apply(root)
            first = shader.read_text()
            self.assertIn('GLSL::DecompileProgram(', first)
            self.assertIn('packet.VertexShader.Program.Values()', first)
            self.assertNotIn('kTranslatedVertexPrograms', first)
            self.assertFalse((frontend / 'oot3d_native_vertex.spvpack').exists())
            self.assertFalse((frontend / 'oot3d_translated_vertex_programs.h').exists())
            self.assertEqual(cmake.read_text().count('target_sources('), 3)
            self.assertIn('!Oot3dNativeGame::NativePicaVertexProgramFamily().empty()', startup.read_text())
            port.apply(root)
            self.assertEqual(shader.read_text(), first)

    def test_hybrid_uber_fallback_uses_runtime_vertex_spirv_and_works_without_gpl(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            header = root / 'runtime/three_ds_recomp/include/fast/backends/gfx_vulkan.h'
            pica = root / 'runtime/three_ds_recomp/src/fast/backends/gfx_vulkan_pica.cpp'
            shaders = root / 'runtime/three_ds_recomp/src/fast/backends/gfx_vulkan_shaders.cpp'
            lifecycle = root / 'runtime/three_ds_recomp/src/fast/backends/gfx_vulkan_lifecycle.cpp'
            for file in (header, pica, shaders, lifecycle):
                file.parent.mkdir(parents=True, exist_ok=True)
            header.write_text(
                '    std::map<std::tuple<uint64_t, uint64_t, uint64_t, uint8_t>, UberSupersetArtifact>\n'
                '        mUberSupersetArtifacts;\n'
            )
            pica.write_text('    destroyShaderCache(mUberNativePicaShaders);\n')
            shaders.write_text(
                '        const auto vertex = Renderer3ds::FindPicaVertexArtifact(draw.VertexArtifacts, variant.VertexShaderSource);\n'
                '        if (fragmentInstrumented && !superset) unavailable = NativePicaUberUnavailable::EffectNotCovered;\n'
                '        else if (vertex.Spirv.empty()) unavailable = NativePicaUberUnavailable::VertexNotBuiltIn;\n'
                '        if (unavailable == NativePicaUberUnavailable::Count) {\n'
                '            shader.NriVertexSpirv.assign(vertex.Spirv.begin(), vertex.Spirv.end());\n'
                '        }\n'
            )
            lifecycle.write_text(
                '    if ((mNativePicaPreparationMode == NativePicaPreparationMode::Hybrid ||\n'
                '         mNativePicaPreparationMode == NativePicaPreparationMode::Uber) &&\n'
                '        (!mGraphicsPipelineLibrariesEnabled || !mNriPicaPipelineBridge.OwnedDrawsEnabled())) {\n'
                '        // No prepared parts to link: specialized programs complete instead.\n'
                '        mNativePicaPreparationMode = NativePicaPreparationMode::Complete;\n'
                '    }\n'
            )

            port.apply_neutral_hybrid_uber_shaders(root)
            first_shaders = shaders.read_text()
            first_lifecycle = lifecycle.read_text()

            self.assertIn('mUberVertexSpirvCache', header.read_text())
            self.assertIn('mUberVertexSpirvCache.clear();', pica.read_text())
            self.assertIn('ResolveNativePicaShaderSpirv(', first_shaders)
            self.assertIn('else if (vertexSpirv.empty())', first_shaders)
            self.assertIn('vertexSpirv.begin(), vertexSpirv.end()', first_shaders)
            self.assertNotIn('!mGraphicsPipelineLibrariesEnabled || ', first_lifecycle)
            self.assertIn('!mNriPicaPipelineBridge.OwnedDrawsEnabled()', first_lifecycle)

            # Idempotent on second application.
            port.apply_neutral_hybrid_uber_shaders(root)
            self.assertEqual(shaders.read_text(), first_shaders)
            self.assertEqual(lifecycle.read_text(), first_lifecycle)
