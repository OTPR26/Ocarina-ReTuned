#include "../tools/frontend/save_editor.h"
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace RetunedFrontend;

struct MockMemory {
    std::array<uint8_t, 0x10000> Data{};
    bool Read8(uint32_t a, uint8_t* v) { if (a >= Data.size()) return false; *v = Data[a]; return true; }
    bool Read16(uint32_t a, uint16_t* v) {
        if (a + 1 >= Data.size()) return false;
        *v = uint16_t(Data[a] | (uint16_t(Data[a + 1]) << 8));
        return true;
    }
    bool Read32(uint32_t a, uint32_t* v) {
        if (a + 3 >= Data.size()) return false;
        *v = uint32_t(Data[a]) | (uint32_t(Data[a + 1]) << 8) |
             (uint32_t(Data[a + 2]) << 16) | (uint32_t(Data[a + 3]) << 24);
        return true;
    }
    bool Write8(uint32_t a, uint8_t v) { if (a >= Data.size()) return false; Data[a] = v; return true; }
    bool Write16(uint32_t a, uint16_t v) {
        if (a + 1 >= Data.size()) return false;
        Data[a] = uint8_t(v & 0xFF);
        Data[a + 1] = uint8_t(v >> 8);
        return true;
    }
    bool Write32(uint32_t a, uint32_t v) {
        if (a + 3 >= Data.size()) return false;
        for (int i = 0; i < 4; ++i) Data[a + i] = uint8_t((v >> (i * 8)) & 0xFF);
        return true;
    }
};

constexpr uint32_t kSave = 0x0000;
constexpr uint32_t kPlay = 0x2000;
constexpr uint32_t kPlayer = 0x9000;

MockMemory MakeFixture() {
    MockMemory m;
    m.Write32(kSave + SaveOffsets::EntranceIndex, 0x00EE);
    m.Write32(kSave + SaveOffsets::LinkAge, 1);
    m.Write16(kSave + SaveOffsets::DayTime, 0x8000);
    m.Write16(kSave + SaveOffsets::HealthCapacity, 0x30);
    m.Write16(kSave + SaveOffsets::Health, 0x30);
    m.Write16(kSave + SaveOffsets::Rupees, 15);
    m.Write32(kSave + SaveOffsets::FileNum, 0);
    m.Write32(kSave + SaveOffsets::GameMode, 0);
    m.Write16(kSave + SaveOffsets::MapIndex, 3);
    for (uint32_t i = 0; i < 24; ++i) m.Write8(kSave + SaveOffsets::InventoryItems + i, 0xFF);
    m.Write16(kPlay + SaveOffsets::PlaySceneId, 85);
    m.Write32(kPlay + SaveOffsets::PlayPlayerHead, kPlayer);
    WriteFloat32(m, kPlayer + SaveOffsets::ActorWorldPos, 100.0f);
    WriteFloat32(m, kPlayer + SaveOffsets::ActorWorldPos + 4, 20.0f);
    WriteFloat32(m, kPlayer + SaveOffsets::ActorWorldPos + 8, -50.0f);
    m.Write16(kPlayer + SaveOffsets::ActorShapeYaw, 0x4000);
    return m;
}

void ResetAll() {
    std::lock_guard lock(SaveEditor.Mutex);
    SaveEditor.Options = {};
    SaveEditor.Options.BackupBeforeEdits = false;
    SaveEditor.Snapshot = {};
    SaveEditor.SavedPos = {};
    SaveEditor.Pending.clear();
    SaveEditor.Status.clear();
    SaveEditor.SaveDirectory.clear();
    SaveEditor.BackedUpThisSession = false;
    SaveEditor.FreezeTimeCaptured = false;
    SaveEditor.TimerCaptured = false;
    SaveEditor.SubTimerCaptured = false;
}

