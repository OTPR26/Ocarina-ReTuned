// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace RetunedFrontend {

// Verified OoT3D SaveContext (0x00587958), PlayState, and Actor offsets
// matching TriAevum guest_ui_layout.h, ui_value_domains.h, and oot3d_dev_warp.cpp.
namespace SaveOffsets {
inline constexpr uint32_t EntranceIndex = 0x0000;
inline constexpr uint32_t LinkAge = 0x0004;            // s32: 0 = Adult, 1 = Child
inline constexpr uint32_t CutsceneIndex = 0x0008;
inline constexpr uint32_t DayTime = 0x000C;            // u16
inline constexpr uint32_t MasterQuestFlag = 0x000E;
inline constexpr uint32_t NightFlag = 0x0010;          // u32
inline constexpr uint32_t HealthCapacity = 0x0042;     // u16 (0x10 per heart)
inline constexpr uint32_t Health = 0x0044;             // u16 (0x04 per quarter heart)
inline constexpr uint32_t MagicLevel = 0x0046;         // u8 (0, 1, 2)
inline constexpr uint32_t Magic = 0x0047;              // u8 (0..48 or 0..96)
inline constexpr uint32_t Rupees = 0x0048;             // u16
inline constexpr uint32_t SwordHealth = 0x004A;        // u16
inline constexpr uint32_t MagicAcquired = 0x004E;      // u8
inline constexpr uint32_t DoubleMagic = 0x0050;        // u8
inline constexpr uint32_t DoubleDefense = 0x0051;      // u8
inline constexpr uint32_t BiggoronFlag = 0x0052;       // u8
inline constexpr uint32_t InventoryItems = 0x008C;     // u8[26]
inline constexpr uint32_t InventoryAmmo = 0x00A6;      // s8[15]
inline constexpr uint32_t Equipment = 0x00B6;          // u16
inline constexpr uint32_t Upgrades = 0x00B8;           // u32
inline constexpr uint32_t QuestItems = 0x00BC;         // u32
inline constexpr uint32_t DungeonItems = 0x00C0;       // u8[20]
inline constexpr uint32_t DungeonKeys = 0x00D4;        // s8[19]
inline constexpr uint32_t DefenseHearts = 0x00E7;      // s8
inline constexpr uint32_t SkulltulaTokens = 0x00E8;    // s16
inline constexpr uint32_t FileNum = 0x14DC;            // u32
inline constexpr uint32_t GameMode = 0x14E4;           // u32
inline constexpr uint32_t RespawnFlag = 0x14EC;        // s32
inline constexpr uint32_t TimerState = 0x155E;         // s16
inline constexpr uint32_t TimerSeconds = 0x1560;       // s16
inline constexpr uint32_t SubTimerState = 0x1562;      // s16
inline constexpr uint32_t SubTimerSeconds = 0x1564;    // s16
inline constexpr uint32_t MagicState = 0x1580;         // s16
inline constexpr uint32_t MagicCapacity = 0x1584;      // s16
inline constexpr uint32_t MapIndex = 0x1592;           // u16

inline constexpr uint32_t PlaySceneId = 0x0104;        // s16
inline constexpr uint32_t PlayPlayerHead = 0x20AC;     // Player*
inline constexpr uint32_t PlayLinkAgeOnLoad = 0x5C00;  // u8
inline constexpr uint32_t ActorWorldPos = 0x0028;      // Vec3f
inline constexpr uint32_t ActorVelocity = 0x0060;      // Vec3f (y at +0x64)
inline constexpr uint32_t ActorShapeYaw = 0x00BE;      // s16
inline constexpr uint32_t PlayerVoidDamage = 0x249E;   // s8
inline constexpr uint32_t HidButtonL = 1u << 9;        // 3DS L button
} // namespace SaveOffsets

struct UpgradeSpec {
    const char* Name;
    uint8_t Shift;
    uint32_t Mask;
    uint8_t MaxTier;
    std::array<const char*, 4> Tiers;
};

inline constexpr std::array<UpgradeSpec, 8> SaveUpgradeSpecs{{
    {"Quiver", 0, 0x00000007u, 3, {"None", "30 Arrows", "40 Arrows", "50 Arrows"}},
    {"Bomb Bag", 3, 0x00000038u, 3, {"None", "20 Bombs", "30 Bombs", "40 Bombs"}},
    {"Strength", 6, 0x000001C0u, 3, {"None", "Goron Bracelet", "Silver Gauntlets", "Gold Gauntlets"}},
    {"Scale", 9, 0x00000E00u, 2, {"None", "Silver Scale", "Golden Scale", ""}},
    {"Wallet", 12, 0x00003000u, 2, {"Child (99)", "Adult (200)", "Giant's (500)", ""}},
    {"Bullet Bag", 14, 0x0001C000u, 3, {"None", "30 Seeds", "40 Seeds", "50 Seeds"}},
    {"Deku Sticks", 17, 0x000E0000u, 3, {"None", "10 Sticks", "20 Sticks", "30 Sticks"}},
    {"Deku Nuts", 20, 0x00700000u, 3, {"None", "20 Nuts", "30 Nuts", "40 Nuts"}},
}};

struct InventorySlotSpec {
    const char* Name;
    uint8_t Slot;
    uint8_t DefaultItem;
    uint8_t AltItem;       // 0xFF if single tier
    const char* AltName;
    int8_t RequiredUpgrade; // -1 if none
};

