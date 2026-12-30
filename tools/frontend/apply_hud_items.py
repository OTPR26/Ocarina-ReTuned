"""Build a HUD icon fallback inside the existing texture load queue."""
from pathlib import Path
from apply_native_port import edit


def apply(engine):
    root = Path(engine) / 'runtime/three_ds_recomp'
    header = root / 'include/fast/oot3d/hud_items.h'
    header.write_bytes(Path(__file__).with_name('hud_items.h').read_bytes())
    loader = root / 'src/fast/oot3d/azahar_texture_pack.cpp'
    edit(loader, '#include "oot3d/renderer/azahar_texture_pack.h"',
         '#include "fast/oot3d/hud_items.h"\n#include "oot3d/renderer/azahar_texture_pack.h"')
    edit(loader, 'struct IndexedTexture {\n    std::filesystem::path Path;\n    bool FlipPngFiles = true;\n};',
         '''struct IndexedTexture {
    std::filesystem::path Path;
    bool FlipPngFiles = true;
    std::shared_ptr<const RetunedFrontend::HudItems::Pixels> HudBase{};
};''')
    # Explicit replacements and previously resolved aliases always win.
    edit(loader, '''        const auto indexed = mIndex.find(hash);
        if (indexed == mIndex.end()) return {AzaharTextureResolveState::Missing,''',
         '''        RetunedFrontend::HudItems::IndexFallback(mIndex, hash, mPack.UseNewHash, request);
        const auto indexed = mIndex.find(hash);
        if (indexed == mIndex.end()) return {AzaharTextureResolveState::Missing,''')
    edit(loader, '    const auto input = ReadBinaryFile(indexed.Path);',
         '''    const auto input = ReadBinaryFile(indexed.Path);
    if (indexed.HudBase) {
        int w = 0, h = 0, channels = 0;
        if (!stbi_info_from_memory(input.data(), static_cast<int>(input.size()), &w, &h, &channels) ||
            w != 4096 || h != w)
            throw std::runtime_error("Unexpected inventory atlas dimensions; keeping the native HUD");
    }''')
    edit(loader, '''    auto pixels = std::make_shared<std::vector<uint8_t>>(decoded, decoded + static_cast<size_t>(byteCount));
    stbi_image_free(decoded);''',
         '''    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> inputPixels(decoded, stbi_image_free);
    auto pixels = std::make_shared<std::vector<uint8_t>>();
    if (indexed.HudBase) {
        *pixels = RetunedFrontend::HudItems::Compose(*indexed.HudBase,
            std::span<const uint8_t>(decoded, static_cast<size_t>(byteCount)), width);
        if (pixels->empty()) throw std::runtime_error("Invalid inventory atlas; keeping the native HUD");
        height = width / 2;
    } else {
        pixels->assign(decoded, decoded + static_cast<size_t>(byteCount));
    }
    inputPixels.reset();''')