int main() {
    auto noWarp = [](uint32_t, uint16_t) { return false; };

    // 1. Snapshot + Hearts + Double Defense + Magic + Wallet + Skulltulas
    ResetAll();
    auto m = MakeFixture();
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    assert(SaveEditor.Snapshot.Ready);
    assert(SaveEditor.Snapshot.MaxHearts() == 3);
    assert(SaveEditor.Snapshot.HasPlayer);

    QueueSaveEdit({SaveEditKind::SetHearts, 0, 0, 0, 20, 76, 3, 1});
    QueueSaveEdit({SaveEditKind::SetMagic, 0, 0, 0, 2, 96, 0, 0});
    QueueSaveEdit({SaveEditKind::SetRupeesAndWallet, 0, 0, 0, 450, 2, 0, 0});
    QueueSaveEdit({SaveEditKind::SetSkulltulas, 0, 0, 0, 50, 0, 0, 0});
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);

    assert(SaveEditor.Snapshot.MaxHearts() == 20);
    assert(SaveEditor.Snapshot.HeartQuarters() == 76);
    assert(SaveEditor.Snapshot.HeartPieces() == 3);
    assert(SaveEditor.Snapshot.DoubleDefense == 1);
    assert(SaveEditor.Snapshot.MagicLevel == 2 && SaveEditor.Snapshot.Magic == 96);
    uint16_t magicCap = 0; m.Read16(kSave + SaveOffsets::MagicCapacity, &magicCap);
    assert(magicCap == 96);
    assert(SaveEditor.Snapshot.WalletTier() == 2 && SaveEditor.Snapshot.Rupees == 450);
    assert(SaveEditor.Snapshot.Skulltulas == 50);
    assert((SaveEditor.Snapshot.QuestItems & (1u << 23)) != 0);

    // 2. Inventory slot auto-upgrades capacity & refills ammo when granting Bow
    QueueSaveEdit({SaveEditKind::SetInventorySlot, 0, 0, 0, 0x03, 0x03, 0, 0});
    QueueSaveEdit({SaveEditKind::SetInventorySlot, 0, 0, 0, 0x12, 0x18, 0, 0}); // Bottle 1 = Fairy
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    assert(SaveEditor.Snapshot.Items[0x03] == 0x03);
    assert(SaveEditor.Snapshot.UpgradeTier(0) == 1);
    assert(SaveEditor.Snapshot.Ammo[0x03] == 30);
    assert(SaveEditor.Snapshot.Items[0x12] == 0x18);

    // 3. Equipment, Biggoron's Sword, Quest, Dungeons, and Progress checklist
    QueueSaveEdit({SaveEditKind::SetEquipmentBit, 0, 0, 0, 2, 1, 0, 0});
    QueueSaveEdit({SaveEditKind::GrantAllSongs, 0, 0, 0, 0, 0, 0, 0});
    QueueSaveEdit({SaveEditKind::SetDungeonItem, 0, 0, 0, 3, 0, 1, 0});
    QueueSaveEdit({SaveEditKind::SetDungeonKeys, 0, 0, 0, 3, 5, 0, 0});
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    uint8_t bgs = 0; m.Read8(kSave + SaveOffsets::BiggoronFlag, &bgs);
    assert(bgs == 1);
    assert((SaveEditor.Snapshot.DungeonItems[3] & 1u) != 0);
    assert(SaveEditor.Snapshot.DungeonKeys[3] == 5);
    const auto progress = ComputeSaveProgress(SaveEditor.Snapshot);
    assert(progress.Categories[0].Collected == 20);
    assert(progress.Categories[1].Collected == 50);
    assert(progress.Categories[4].Collected == 12);

    // 4. Extended live cheats: Moon Jump, Infinite Small Keys, Freeze Timers, Freeze Time, Heart Cap
    m.Write8(kSave + SaveOffsets::DungeonKeys + 3, 0);
    m.Write16(kSave + SaveOffsets::TimerState, 1);
    m.Write16(kSave + SaveOffsets::TimerSeconds, 120);
    SaveEditor.Options.MoonJump = true;
    SaveEditor.Options.InfiniteSmallKeys = true;
    SaveEditor.Options.FreezeTimers = true;
    SaveEditor.Options.FreezeTime = true;
    SaveEditor.Options.HeartCap = 2; // 1-Heart challenge
    UpdateSaveEditorImpl(m, kPlay, kSave, true, SaveOffsets::HidButtonL, noWarp);
    float vy = 0; ReadFloat32(m, kPlayer + SaveOffsets::ActorVelocity + 4, vy);
    assert(std::fabs(vy - 10.0f) < 0.01f);
    assert(SaveEditor.Snapshot.DungeonKeys[3] == 1);
    assert(SaveEditor.Snapshot.Health == 0x10);
    // Simulate timer & dayTime ticking; both stay frozen on next frame
    m.Write16(kSave + SaveOffsets::TimerSeconds, 118);
    m.Write16(kSave + SaveOffsets::DayTime, 0x9000);
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    uint16_t sec = 0, day = 0;
    m.Read16(kSave + SaveOffsets::TimerSeconds, &sec);
    m.Read16(kSave + SaveOffsets::DayTime, &day);
    assert(sec == 120 && day == 0x8000);

    // 5. Save/Load Position & Better Warp
    SaveEditor.Options = {};
    SaveEditor.Options.BackupBeforeEdits = false;
    QueueSaveEdit({SaveEditKind::SavePosition, 0, 0, 0, 0, 0, 0, 0});
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    assert(SaveEditor.SavedPos.Valid && SaveEditor.SavedPos.SceneId == 85);
    WriteFloat32(m, kPlayer + SaveOffsets::ActorWorldPos, 999.0f);
    QueueSaveEdit({SaveEditKind::LoadPosition, 0, 0, 0, 0, 0, 0, 0});
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    float px = 0; ReadFloat32(m, kPlayer + SaveOffsets::ActorWorldPos, px);
    assert(std::fabs(px - 100.0f) < 0.01f);

    uint16_t warpedTo = 0;
    auto warpSpy = [&](uint32_t ps, uint16_t ent) { assert(ps == kPlay); warpedTo = ent; return true; };
    QueueSaveEdit({SaveEditKind::Warp, 0, 0, 0, 0x0169, 0, 1, 0}); // Forest Temple, Adult, Night
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, warpSpy);
    uint8_t ageOnLoad = 99; m.Read8(kPlay + SaveOffsets::PlayLinkAgeOnLoad, &ageOnLoad);
    m.Read16(kSave + SaveOffsets::DayTime, &day);
    assert(warpedTo == 0x0169 && ageOnLoad == 0 && day == 0x0000);

    // 6. Stale origin rejection (entrance changed before edit applied)
    QueueSaveEdit({SaveEditKind::SetSkulltulas, 0, 0, 0, 99, 0, 0, 0});
    m.Write32(kSave + SaveOffsets::EntranceIndex, 0x00CD);
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    assert(SaveEditor.Snapshot.Skulltulas == 50);

    // 7. Automatic pre-edit save backup
    const auto tmpDir = std::filesystem::temp_directory_path() / "retuned_save_editor_test";
    std::filesystem::remove_all(tmpDir);
    std::filesystem::create_directories(tmpDir);
    { std::ofstream f(tmpDir / "save00.bin", std::ios::binary); f << "SAVE"; }
    SetSaveEditorBackupDirectory(tmpDir);
    SaveEditor.Options.BackupBeforeEdits = true;
    // A file where the backup directory belongs forces a real filesystem failure.
    { std::ofstream blocker(tmpDir / "editor-backups"); blocker << "blocked"; }
    const auto before = m.Data;
    QueueSaveEdit({SaveEditKind::SetSkulltulas, 0, 0, 0, 75, 0, 0, 0});
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    assert(m.Data == before && !SaveEditor.BackedUpThisSession);
    assert(SaveEditor.Status.find("backup failed") != std::string::npos);
    assert(SaveEditor.Pending.empty());
    std::filesystem::remove(tmpDir / "editor-backups");
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    assert(m.Data == before);
    QueueSaveEdit({SaveEditKind::SetSkulltulas, 0, 0, 0, 75, 0, 0, 0});
    UpdateSaveEditorImpl(m, kPlay, kSave, true, 0, noWarp);
    assert(SaveEditor.BackedUpThisSession);
    bool foundBackup = false;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(tmpDir / "editor-backups"))
        if (entry.path().filename() == "save00.bin") foundBackup = true;
    assert(foundBackup);
    std::filesystem::remove_all(tmpDir);

    // 8. Paused gameplay keeps Progress/Save snapshot readable and holds pending edits until unpaused
    ResetAll();
    auto mp = MakeFixture();
    mp.Write16(kSave + SaveOffsets::SkulltulaTokens, 23);
    mp.Write32(kSave + SaveOffsets::QuestItems, (1u << 18) | (1u << 0)); // Emerald + Forest Medallion
    UpdateSaveEditorImpl(mp, kPlay, kSave, /*saveReadable=*/true, /*liveActionEligible=*/false, 0, noWarp);
    assert(SaveEditor.Snapshot.Ready);
    assert(SaveEditor.Snapshot.Skulltulas == 23);
    const auto pausedProg = ComputeSaveProgress(SaveEditor.Snapshot);
    assert(pausedProg.Categories[1].Collected == 23);
    assert(pausedProg.Categories[2].Collected == 1);
    assert(pausedProg.Categories[3].Collected == 1);

    // Queued edit while paused is NOT dropped; applies once live gameplay resumes
    QueueSaveEdit({SaveEditKind::SetSkulltulas, 0, 0, 0, 42, 0, 0, 0});
    UpdateSaveEditorImpl(mp, kPlay, kSave, /*saveReadable=*/true, /*liveActionEligible=*/false, 0, noWarp);
    assert(SaveEditor.Snapshot.Ready && SaveEditor.Snapshot.Skulltulas == 23);
    assert(!SaveEditor.Pending.empty());
    UpdateSaveEditorImpl(mp, kPlay, kSave, /*saveReadable=*/true, /*liveActionEligible=*/true, 0, noWarp);
    assert(SaveEditor.Snapshot.Skulltulas == 42);
    assert(SaveEditor.Pending.empty());
    return 0;
}