inline constexpr std::array<InventorySlotSpec, 20> SaveInventorySpecs{{
    {"Deku Sticks", 0x00, 0x00, 0xFF, nullptr, 6},
    {"Deku Nuts", 0x01, 0x01, 0xFF, nullptr, 7},
    {"Bombs", 0x02, 0x02, 0xFF, nullptr, 1},
    {"Fairy Bow", 0x03, 0x03, 0xFF, nullptr, 0},
    {"Fire Arrows", 0x04, 0x04, 0xFF, nullptr, -1},
    {"Din's Fire", 0x05, 0x05, 0xFF, nullptr, -1},
    {"Fairy Slingshot", 0x06, 0x06, 0xFF, nullptr, 5},
    {"Ocarina", 0x07, 0x07, 0x08, "Ocarina of Time", -1},
    {"Bombchus", 0x08, 0x09, 0xFF, nullptr, -1},
    {"Hookshot", 0x09, 0x0A, 0x0B, "Longshot", -1},
    {"Ice Arrows", 0x0A, 0x0C, 0xFF, nullptr, -1},
    {"Farore's Wind", 0x0B, 0x0D, 0xFF, nullptr, -1},
    {"Boomerang", 0x0C, 0x0E, 0xFF, nullptr, -1},
    {"Lens of Truth", 0x0D, 0x0F, 0xFF, nullptr, -1},
    {"Magic Beans", 0x0E, 0x10, 0xFF, nullptr, -1},
    {"Megaton Hammer", 0x0F, 0x11, 0xFF, nullptr, -1},
    {"Light Arrows", 0x10, 0x12, 0xFF, nullptr, -1},
    {"Nayru's Love", 0x11, 0x13, 0xFF, nullptr, -1},
    {"Adult Trade", 0x16, 0x37, 0x2D, "Pocket Egg", -1},
    {"Child Trade", 0x17, 0x23, 0x27, "Bunny Hood", -1},
}};

struct BottleOption {
    const char* Name;
    uint8_t ItemId;
};

inline constexpr std::array<BottleOption, 14> SaveBottleOptions{{
    {"Not owned", 0xFF},
    {"Empty Bottle", 0x14},
    {"Red Potion", 0x15},
    {"Green Potion", 0x16},
    {"Blue Potion", 0x17},
    {"Bottled Fairy", 0x18},
    {"Fish", 0x19},
    {"Lon Lon Milk", 0x1A},
    {"Ruto's Letter", 0x1B},
    {"Blue Fire", 0x1C},
    {"Bugs", 0x1D},
    {"Big Poe", 0x1E},
    {"Half Milk", 0x1F},
    {"Poe", 0x20},
}};

struct NamedBit {
    const char* Name;
    uint8_t Bit;
};

inline constexpr std::array<NamedBit, 12> SaveEquipmentBits{{
    {"Kokiri Sword", 0}, {"Master Sword", 1}, {"Biggoron's Sword", 2},
    {"Deku Shield", 4}, {"Hylian Shield", 5}, {"Mirror Shield", 6},
    {"Kokiri Tunic", 8}, {"Goron Tunic", 9}, {"Zora Tunic", 10},
    {"Kokiri Boots", 12}, {"Iron Boots", 13}, {"Hover Boots", 14},
}};

inline constexpr std::array<NamedBit, 3> SaveSpiritualStones{{
    {"Kokiri's Emerald", 18}, {"Goron's Ruby", 19}, {"Zora's Sapphire", 20},
}};

inline constexpr std::array<NamedBit, 6> SaveMedallions{{
    {"Forest Medallion", 0}, {"Fire Medallion", 1}, {"Water Medallion", 2},
    {"Spirit Medallion", 3}, {"Shadow Medallion", 4}, {"Light Medallion", 5},
}};

inline constexpr std::array<NamedBit, 12> SaveSongs{{
    {"Zelda's Lullaby", 12}, {"Epona's Song", 13}, {"Saria's Song", 14},
    {"Sun's Song", 15}, {"Song of Time", 16}, {"Song of Storms", 17},
    {"Minuet of Forest", 6}, {"Bolero of Fire", 7}, {"Serenade of Water", 8},
    {"Requiem of Spirit", 9}, {"Nocturne of Shadow", 10}, {"Prelude of Light", 11},
}};

struct DungeonSpec {
    const char* Name;
    uint8_t Index;
};

inline constexpr std::array<DungeonSpec, 12> SaveDungeons{{
    {"Inside the Deku Tree", 0}, {"Dodongo's Cavern", 1}, {"Jabu-Jabu's Belly", 2},
    {"Forest Temple", 3}, {"Fire Temple", 4}, {"Water Temple", 5},
    {"Spirit Temple", 6}, {"Shadow Temple", 7}, {"Bottom of the Well", 8},
    {"Ice Cavern", 9}, {"Gerudo Training Ground", 11}, {"Ganon's Castle", 13},
}};

struct WarpDestination {
    const char* Group;
    const char* Name;
    uint16_t Entrance;
};

// Entrance indices verified against TriAevum oot3d_dev_warp_catalog.inc.
inline constexpr std::array<WarpDestination, 26> SaveWarpDestinations{{
    {"Overworld", "Kokiri Forest", 0x00EE},
    {"Overworld", "Hyrule Field", 0x00CD},
    {"Overworld", "Hyrule Castle", 0x0138},
    {"Overworld", "Castle Courtyard (Zelda)", 0x0400},
    {"Overworld", "Kakariko Village", 0x00DB},
    {"Overworld", "Lon Lon Ranch", 0x0157},
    {"Overworld", "Death Mountain Trail", 0x013D},
    {"Overworld", "Goron City", 0x014D},
    {"Overworld", "Death Mountain Crater", 0x0147},
    {"Overworld", "Zora's River", 0x00EA},
    {"Overworld", "Zora's Domain", 0x0108},
    {"Overworld", "Zora's Fountain", 0x010E},
    {"Overworld", "Lake Hylia", 0x0102},
    {"Overworld", "Gerudo Valley", 0x0117},
    {"Overworld", "Gerudo's Fortress", 0x0129},
    {"Dungeons", "Inside the Deku Tree", 0x0000},
    {"Dungeons", "Dodongo's Cavern", 0x0004},
    {"Dungeons", "Inside Jabu-Jabu's Belly", 0x0028},
    {"Dungeons", "Forest Temple", 0x0169},
    {"Dungeons", "Fire Temple", 0x0165},
    {"Dungeons", "Water Temple", 0x0010},
    {"Dungeons", "Shadow Temple", 0x0037},
    {"Dungeons", "Spirit Temple", 0x0082},
    {"Dungeons", "Gerudo Training Ground", 0x0008},
    {"Dungeons", "Inside Ganon's Castle", 0x0467},
    {"Bosses", "Ganondorf's Lair", 0x041F},
}};

