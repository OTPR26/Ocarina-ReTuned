#define RETUNED_GAME_ICONS_PURE_ONLY 1
#include "../tools/frontend/game_icons.h"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <vector>

using namespace RetunedFrontend;

int main() {
    // 1. Validate item grid UV mapping across known OoT3D item IDs
    const auto stick = GameItemIconRect(0x00);
    assert(stick.Valid && !stick.IsSongSheet && stick.U0 > 0.f && stick.U1 < 42.f / 512.f);
    const auto masterSword = GameItemIconRect(0x3C);
    assert(masterSword.Valid && masterSword.V0 > 209.f / 512.f && masterSword.V1 < 252.f / 512.f);
    const auto forestMed = GameItemIconRect(0x66);
    assert(forestMed.Valid && forestMed.U0 > 251.f / 512.f && forestMed.V0 > 335.f / 512.f);
    const auto heart = GameItemIconRect(0x72);
    assert(heart.Valid && heart.V0 > 377.f / 512.f);
    assert(!GameItemIconRect(0xFF).Valid);

    // 2. Validate song tablet UVs for all 12 songs
    const uint8_t songBits[12]{12, 13, 14, 15, 16, 17, 6, 7, 8, 9, 10, 11};
    for (uint8_t bit : songBits) {
        const auto r = GameSongIconRect(bit);
        assert(r.Valid && r.IsSongSheet);
        assert(r.U0 >= 0.f && r.U1 <= 192.f / 512.f);
        assert(r.V0 >= 0.f && r.V1 <= 156.f / 256.f);
        assert(r.Aspect > 1.5f && r.Aspect < 2.0f);
    }
    assert(!GameSongIconRect(0).Valid);
    assert(GameMusicNoteIconRect().Valid);

    // 3. Validate equipment, quest, category, and section mappings
    const uint8_t eqBits[12]{0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14};
    for (uint8_t bit : eqBits) assert(GameItemIconRect(EquipmentBitToIconItemId(bit)).Valid);
    for (uint8_t bit : {uint8_t(0), uint8_t(1), uint8_t(2), uint8_t(3), uint8_t(4), uint8_t(5),
                        uint8_t(18), uint8_t(19), uint8_t(20), uint8_t(21), uint8_t(22)})
        assert(GameItemIconRect(QuestBitToIconItemId(bit)).Valid);
    for (int i = 0; i < 7; ++i) assert(ProgressCategoryIconRect(i).Valid);
    for (int i = 0; i < 6; ++i) assert(ProgressSectionIconRect(i).Valid);

    // 4. Synthetic RGBA4444 CTXB decode test
    {
        const uint16_t w = 8, h = 8;
        const uint32_t payloadOff = 24 + 48;
        const uint32_t dataLen = w * h * 2;
        std::vector<uint8_t> ctxb(payloadOff + dataLen, 0);
        std::memcpy(ctxb.data(), "ctxb", 4);
        auto put32 = [&](size_t p, uint32_t v) {
            ctxb[p] = v & 0xFF; ctxb[p+1] = (v >> 8) & 0xFF;
            ctxb[p+2] = (v >> 16) & 0xFF; ctxb[p+3] = (v >> 24) & 0xFF;
        };
        auto put16 = [&](size_t p, uint16_t v) {
            ctxb[p] = v & 0xFF; ctxb[p+1] = (v >> 8) & 0xFF;
        };
        put32(4, uint32_t(ctxb.size()));
        put32(8, 1);
        put32(16, 24);
        put32(20, payloadOff);
        std::memcpy(ctxb.data() + 24, "tex ", 4);
        put32(24 + 4, 48);
        put32(24 + 8, 1);
        put32(24 + 12, dataLen);
        put16(24 + 20, w);
        put16(24 + 22, h);
        put16(24 + 24, 0x6752);
        put16(24 + 26, 0x8033);
        // Solid red (R=15, G=0, B=0, A=15 -> 0xF00F)
        for (size_t i = 0; i < w * h; ++i) put16(payloadOff + i * 2, 0xF00Fu);
        DecodedGameTexture out;
        assert(DecodeCtxbRgba(ctxb, out));
        assert(out.Width == 8 && out.Height == 8 && out.Rgba.size() == 8 * 8 * 4);
        assert(out.Rgba[0] == 255 && out.Rgba[1] == 0 && out.Rgba[2] == 0 && out.Rgba[3] == 255);
    }

    // 5. Reject malformed CTXB cleanly
    {
        DecodedGameTexture out;
        assert(!DecodeCtxbRgba({1, 2, 3}, out));
    }

    // 6. Optional live RomFS test if RETUNED_TEST_ROMFS is provided (skipped cleanly in CI)
    const char* envRomFs = std::getenv("RETUNED_TEST_ROMFS");
    const std::filesystem::path localRomFs = (envRomFs && *envRomFs) ? std::filesystem::path(envRomFs) : std::filesystem::path();
    std::error_code ec;
    if (!localRomFs.empty() && std::filesystem::exists(localRomFs, ec) && !ec) {
        std::vector<uint8_t> itemsRaw, songsRaw;
        assert(ReadRomFsMenuFile(localRomFs, 0, 0, "icon_item_menu00.ctxb", itemsRaw));
        assert(ReadRomFsMenuFile(localRomFs, 0, 0, "menu_okarina_parts00.ctxb", songsRaw));
        DecodedGameTexture itemsTex, songsTex;
        assert(DecodeCtxbRgba(itemsRaw, itemsTex) && itemsTex.Width == 512 && itemsTex.Height == 512);
        assert(DecodeCtxbRgba(songsRaw, songsTex) && songsTex.Width == 512 && songsTex.Height == 256);
        // Verify Deku Stick cell (0,0) has visible non-zero alpha pixels
        int visible = 0;
        for (int y = 0; y < 42; ++y)
            for (int x = 0; x < 42; ++x)
                if (itemsTex.Rgba[(size_t(y) * 512 + size_t(x)) * 4 + 3] > 32) ++visible;
        assert(visible > 200);
    }

    return 0;
}