struct ExtendedCheatOptions {
    bool MoonJump = false;
    bool InfiniteSmallKeys = false;
    bool FreezeTimers = false;
    bool FreezeTime = false;
    bool UnbreakableKnife = false;
    int HeartCap = 0; // 0 = Off, 1 = 3-Heart Cap, 2 = 1-Heart Challenge
    bool BackupBeforeEdits = true;
};

struct SavedPlayerPosition {
    bool Valid = false;
    int16_t SceneId = 0;
    std::array<float, 3> Pos{};
    int16_t Yaw = 0;
};

struct SaveEditorSnapshot {
    bool Ready = false;
    uint32_t Save = 0;
    uint32_t File = 0;
    uint32_t Entrance = 0;
    int32_t LinkAge = 1;
    int16_t SceneId = 0;
    uint16_t DayTime = 0x8000;
    uint16_t HealthCapacity = 0x30;
    uint16_t Health = 0x30;
    uint8_t MagicLevel = 0;
    uint8_t Magic = 0;
    uint8_t MagicAcquired = 0;
    uint8_t DoubleMagic = 0;
    uint8_t DoubleDefense = 0;
    uint16_t Rupees = 0;
    uint16_t Equipment = 0;
    uint32_t Upgrades = 0;
    uint32_t QuestItems = 0;
    int16_t Skulltulas = 0;
    uint16_t MapIndex = 0;
    std::array<uint8_t, 24> Items{};
    std::array<int8_t, 15> Ammo{};
    std::array<uint8_t, 20> DungeonItems{};
    std::array<int8_t, 19> DungeonKeys{};
    bool HasPlayer = false;
    std::array<float, 3> PlayerPos{};
    int16_t PlayerYaw = 0;

    int MaxHearts() const { return std::clamp(int(HealthCapacity) / 16, 3, 20); }
    int HeartQuarters() const { return std::clamp(int(Health) / 4, 0, MaxHearts() * 4); }
    int HeartPieces() const { return int((QuestItems >> 28) & 0x3u); }
    int WalletTier() const { return std::clamp(int((Upgrades >> 12) & 0x3u), 0, 2); }
    int WalletCapacity() const {
        static constexpr int kCaps[3]{99, 200, 500};
        return kCaps[WalletTier()];
    }
    int UpgradeTier(size_t index) const {
        if (index >= SaveUpgradeSpecs.size()) return 0;
        const auto& s = SaveUpgradeSpecs[index];
        return std::min<int>(int((Upgrades & s.Mask) >> s.Shift), s.MaxTier);
    }
};

struct SaveProgressCategory {
    const char* Name;
    int Collected;
    int Total;
};

struct SaveProgressSummary {
    std::array<SaveProgressCategory, 7> Categories{};
    int Collected = 0;
    int Total = 0;
    int Percent = 0;
};

inline SaveProgressSummary ComputeSaveProgress(const SaveEditorSnapshot& s) {
    SaveProgressSummary out;
    auto countBits = [](uint32_t mask, const auto& list) {
        int n = 0;
        for (const auto& entry : list)
            if (mask & (1u << entry.Bit)) ++n;
        return n;
    };
    const int hearts = s.MaxHearts();
    const int skulls = std::clamp(int(s.Skulltulas), 0, 100);
    const int stones = countBits(s.QuestItems, SaveSpiritualStones);
    const int medallions = countBits(s.QuestItems, SaveMedallions);
    const int songs = countBits(s.QuestItems, SaveSongs);
    const int gear = countBits(s.Equipment, SaveEquipmentBits);
    int items = 0;
    for (int slot = 0; slot < 22; ++slot)
        if (s.Items[slot] != 0xFF) ++items;

    out.Categories = {{
        {"Heart Containers", hearts, 20},
        {"Gold Skulltulas", skulls, 100},
        {"Spiritual Stones", stones, 3},
        {"Medallions", medallions, 6},
        {"Ocarina Songs", songs, 12},
        {"Equipment", gear, int(SaveEquipmentBits.size())},
        {"Inventory & Bottles", items, 22},
    }};
    for (const auto& c : out.Categories) {
        out.Collected += c.Collected;
        out.Total += c.Total;
    }
    out.Percent = out.Total > 0 ? (out.Collected * 100) / out.Total : 0;
    return out;
}

enum class SaveEditKind {
    None,
    SetHearts,
    SetMagic,
    SetRupeesAndWallet,
    SetSkulltulas,
    SetInventorySlot,
    SetEquipmentBit,
    SetUpgradeTier,
    SetQuestBit,
    SetDungeonItem,
    SetDungeonKeys,
    SetTimeOfDay,
    GrantAllItems,
    FillAllAmmo,
    GrantAllEquipment,
    GrantAllSongs,
    GrantAllQuest,
    SavePosition,
    LoadPosition,
    Warp,
};

struct SaveEditCommand {
    SaveEditKind Kind = SaveEditKind::None;
    uint32_t OriginSave = 0;
    uint32_t OriginFile = 0;
    uint32_t OriginEntrance = 0;
    int A = 0;
    int B = 0;
    int C = 0;
    int D = 0;
};

struct SaveEditorState {
    std::mutex Mutex;
    ExtendedCheatOptions Options;
    SaveEditorSnapshot Snapshot;
    SavedPlayerPosition SavedPos;
    std::vector<SaveEditCommand> Pending;
    std::string Status;
    std::filesystem::path SaveDirectory;
    bool BackedUpThisSession = false;
    bool FreezeTimeCaptured = false;
    uint16_t FrozenDayTime = 0x8000;
    bool TimerCaptured = false;
    int16_t FrozenTimer = 0;
    bool SubTimerCaptured = false;
    int16_t FrozenSubTimer = 0;
};

inline SaveEditorState SaveEditor;

inline void SetSaveEditorBackupDirectory(const std::filesystem::path& directory) {
    std::lock_guard lock(SaveEditor.Mutex);
    SaveEditor.SaveDirectory = directory;
    SaveEditor.BackedUpThisSession = false;
}

inline void InvalidateSaveEditor() {
    std::lock_guard lock(SaveEditor.Mutex);
    SaveEditor.Snapshot = {};
    SaveEditor.Pending.clear();
    SaveEditor.FreezeTimeCaptured = false;
    SaveEditor.TimerCaptured = false;
    SaveEditor.SubTimerCaptured = false;
}

inline bool BackupSaveFilesOnceLocked() {
    if (!SaveEditor.Options.BackupBeforeEdits || SaveEditor.BackedUpThisSession) return true;
    if (SaveEditor.SaveDirectory.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::is_directory(SaveEditor.SaveDirectory, ec)) return false;
    static constexpr std::array<const char*, 7> kNames{
        "save00.bin", "save01.bin", "save02.bin", "save03.bin", "save04.bin", "save05.bin", "system.dat"};
    bool any = false;
    for (const char* name : kNames) {
        const auto path = SaveEditor.SaveDirectory / name;
        if (std::filesystem::exists(path, ec)) {
            if (!std::filesystem::is_regular_file(path, ec)) return false;
            any = true;
        }
        if (ec) return false;
    }
    if (!any) return true;

    const auto stamp = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto dest = SaveEditor.SaveDirectory / "editor-backups" / ("backup-" + std::to_string(stamp));
    if (!std::filesystem::create_directories(dest, ec)) return false;
    for (const char* name : kNames) {
        const auto src = SaveEditor.SaveDirectory / name;
        if (!std::filesystem::exists(src, ec)) {
            if (ec) return false;
            continue;
        }
        std::filesystem::copy_file(src, dest / name, std::filesystem::copy_options::none, ec);
        if (ec) return false;
    }
    SaveEditor.BackedUpThisSession = true;
    return true;
}

inline void QueueSaveEdit(SaveEditCommand cmd) {
    std::lock_guard lock(SaveEditor.Mutex);
    if (!SaveEditor.Snapshot.Ready) {
        SaveEditor.Status = "Load a save file in gameplay first.";
        return;
    }
    cmd.OriginSave = SaveEditor.Snapshot.Save;
    cmd.OriginFile = SaveEditor.Snapshot.File;
    cmd.OriginEntrance = SaveEditor.Snapshot.Entrance;
    SaveEditor.Pending.push_back(cmd);
    SaveEditor.Status = "Queued - return to gameplay to apply.";
}

inline int DefaultAmmoForSlot(uint8_t slot, uint32_t upgrades) {
    static constexpr std::array<int, 4> kStick{0, 10, 20, 30};
    static constexpr std::array<int, 4> kNut{0, 20, 30, 40};
    static constexpr std::array<int, 4> kBomb{0, 20, 30, 40};
    static constexpr std::array<int, 4> kArrow{0, 30, 40, 50};
    switch (slot) {
        case 0x00: return kStick[std::min<uint32_t>((upgrades >> 17) & 7u, 3u)];
        case 0x01: return kNut[std::min<uint32_t>((upgrades >> 20) & 7u, 3u)];
        case 0x02: return kBomb[std::min<uint32_t>((upgrades >> 3) & 7u, 3u)];
        case 0x03: return kArrow[std::min<uint32_t>(upgrades & 7u, 3u)];
        case 0x06: return kArrow[std::min<uint32_t>((upgrades >> 14) & 7u, 3u)];
        case 0x08: return 50;
        case 0x0E: return 10;
        default: return 0;
    }
}

template <class Memory>
inline bool ReadFloat32(Memory& m, uint32_t addr, float& out) {
    uint32_t bits = 0;
    if (!m.Read32(addr, &bits)) return false;
    out = std::bit_cast<float>(bits);
    return true;
}

template <class Memory>
inline bool WriteFloat32(Memory& m, uint32_t addr, float value) {
    return m.Write32(addr, std::bit_cast<uint32_t>(value));
}

template <class Memory, class WarpFn>
inline void UpdateSaveEditorImpl(Memory& m, uint32_t playState, uint32_t save,
                                 bool saveReadable, bool liveActionEligible,
                                 uint32_t hidButtons, WarpFn&& requestWarp) {
    std::lock_guard lock(SaveEditor.Mutex);

    if (!saveReadable) {
        auto dropped = std::move(SaveEditor.Pending);
        SaveEditor.Pending.clear();
        SaveEditor.Snapshot = {};
        SaveEditor.FreezeTimeCaptured = false;
        SaveEditor.TimerCaptured = false;
        SaveEditor.SubTimerCaptured = false;
        if (!dropped.empty())
            SaveEditor.Status = "Could not apply edits here. Try again during normal gameplay.";
        return;
    }

    SaveEditorSnapshot snap;
    uint32_t mode = 1;
    if (!m.Read32(save + SaveOffsets::EntranceIndex, &snap.Entrance) ||
        !m.Read32(save + SaveOffsets::LinkAge, reinterpret_cast<uint32_t*>(&snap.LinkAge)) ||
        !m.Read16(save + SaveOffsets::DayTime, &snap.DayTime) ||
        !m.Read16(save + SaveOffsets::HealthCapacity, &snap.HealthCapacity) ||
        !m.Read16(save + SaveOffsets::Health, &snap.Health) ||
        !m.Read8(save + SaveOffsets::MagicLevel, &snap.MagicLevel) ||
        !m.Read8(save + SaveOffsets::Magic, &snap.Magic) ||
        !m.Read16(save + SaveOffsets::Rupees, &snap.Rupees) ||
        !m.Read8(save + SaveOffsets::MagicAcquired, &snap.MagicAcquired) ||
        !m.Read8(save + SaveOffsets::DoubleMagic, &snap.DoubleMagic) ||
        !m.Read8(save + SaveOffsets::DoubleDefense, &snap.DoubleDefense) ||
        !m.Read16(save + SaveOffsets::Equipment, &snap.Equipment) ||
        !m.Read32(save + SaveOffsets::Upgrades, &snap.Upgrades) ||
        !m.Read32(save + SaveOffsets::QuestItems, &snap.QuestItems) ||
        !m.Read16(save + SaveOffsets::SkulltulaTokens, reinterpret_cast<uint16_t*>(&snap.Skulltulas)) ||
        !m.Read16(save + SaveOffsets::MapIndex, &snap.MapIndex) ||
        !m.Read32(save + SaveOffsets::FileNum, &snap.File) ||
        !m.Read32(save + SaveOffsets::GameMode, &mode) ||
        mode != 0 || snap.File > 2 ||
        snap.Health == 0 || snap.HealthCapacity < 0x30 || snap.HealthCapacity > 0x140 ||
        snap.Health > snap.HealthCapacity) {
        auto dropped = std::move(SaveEditor.Pending);
        SaveEditor.Pending.clear();
        SaveEditor.Snapshot = {};
        if (!dropped.empty())
            SaveEditor.Status = "Could not read active save state.";
        return;
    }

    for (size_t i = 0; i < snap.Items.size(); ++i)
        if (!m.Read8(save + SaveOffsets::InventoryItems + uint32_t(i), &snap.Items[i])) return;
    for (size_t i = 0; i < snap.Ammo.size(); ++i) {
        uint8_t raw = 0;
        if (!m.Read8(save + SaveOffsets::InventoryAmmo + uint32_t(i), &raw)) return;
        snap.Ammo[i] = static_cast<int8_t>(raw);
    }
    for (size_t i = 0; i < snap.DungeonItems.size(); ++i)
        if (!m.Read8(save + SaveOffsets::DungeonItems + uint32_t(i), &snap.DungeonItems[i])) return;
    for (size_t i = 0; i < snap.DungeonKeys.size(); ++i) {
        uint8_t raw = 0;
        if (!m.Read8(save + SaveOffsets::DungeonKeys + uint32_t(i), &raw)) return;
        snap.DungeonKeys[i] = static_cast<int8_t>(raw);
    }

    uint32_t player = 0;
    if (playState != 0) {
        uint16_t sceneRaw = 0;
        if (m.Read16(playState + SaveOffsets::PlaySceneId, &sceneRaw))
            snap.SceneId = static_cast<int16_t>(sceneRaw);
        if (m.Read32(playState + SaveOffsets::PlayPlayerHead, &player) && player != 0) {
            uint16_t yawRaw = 0;
            snap.HasPlayer =
                ReadFloat32(m, player + SaveOffsets::ActorWorldPos, snap.PlayerPos[0]) &&
                ReadFloat32(m, player + SaveOffsets::ActorWorldPos + 4, snap.PlayerPos[1]) &&
                ReadFloat32(m, player + SaveOffsets::ActorWorldPos + 8, snap.PlayerPos[2]) &&
                m.Read16(player + SaveOffsets::ActorShapeYaw, &yawRaw);
            snap.PlayerYaw = static_cast<int16_t>(yawRaw);
        }
    }

    snap.Ready = true;
    snap.Save = save;

    if (!liveActionEligible) {
        // Keep the live snapshot visible (Progress checklist & Save Editor) while paused
        // or transitioning, and hold any queued edits until active gameplay resumes.
        SaveEditor.FreezeTimeCaptured = false;
        SaveEditor.TimerCaptured = false;
        SaveEditor.SubTimerCaptured = false;
        SaveEditor.Snapshot = snap;
        return;
    }

    auto commands = std::move(SaveEditor.Pending);
    SaveEditor.Pending.clear();

    // Continuous extended SoH cheats
    const auto& opt = SaveEditor.Options;
    if (opt.MoonJump && player != 0 && (hidButtons & SaveOffsets::HidButtonL)) {
        (void)WriteFloat32(m, player + SaveOffsets::ActorVelocity + 4, 10.0f);
        (void)m.Write8(player + SaveOffsets::PlayerVoidDamage, 0);
    }
    if (opt.InfiniteSmallKeys && snap.MapIndex < snap.DungeonKeys.size()) {
        if (snap.DungeonKeys[snap.MapIndex] >= 0 && snap.DungeonKeys[snap.MapIndex] < 1) {
            if (m.Write8(save + SaveOffsets::DungeonKeys + snap.MapIndex, 1))
                snap.DungeonKeys[snap.MapIndex] = 1;
        }
    }
    if (opt.FreezeTimers) {
        uint16_t ts = 0, sec = 0, sts = 0, ssec = 0;
        if (m.Read16(save + SaveOffsets::TimerState, &ts) && m.Read16(save + SaveOffsets::TimerSeconds, &sec)) {
            if (ts != 0) {
                if (!SaveEditor.TimerCaptured) { SaveEditor.FrozenTimer = int16_t(sec); SaveEditor.TimerCaptured = true; }
                (void)m.Write16(save + SaveOffsets::TimerSeconds, uint16_t(SaveEditor.FrozenTimer));
            } else SaveEditor.TimerCaptured = false;
        }
        if (m.Read16(save + SaveOffsets::SubTimerState, &sts) && m.Read16(save + SaveOffsets::SubTimerSeconds, &ssec)) {
            if (sts != 0) {
                if (!SaveEditor.SubTimerCaptured) { SaveEditor.FrozenSubTimer = int16_t(ssec); SaveEditor.SubTimerCaptured = true; }
                (void)m.Write16(save + SaveOffsets::SubTimerSeconds, uint16_t(SaveEditor.FrozenSubTimer));
            } else SaveEditor.SubTimerCaptured = false;
        }
    } else {
        SaveEditor.TimerCaptured = false;
        SaveEditor.SubTimerCaptured = false;
    }
    if (opt.FreezeTime) {
        if (!SaveEditor.FreezeTimeCaptured) {
            SaveEditor.FrozenDayTime = snap.DayTime;
            SaveEditor.FreezeTimeCaptured = true;
        } else {
            (void)m.Write16(save + SaveOffsets::DayTime, SaveEditor.FrozenDayTime);
            snap.DayTime = SaveEditor.FrozenDayTime;
        }
    } else {
        SaveEditor.FreezeTimeCaptured = false;
    }
    if (opt.UnbreakableKnife) {
        uint8_t bgsFlag = 0;
        if (m.Read8(save + SaveOffsets::BiggoronFlag, &bgsFlag) && bgsFlag == 0 && (snap.Equipment & 4u))
            (void)m.Write16(save + SaveOffsets::SwordHealth, 8);
    }
    if (opt.HeartCap > 0) {
        const uint16_t cap = opt.HeartCap == 2 ? 0x10 : 0x30;
        if (snap.Health > cap) {
            if (m.Write16(save + SaveOffsets::Health, cap))
                snap.Health = cap;
        }
    }

    // One-shot Save Editor & Utility commands
    bool anyMutating = false;
    for (const auto& cmd : commands) {
        if (cmd.Kind != SaveEditKind::SavePosition && cmd.Kind != SaveEditKind::LoadPosition)
            anyMutating = true;
    }
    if (anyMutating && !BackupSaveFilesOnceLocked()) {
        SaveEditor.Snapshot = snap;
        SaveEditor.Status = "Save backup failed. No queued edits applied. Check storage and try again.";
        return;
    }

    for (const auto& cmd : commands) {
        if (cmd.OriginSave != save || cmd.OriginFile != snap.File || cmd.OriginEntrance != snap.Entrance) {
            SaveEditor.Status = "Scene or save file changed before edit applied. Try again.";
            continue;
        }
        bool ok = true;
        switch (cmd.Kind) {
            case SaveEditKind::SetHearts: {
                const int maxH = std::clamp(cmd.A, 3, 20);
                const uint16_t maxCap = uint16_t(maxH * 16);
                const uint16_t cur = uint16_t(std::clamp(cmd.B, 4, maxH * 4) * 4);
                const uint32_t pieces = uint32_t(std::clamp(cmd.C, 0, 3));
                const uint8_t dd = cmd.D ? 1 : 0;
                const uint32_t quest = (snap.QuestItems & 0x0FFFFFFFu) | (pieces << 28);
                ok = m.Write16(save + SaveOffsets::HealthCapacity, maxCap) &&
                     m.Write16(save + SaveOffsets::Health, cur) &&
                     m.Write32(save + SaveOffsets::QuestItems, quest) &&
                     m.Write8(save + SaveOffsets::DoubleDefense, dd) &&
                     m.Write8(save + SaveOffsets::DefenseHearts, dd ? uint8_t(20) : uint8_t(0));
                if (ok) {
                    snap.HealthCapacity = maxCap; snap.Health = cur;
                    snap.QuestItems = quest; snap.DoubleDefense = dd;
                }
                break;
            }
            case SaveEditKind::SetMagic: {
                const uint8_t level = uint8_t(std::clamp(cmd.A, 0, 2));
                const uint8_t maxMagic = level == 2 ? 96 : level == 1 ? 48 : 0;
                const uint8_t cur = uint8_t(std::clamp(cmd.B, 0, int(maxMagic)));
                ok = m.Write8(save + SaveOffsets::MagicLevel, level) &&
                     m.Write8(save + SaveOffsets::Magic, cur) &&
                     m.Write8(save + SaveOffsets::MagicAcquired, level > 0 ? 1 : 0) &&
                     m.Write8(save + SaveOffsets::DoubleMagic, level == 2 ? 1 : 0) &&
                     m.Write16(save + SaveOffsets::MagicCapacity, uint16_t(maxMagic)) &&
                     m.Write16(save + SaveOffsets::MagicState, 0);
                if (ok) {
                    snap.MagicLevel = level; snap.Magic = cur;
                    snap.MagicAcquired = level > 0 ? 1 : 0;
                    snap.DoubleMagic = level == 2 ? 1 : 0;
                }
                break;
            }
            case SaveEditKind::SetRupeesAndWallet: {
                const uint32_t wallet = uint32_t(std::clamp(cmd.B, 0, 2));
                static constexpr int kCaps[3]{99, 200, 500};
                const uint16_t rupees = uint16_t(std::clamp(cmd.A, 0, kCaps[wallet]));
                const uint32_t upgrades = (snap.Upgrades & ~0x00003000u) | (wallet << 12);
                ok = m.Write32(save + SaveOffsets::Upgrades, upgrades) &&
                     m.Write16(save + SaveOffsets::Rupees, rupees);
                if (ok) { snap.Upgrades = upgrades; snap.Rupees = rupees; }
                break;
            }
            case SaveEditKind::SetSkulltulas: {
                const int16_t count = int16_t(std::clamp(cmd.A, 0, 100));
                const uint32_t quest = count > 0 ? (snap.QuestItems | (1u << 23)) : (snap.QuestItems & ~(1u << 23));
                ok = m.Write16(save + SaveOffsets::SkulltulaTokens, uint16_t(count)) &&
                     m.Write32(save + SaveOffsets::QuestItems, quest);
                if (ok) { snap.Skulltulas = count; snap.QuestItems = quest; }
                break;
            }
            case SaveEditKind::SetInventorySlot: {
                if (cmd.A < 0 || cmd.A >= int(snap.Items.size())) { ok = false; break; }
                const uint8_t slot = uint8_t(cmd.A);
                const uint8_t item = uint8_t(cmd.B & 0xFF);
                ok = m.Write8(save + SaveOffsets::InventoryItems + slot, item);
                if (ok) snap.Items[slot] = item;
                if (ok && item != 0xFF) {
                    // Ensure at least tier-1 upgrade for ammo-bearing items so they can be used immediately.
                    for (const auto& spec : SaveInventorySpecs) {
                        if (spec.Slot == slot && spec.RequiredUpgrade >= 0) {
                            const auto& up = SaveUpgradeSpecs[size_t(spec.RequiredUpgrade)];
                            if (((snap.Upgrades & up.Mask) >> up.Shift) == 0) {
                                const uint32_t nextUp = (snap.Upgrades & ~up.Mask) | (1u << up.Shift);
                                if (m.Write32(save + SaveOffsets::Upgrades, nextUp))
                                    snap.Upgrades = nextUp;
                            }
                        }
                    }
                    if (slot < snap.Ammo.size()) {
                        const int cap = DefaultAmmoForSlot(slot, snap.Upgrades);
                        if (cap > 0 && snap.Ammo[slot] <= 0) {
                            if (m.Write8(save + SaveOffsets::InventoryAmmo + slot, uint8_t(cap)))
                                snap.Ammo[slot] = int8_t(cap);
                        }
                    }
                }
                break;
            }
            case SaveEditKind::SetEquipmentBit: {
                if (cmd.A < 0 || cmd.A >= 16) { ok = false; break; }
                const uint16_t bit = uint16_t(1u << cmd.A);
                const uint16_t nextEq = cmd.B ? uint16_t(snap.Equipment | bit) : uint16_t(snap.Equipment & ~bit);
                ok = m.Write16(save + SaveOffsets::Equipment, nextEq);
                if (ok) snap.Equipment = nextEq;
                if (ok && cmd.A == 2 && cmd.B) {
                    (void)m.Write8(save + SaveOffsets::BiggoronFlag, 1);
                    (void)m.Write16(save + SaveOffsets::SwordHealth, 8);
                }
                break;
            }
            case SaveEditKind::SetUpgradeTier: {
                if (cmd.A < 0 || cmd.A >= int(SaveUpgradeSpecs.size())) { ok = false; break; }
                const auto& up = SaveUpgradeSpecs[size_t(cmd.A)];
                const uint32_t tier = uint32_t(std::clamp(cmd.B, 0, int(up.MaxTier)));
                const uint32_t nextUp = (snap.Upgrades & ~up.Mask) | (tier << up.Shift);
                ok = m.Write32(save + SaveOffsets::Upgrades, nextUp);
                if (ok) snap.Upgrades = nextUp;
                break;
            }
            case SaveEditKind::SetQuestBit: {
                if (cmd.A < 0 || cmd.A >= 24) { ok = false; break; }
                const uint32_t bit = 1u << cmd.A;
                const uint32_t nextQ = cmd.B ? (snap.QuestItems | bit) : (snap.QuestItems & ~bit);
                ok = m.Write32(save + SaveOffsets::QuestItems, nextQ);
                if (ok) snap.QuestItems = nextQ;
                break;
            }
            case SaveEditKind::SetDungeonItem: {
                if (cmd.A < 0 || cmd.A >= int(snap.DungeonItems.size()) || cmd.B < 0 || cmd.B > 2) { ok = false; break; }
                const uint8_t bit = uint8_t(1u << cmd.B);
                const uint8_t nextVal = cmd.C ? uint8_t(snap.DungeonItems[cmd.A] | bit) : uint8_t(snap.DungeonItems[cmd.A] & ~bit);
                ok = m.Write8(save + SaveOffsets::DungeonItems + uint32_t(cmd.A), nextVal);
                if (ok) snap.DungeonItems[cmd.A] = nextVal;
                break;
            }
            case SaveEditKind::SetDungeonKeys: {
                if (cmd.A < 0 || cmd.A >= int(snap.DungeonKeys.size())) { ok = false; break; }
                const int8_t keys = int8_t(std::clamp(cmd.B, 0, 9));
                ok = m.Write8(save + SaveOffsets::DungeonKeys + uint32_t(cmd.A), uint8_t(keys));
                if (ok) snap.DungeonKeys[cmd.A] = keys;
                break;
            }
            case SaveEditKind::SetTimeOfDay: {
                const uint16_t dayTime = uint16_t(cmd.A & 0xFFFF);
                const uint32_t night = (dayTime < 0x4555 || dayTime >= 0xC000) ? 1u : 0u;
                ok = m.Write16(save + SaveOffsets::DayTime, dayTime) &&
                     m.Write32(save + SaveOffsets::NightFlag, night);
                if (ok) {
                    snap.DayTime = dayTime;
                    SaveEditor.FrozenDayTime = dayTime;
                }
                break;
            }
            case SaveEditKind::GrantAllItems: {
                uint32_t up = snap.Upgrades;
                for (const auto& spec : SaveInventorySpecs) {
                    if (spec.Slot >= 0x12) continue; // Keep trade/bottle slots independent
                    const uint8_t item = spec.AltItem != 0xFF ? spec.AltItem : spec.DefaultItem;
                    ok = m.Write8(save + SaveOffsets::InventoryItems + spec.Slot, item) && ok;
                    if (ok) snap.Items[spec.Slot] = item;
                    if (spec.RequiredUpgrade >= 0) {
                        const auto& u = SaveUpgradeSpecs[size_t(spec.RequiredUpgrade)];
                        if (((up & u.Mask) >> u.Shift) == 0) up = (up & ~u.Mask) | (1u << u.Shift);
                    }
                }
                for (uint8_t b = 0x12; b <= 0x15; ++b) {
                    if (snap.Items[b] == 0xFF) {
                        ok = m.Write8(save + SaveOffsets::InventoryItems + b, 0x14) && ok;
                        if (ok) snap.Items[b] = 0x14;
                    }
                }
                ok = m.Write32(save + SaveOffsets::Upgrades, up) && ok;
                if (ok) snap.Upgrades = up;
                for (uint8_t slot : {uint8_t(0), uint8_t(1), uint8_t(2), uint8_t(3), uint8_t(6), uint8_t(8), uint8_t(14)}) {
                    const int cap = DefaultAmmoForSlot(slot, snap.Upgrades);
                    if (cap > 0) {
                        ok = m.Write8(save + SaveOffsets::InventoryAmmo + slot, uint8_t(cap)) && ok;
                        if (ok) snap.Ammo[slot] = int8_t(cap);
                    }
                }
                break;
            }
            case SaveEditKind::FillAllAmmo: {
                for (uint8_t slot : {uint8_t(0), uint8_t(1), uint8_t(2), uint8_t(3), uint8_t(6), uint8_t(8), uint8_t(14)}) {
                    if (snap.Items[slot] == 0xFF) continue;
                    const int cap = DefaultAmmoForSlot(slot, snap.Upgrades);
                    if (cap > 0) {
                        ok = m.Write8(save + SaveOffsets::InventoryAmmo + slot, uint8_t(cap)) && ok;
                        if (ok) snap.Ammo[slot] = int8_t(cap);
                    }
                }
                break;
            }
            case SaveEditKind::GrantAllEquipment: {
                uint16_t eq = snap.Equipment;
                for (const auto& b : SaveEquipmentBits) eq |= uint16_t(1u << b.Bit);
                uint32_t up = snap.Upgrades;
                for (const auto& u : SaveUpgradeSpecs) up = (up & ~u.Mask) | (uint32_t(u.MaxTier) << u.Shift);
                ok = m.Write16(save + SaveOffsets::Equipment, eq) &&
                     m.Write32(save + SaveOffsets::Upgrades, up) &&
                     m.Write8(save + SaveOffsets::BiggoronFlag, 1) &&
                     m.Write16(save + SaveOffsets::SwordHealth, 8);
                if (ok) { snap.Equipment = eq; snap.Upgrades = up; }
                break;
            }
            case SaveEditKind::GrantAllSongs: {
                uint32_t q = snap.QuestItems;
                for (const auto& s : SaveSongs) q |= (1u << s.Bit);
                ok = m.Write32(save + SaveOffsets::QuestItems, q);
                if (ok) snap.QuestItems = q;
                break;
            }
            case SaveEditKind::GrantAllQuest: {
                uint32_t q = snap.QuestItems;
                for (const auto& s : SaveSpiritualStones) q |= (1u << s.Bit);
                for (const auto& md : SaveMedallions) q |= (1u << md.Bit);
                for (const auto& sg : SaveSongs) q |= (1u << sg.Bit);
                q |= (1u << 21) | (1u << 22);
                ok = m.Write32(save + SaveOffsets::QuestItems, q);
                if (ok) snap.QuestItems = q;
                break;
            }
            case SaveEditKind::SavePosition: {
                if (!snap.HasPlayer) { ok = false; break; }
                SaveEditor.SavedPos.Valid = true;
                SaveEditor.SavedPos.SceneId = snap.SceneId;
                SaveEditor.SavedPos.Pos = snap.PlayerPos;
                SaveEditor.SavedPos.Yaw = snap.PlayerYaw;
                SaveEditor.Status = "Saved Link's position in this scene.";
                continue;
            }
            case SaveEditKind::LoadPosition: {
                if (!snap.HasPlayer || !SaveEditor.SavedPos.Valid || player == 0) { ok = false; break; }
                if (SaveEditor.SavedPos.SceneId != snap.SceneId) {
                    SaveEditor.Status = "Saved position belongs to a different scene.";
                    continue;
                }
                ok = WriteFloat32(m, player + SaveOffsets::ActorWorldPos, SaveEditor.SavedPos.Pos[0]) &&
                     WriteFloat32(m, player + SaveOffsets::ActorWorldPos + 4, SaveEditor.SavedPos.Pos[1]) &&
                     WriteFloat32(m, player + SaveOffsets::ActorWorldPos + 8, SaveEditor.SavedPos.Pos[2]) &&
                     WriteFloat32(m, player + SaveOffsets::ActorVelocity, 0.0f) &&
                     WriteFloat32(m, player + SaveOffsets::ActorVelocity + 4, 0.0f) &&
                     WriteFloat32(m, player + SaveOffsets::ActorVelocity + 8, 0.0f) &&
                     m.Write16(player + SaveOffsets::ActorShapeYaw, uint16_t(SaveEditor.SavedPos.Yaw));
                SaveEditor.Status = ok ? "Teleported to saved position." : "Could not move Link.";
                continue;
            }
            case SaveEditKind::Warp: {
                if (playState == 0) { ok = false; break; }
                if (cmd.B >= 0 && cmd.B <= 1)
                    ok = m.Write8(playState + SaveOffsets::PlayLinkAgeOnLoad, uint8_t(cmd.B)) && ok;
                if (cmd.C >= 0 && cmd.C <= 1)
                    ok = m.Write16(save + SaveOffsets::DayTime, cmd.C ? 0x0000u : 0x8000u) && ok;
                ok = m.Write32(save + SaveOffsets::RespawnFlag, 0) && ok;
                if (ok) ok = requestWarp(playState, uint16_t(cmd.A & 0xFFFF));
                SaveEditor.Status = ok ? "Warping..." : "Warp could not start right now. Try again in settled gameplay.";
                continue;
            }
            case SaveEditKind::None:
                break;
        }
        SaveEditor.Status = ok
            ? "Changes applied. Save in game to keep them."
            : "Some changes could not be applied. Try again during normal gameplay.";
    }

    SaveEditor.Snapshot = snap;
}

template <class Memory, class WarpFn>
inline void UpdateSaveEditorImpl(Memory& m, uint32_t playState, uint32_t save,
                                 bool eligible, uint32_t hidButtons, WarpFn&& requestWarp) {
    UpdateSaveEditorImpl(m, playState, save, eligible, eligible, hidButtons, std::forward<WarpFn>(requestWarp));
}

} // namespace RetunedFrontend
