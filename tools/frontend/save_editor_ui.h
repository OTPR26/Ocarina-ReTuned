// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "fast/oot3d/retuned_blue_style.h"
#include "fast/oot3d/retuned_cheats.h"
#include "fast/oot3d/retuned_game_icons.h"
#include "fast/oot3d/retuned_save_editor.h"
#include "ship/Context.h"
#include "ship/config/Config.h"
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace RetunedFrontend {

inline void PersistAllCheatOptions() {
    auto config = Ship::Context::GetRawInstance()->GetConfig();
    const auto base = Cheats.Options;
    const auto ext = SaveEditor.Options;
    nlohmann::json block{
        {"health", base.Health},
        {"magic", base.Magic},
        {"ammo", base.Ammo},
        {"rupees", base.Rupees},
        {"moon_jump", ext.MoonJump},
        {"infinite_keys", ext.InfiniteSmallKeys},
        {"freeze_timers", ext.FreezeTimers},
        {"freeze_time", ext.FreezeTime},
        {"unbreakable_knife", ext.UnbreakableKnife},
        {"heart_cap", ext.HeartCap},
        {"backup_before_edits", ext.BackupBeforeEdits},
    };
    if (!config->SetBlock("Cheats", block))
        Cheats.Message = "Could not save cheat settings. Your previous settings remain active.";
}

inline void DrawSaveSummaryBar(const SaveEditorSnapshot& snap) {
    if (!snap.Ready) return;
    struct StatChip {
        GameIconRect Icon;
        std::string Text;
    };
    char slotBuf[32], heartBuf[24], magicBuf[24], rupeeBuf[24], skullBuf[24];
    std::snprintf(slotBuf, sizeof(slotBuf), "Slot %u (%s)", snap.File + 1, snap.LinkAge == 0 ? "Adult" : "Child");
    std::snprintf(heartBuf, sizeof(heartBuf), "%d/%d", snap.HeartQuarters() / 4, snap.MaxHearts());
    std::snprintf(magicBuf, sizeof(magicBuf), "%d/%d", int(snap.Magic),
                  snap.MagicLevel == 2 ? 96 : snap.MagicLevel == 1 ? 48 : 0);
    std::snprintf(rupeeBuf, sizeof(rupeeBuf), "%d/%d", int(snap.Rupees), snap.WalletCapacity());
    std::snprintf(skullBuf, sizeof(skullBuf), "%d/100", std::clamp(int(snap.Skulltulas), 0, 100));

    const std::array<StatChip, 5> chips{{
        {{}, slotBuf},
        {GameItemIconRect(0x72), heartBuf},
        {GameItemIconRect(0x79), magicBuf},
        {GameItemIconRect(0x56), rupeeBuf},
        {GameItemIconRect(0x71), skullBuf},
    }};

    const float f = ImGui::GetFontSize();
    const float availW = ImGui::GetContentRegionAvail().x;
    const float padX = f * 0.65f;
    const float padY = f * 0.42f;
    const float chipGapX = f * 0.60f;
    const float chipGapY = f * 0.35f;
    const float iconSize = std::max(f * 1.0f, 18.f);
    const float rowH = std::max(f * 1.45f, iconSize + 4.f);

    // Measure wrapped chip positions before drawing the backing card so it never overflows.
    struct Placed {
        size_t Index;
        float X, Y, W;
        GameIconSprite Sprite;
    };
    std::vector<Placed> placed;
    placed.reserve(chips.size());
    float curX = padX, curY = padY;
    for (size_t i = 0; i < chips.size(); ++i) {
        const auto sprite = ResolveGameIcon(chips[i].Icon);
        const float textW = ImGui::CalcTextSize(chips[i].Text.c_str()).x;
        const float w = (sprite.Valid() ? iconSize + f * 0.35f : 0.f) + textW + f * 0.55f;
        if (curX > padX && curX + w + padX > availW) {
            curX = padX;
            curY += rowH + chipGapY;
        }
        placed.push_back({i, curX, curY, w, sprite});
        curX += w + chipGapX;
    }
    const float cardH = curY + rowH + padY;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(p, {p.x + availW, p.y + cardH}, IM_COL32(16, 26, 44, 215), 10.f);
    draw->AddRect(p, {p.x + availW, p.y + cardH}, IM_COL32(88, 128, 180, 95), 10.f, 0, 1.0f);

    for (const auto& item : placed) {
        float x = p.x + item.X;
        const float y = p.y + item.Y;
        if (item.Sprite.Valid()) {
            const ImVec2 b0(x, y + (rowH - iconSize) * 0.5f);
            DrawGameIconInBox(draw, item.Sprite, b0, {b0.x + iconSize, b0.y + iconSize}, true);
            x += iconSize + f * 0.35f;
        }
        const ImU32 col = item.Index == 0 ? IM_COL32(138, 204, 255, 255) : IM_COL32(236, 242, 250, 245);
        draw->AddText({x, y + (rowH - f) * 0.5f}, col, chips[item.Index].Text.c_str());
    }
    ImGui::Dummy({availW, cardH});
    ImGui::Spacing();
}

inline void DrawSaveEditorSubTabs(int& section) {
    static constexpr std::array<const char*, 6> kSections{
        "Live Cheats", "Stats", "Items", "Gear", "Quest", "Warp & Pos"
    };
    const bool popupOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    if (!popupOpen && !ImGui::IsAnyItemActive()) {
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL2, false))
            section = (section + int(kSections.size()) - 1) % int(kSections.size());
        else if (ImGui::IsKeyPressed(ImGuiKey_GamepadR2, false))
            section = (section + 1) % int(kSections.size());
    }
    const float avail = ImGui::GetContentRegionAvail().x;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float font = ImGui::GetFontSize();
    const float h = std::max(font * 2.0f, 34.f);
    const int count = int(kSections.size());
    const float minW = font * 5.2f;
    const bool wrap = (avail - spacing * (count - 1)) / count < minW;
    const float w = wrap ? std::max(minW, (avail - spacing * 2) / 3.f)
                         : (avail - spacing * (count - 1)) / count;
    for (int i = 0; i < count; ++i) {
        if (i > 0 && (!wrap || (i % 3) != 0)) ImGui::SameLine();
        ImGui::PushID(100 + i);
        if (TopTabButton(kSections[i], section == i, w, h)) section = i;
        ImGui::PopID();
    }
    ImGui::Spacing();
}

inline int EditorColumns() {
    return ImGui::GetContentRegionAvail().x >= ImGui::GetFontSize() * 44.f ? 2 : 1;
}

inline void DrawLiveCheatsSection() {
    SaveEditorSnapshot snap;
    {
        std::lock_guard seLock(SaveEditor.Mutex);
        snap = SaveEditor.Snapshot;
    }
    DrawSaveSummaryBar(snap);

    const int cols = EditorColumns();
    bool changed = false;
    {
        std::lock_guard lock(Cheats.Mutex);
        std::lock_guard seLock(SaveEditor.Mutex);
        SectionHeading("RESOURCES", true);
        changed |= Toggle("Infinite health", &Cheats.Options.Health);
        changed |= Toggle("Infinite magic", &Cheats.Options.Magic);
        changed |= Toggle("Infinite rupees", &Cheats.Options.Rupees);
        changed |= Toggle("Infinite small keys", &SaveEditor.Options.InfiniteSmallKeys);
        changed |= Toggle("Unbreakable Giant's Knife", &SaveEditor.Options.UnbreakableKnife);

        SectionHeading("MOVEMENT, TIME & BACKUPS");
        changed |= Toggle("Moon Jump (hold L)", &SaveEditor.Options.MoonJump);
        changed |= Toggle("Freeze countdown timers", &SaveEditor.Options.FreezeTimers);
        changed |= Toggle("Freeze time of day", &SaveEditor.Options.FreezeTime);
        changed |= Toggle("Back up saves before edits", &SaveEditor.Options.BackupBeforeEdits);

        SectionHeading("HEART CAP CHALLENGE");
        constexpr std::array<const char*, 3> kCaps{"Off", "3-Heart Cap", "1-Heart Challenge"};
        for (int i = 0; i < 3; ++i) {
            char hid[32]; std::snprintf(hid, sizeof(hid), "##HeartCap_%d", i);
            if (ChoiceBar(hid, kCaps[size_t(i)], SaveEditor.Options.HeartCap == i)) {
                SaveEditor.Options.HeartCap = i;
                changed = true;
            }
        }
        if (changed) PersistAllCheatOptions();
    }

    SectionHeading("TIME OF DAY");
    ImGui::BeginDisabled(!snap.Ready);
    struct TimePreset { const char* Label; uint16_t Value; };
    static constexpr std::array<TimePreset, 4> kTimes{{
        {"Dawn", 0x4555}, {"Noon", 0x8000}, {"Dusk", 0xC000}, {"Midnight", 0x0000}
    }};
    for (size_t i = 0; i < kTimes.size(); ++i) {
        if (i > 0) ImGui::SameLine();
        if (ImGui::Button(kTimes[i].Label, ImVec2(ImGui::GetFontSize() * 6.5f, 0))) {
            SaveEditCommand cmd;
            cmd.Kind = SaveEditKind::SetTimeOfDay;
            cmd.A = int(kTimes[i].Value);
            QueueSaveEdit(cmd);
        }
    }
    ImGui::EndDisabled();

    SectionHeading("AMMUNITION CHEATS");
    std::lock_guard lock(Cheats.Mutex);
    auto& options = Cheats.Options;
    const auto& state = Cheats.Snapshot;
    bool ammoChanged = false;
    if (cols == 2 && ImGui::BeginTable("##AmmoCols", 2, ImGuiTableFlags_SizingStretchSame)) {
        for (unsigned i = 0; i < CheatAmmunition.size(); ++i) {
            if (state.Ready && state.Capacity[i] == 0) continue;
            ImGui::TableNextColumn();
            ImGui::PushID(int(i));
            std::string label = std::string("Infinite ") + CheatAmmunition[i].Name;
            if (Toggle(label.c_str(), &options.Ammo[i])) ammoChanged = true;
            ImGui::PopID();
        }
        ImGui::EndTable();
    } else {
        for (unsigned i = 0; i < CheatAmmunition.size(); ++i) {
            if (state.Ready && state.Capacity[i] == 0) continue;
            ImGui::PushID(int(i));
            std::string label = std::string("Infinite ") + CheatAmmunition[i].Name;
            if (Toggle(label.c_str(), &options.Ammo[i])) ammoChanged = true;
            ImGui::PopID();
        }
    }
    if (ammoChanged) PersistAllCheatOptions();
    if (!state.Ready)
        ImGui::TextDisabled("Load a save file in gameplay to manage active ammo capacities.");
}

inline void DrawStatsEditorSection() {
    SaveEditorSnapshot snap;
    std::string status;
    {
        std::lock_guard lock(SaveEditor.Mutex);
        snap = SaveEditor.Snapshot;
        status = SaveEditor.Status;
    }
    if (!snap.Ready) {
        ImGui::TextWrapped("Load a save file in gameplay to edit player stats.");
        return;
    }
    DrawSaveSummaryBar(snap);

    static uint32_t lastKey = 0;
    static int maxHearts = 3, curQuarters = 12, heartPieces = 0;
    static bool doubleDefense = false;
    static int magicLevel = 0, curMagic = 0;
    static int walletTier = 0, rupees = 0;
    static int skulltulas = 0;
    auto syncDraft = [&] {
        maxHearts = snap.MaxHearts();
        curQuarters = snap.HeartQuarters();
        heartPieces = snap.HeartPieces();
        doubleDefense = snap.DoubleDefense != 0;
        magicLevel = std::clamp(int(snap.MagicLevel), 0, 2);
        curMagic = int(snap.Magic);
        walletTier = snap.WalletTier();
        rupees = int(snap.Rupees);
        skulltulas = std::clamp(int(snap.Skulltulas), 0, 100);
    };
    const uint32_t key = (snap.File << 24) ^ snap.Entrance ^ uint32_t(snap.HealthCapacity << 8);
    if (lastKey == 0) { syncDraft(); lastKey = key ? key : 1; }

    if (ImGui::Button("Refresh from game")) syncDraft();
    ImGui::Spacing();

    auto drawHearts = [&] {
        SectionHeading("HEARTS & DEFENSE", true);
        if (SliderIntRow("##EdMaxHearts", "Max hearts", &maxHearts, 3, 20))
            curQuarters = std::clamp(curQuarters, 4, maxHearts * 4);
        char heartBuf[32];
        static constexpr const char* kFrac[4]{"", " 1/4", " 1/2", " 3/4"};
        std::snprintf(heartBuf, sizeof(heartBuf), "%d%s hearts", curQuarters / 4, kFrac[curQuarters % 4]);
        SliderIntRow("##EdCurHearts", "Current hearts", &curQuarters, 4, maxHearts * 4, heartBuf);
        SliderIntRow("##EdHeartPieces", "Pieces of Heart", &heartPieces, 0, 3);
        Toggle("Double defense", &doubleDefense);
        if (ImGui::Button("Apply hearts")) {
            SaveEditCommand cmd;
            cmd.Kind = SaveEditKind::SetHearts;
            cmd.A = maxHearts; cmd.B = curQuarters; cmd.C = heartPieces; cmd.D = doubleDefense ? 1 : 0;
            QueueSaveEdit(cmd);
        }
    };
    auto drawMagicAndWallet = [&] {
        SectionHeading("MAGIC METER");
        constexpr std::array<const char*, 3> kMagicLabels{"None", "Normal (48)", "Double (96)"};
        for (int i = 0; i < 3; ++i) {
            char mid[32]; std::snprintf(mid, sizeof(mid), "##EdMagic_%d", i);
            if (ChoiceBar(mid, kMagicLabels[size_t(i)], magicLevel == i)) {
                magicLevel = i;
                curMagic = magicLevel == 2 ? 96 : magicLevel == 1 ? 48 : 0;
            }
        }
        const int magicCap = magicLevel == 2 ? 96 : magicLevel == 1 ? 48 : 0;
        ImGui::BeginDisabled(magicCap == 0);
        SliderIntRow("##EdCurMagic", "Current magic", &curMagic, 0, std::max(1, magicCap));
        ImGui::EndDisabled();
        if (ImGui::Button("Apply magic")) {
            SaveEditCommand cmd; cmd.Kind = SaveEditKind::SetMagic;
            cmd.A = magicLevel; cmd.B = magicCap == 0 ? 0 : curMagic;
            QueueSaveEdit(cmd);
        }
        SectionHeading("WALLET & RUPEES");
        static constexpr int kWalletCaps[3]{99, 200, 500};
        constexpr std::array<const char*, 3> kWalletLabels{"Child (99)", "Adult (200)", "Giant's (500)"};
        for (int i = 0; i < 3; ++i) {
            char wid[32]; std::snprintf(wid, sizeof(wid), "##EdWallet_%d", i);
            if (ChoiceBar(wid, kWalletLabels[size_t(i)], walletTier == i)) {
                walletTier = i;
                rupees = std::clamp(rupees, 0, kWalletCaps[walletTier]);
            }
        }
        SliderIntRow("##EdRupees", "Rupees", &rupees, 0, kWalletCaps[walletTier]);
        if (ImGui::Button("Apply rupees & wallet")) {
            SaveEditCommand cmd; cmd.Kind = SaveEditKind::SetRupeesAndWallet;
            cmd.A = rupees; cmd.B = walletTier;
            QueueSaveEdit(cmd);
        }
        SectionHeading("GOLD SKULLTULAS");
        SliderIntRow("##EdSkulltulas", "Gold Skulltulas", &skulltulas, 0, 100);
        if (ImGui::Button("Apply skulltulas")) {
            SaveEditCommand cmd; cmd.Kind = SaveEditKind::SetSkulltulas;
            cmd.A = skulltulas;
            QueueSaveEdit(cmd);
        }
    };

    drawHearts();
    drawMagicAndWallet();

    if (!status.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", status.c_str());
    }
}

inline void DrawItemsEditorSection() {
    SaveEditorSnapshot snap;
    std::string status;
    {
        std::lock_guard lock(SaveEditor.Mutex);
        snap = SaveEditor.Snapshot;
        status = SaveEditor.Status;
    }
    if (!snap.Ready) {
        ImGui::TextWrapped("Load a save file in gameplay to edit inventory and bottles.");
        return;
    }
    DrawSaveSummaryBar(snap);

    if (ImGui::Button("Give all items & 4 bottles")) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::GrantAllItems; QueueSaveEdit(cmd);
    }
    ImGui::SameLine();
    if (ImGui::Button("Refill all ammo")) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::FillAllAmmo; QueueSaveEdit(cmd);
    }

    SectionHeading("BOTTLES");
    auto drawBottle = [&](int b) {
        const uint8_t slot = uint8_t(0x12 + b);
        const uint8_t curItem = snap.Items[slot];
        int selected = 0;
        for (int i = 0; i < int(SaveBottleOptions.size()); ++i)
            if (SaveBottleOptions[i].ItemId == curItem) selected = i;
        char title[24], cid[32];
        std::snprintf(title, sizeof(title), "Bottle %d", b + 1);
        std::snprintf(cid, sizeof(cid), "##Bottle_%d", b);
        ImGui::TextUnformatted(title);
        ImGui::SetNextItemWidth(-1.f);
        if (ImGui::BeginCombo(cid, SaveBottleOptions[selected].Name)) {
            for (int i = 0; i < int(SaveBottleOptions.size()); ++i) {
                if (ImGui::Selectable(SaveBottleOptions[i].Name, i == selected)) {
                    SaveEditCommand cmd;
                    cmd.Kind = SaveEditKind::SetInventorySlot;
                    cmd.A = slot; cmd.B = SaveBottleOptions[i].ItemId;
                    QueueSaveEdit(cmd);
                }
            }
            ImGui::EndCombo();
        }
    };
    for (int b = 0; b < 4; ++b) drawBottle(b);

    SectionHeading("INVENTORY ITEMS");
    auto drawItem = [&](size_t i) {
        const auto& spec = SaveInventorySpecs[i];
        const uint8_t cur = snap.Items[spec.Slot];
        ImGui::PushID(int(i));
        if (spec.AltItem == 0xFF) {
            bool owned = (cur != 0xFF);
            if (Toggle(spec.Name, &owned)) {
                SaveEditCommand cmd;
                cmd.Kind = SaveEditKind::SetInventorySlot;
                cmd.A = spec.Slot; cmd.B = owned ? spec.DefaultItem : 0xFF;
                QueueSaveEdit(cmd);
            }
        } else {
            int tier = cur == 0xFF ? 0 : (cur == spec.AltItem ? 2 : 1);
            std::string itemsList = std::string("Not owned") + '\0' + spec.Name + '\0' + spec.AltName + '\0';
            ImGui::TextUnformatted(spec.Name);
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::Combo("##ItemTier", &tier, itemsList.c_str())) {
                SaveEditCommand cmd;
                cmd.Kind = SaveEditKind::SetInventorySlot;
                cmd.A = spec.Slot;
                cmd.B = tier == 0 ? 0xFF : (tier == 1 ? spec.DefaultItem : spec.AltItem);
                QueueSaveEdit(cmd);
            }
        }
        ImGui::PopID();
    };
    for (size_t i = 0; i < SaveInventorySpecs.size(); ++i) drawItem(i);

    if (!status.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", status.c_str());
    }
}

inline void DrawGearEditorSection() {
    SaveEditorSnapshot snap;
    std::string status;
    {
        std::lock_guard lock(SaveEditor.Mutex);
        snap = SaveEditor.Snapshot;
        status = SaveEditor.Status;
    }
    if (!snap.Ready) {
        ImGui::TextWrapped("Load a save file in gameplay to edit equipment and upgrades.");
        return;
    }
    DrawSaveSummaryBar(snap);

    if (ImGui::Button("Give all equipment & max upgrades")) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::GrantAllEquipment; QueueSaveEdit(cmd);
    }

    SectionHeading("EQUIPMENT");
    for (size_t i = 0; i < SaveEquipmentBits.size(); ++i) {
        const auto& eq = SaveEquipmentBits[i];
        bool owned = (snap.Equipment & (1u << eq.Bit)) != 0;
        ImGui::PushID(int(i));
        if (Toggle(eq.Name, &owned)) {
            SaveEditCommand cmd;
            cmd.Kind = SaveEditKind::SetEquipmentBit;
            cmd.A = eq.Bit; cmd.B = owned ? 1 : 0;
            QueueSaveEdit(cmd);
        }
        ImGui::PopID();
    }

    SectionHeading("UPGRADES");
    for (size_t i = 0; i < SaveUpgradeSpecs.size(); ++i) {
        const auto& up = SaveUpgradeSpecs[i];
        int tier = snap.UpgradeTier(i);
        ImGui::PushID(200 + int(i));
        ImGui::TextUnformatted(up.Name);
        ImGui::SetNextItemWidth(-1.f);
        if (ImGui::BeginCombo("##UpCombo", up.Tiers[size_t(tier)])) {
            for (int t = 0; t <= int(up.MaxTier); ++t) {
                if (ImGui::Selectable(up.Tiers[size_t(t)], t == tier)) {
                    SaveEditCommand cmd;
                    cmd.Kind = SaveEditKind::SetUpgradeTier;
                    cmd.A = int(i); cmd.B = t;
                    QueueSaveEdit(cmd);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }

    if (!status.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", status.c_str());
    }
}

inline void DrawQuestEditorSection() {
    SaveEditorSnapshot snap;
    std::string status;
    {
        std::lock_guard lock(SaveEditor.Mutex);
        snap = SaveEditor.Snapshot;
        status = SaveEditor.Status;
    }
    if (!snap.Ready) {
        ImGui::TextWrapped("Load a save file in gameplay to edit quest progress and dungeons.");
        return;
    }
    DrawSaveSummaryBar(snap);

    if (ImGui::Button("Learn all 12 songs")) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::GrantAllSongs; QueueSaveEdit(cmd);
    }
    ImGui::SameLine();
    if (ImGui::Button("Grant all stones, medallions & songs")) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::GrantAllQuest; QueueSaveEdit(cmd);
    }

    auto bitList = [&](const char* heading, const auto& list, int idBase) {
        SectionHeading(heading);
        for (size_t i = 0; i < list.size(); ++i) {
            bool owned = (snap.QuestItems & (1u << list[i].Bit)) != 0;
            ImGui::PushID(idBase + int(i));
            if (Toggle(list[i].Name, &owned)) {
                SaveEditCommand cmd;
                cmd.Kind = SaveEditKind::SetQuestBit;
                cmd.A = list[i].Bit; cmd.B = owned ? 1 : 0;
                QueueSaveEdit(cmd);
            }
            ImGui::PopID();
        }
    };

    bitList("SPIRITUAL STONES", SaveSpiritualStones, 300);
    bitList("MEDALLIONS", SaveMedallions, 320);
    bitList("OCARINA SONGS", SaveSongs, 340);

    SectionHeading("SPECIAL ITEMS");
    bool agony = (snap.QuestItems & (1u << 21)) != 0;
    bool card = (snap.QuestItems & (1u << 22)) != 0;
    if (Toggle("Shard of Agony", &agony)) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::SetQuestBit; cmd.A = 21; cmd.B = agony ? 1 : 0; QueueSaveEdit(cmd);
    }
    if (Toggle("Gerudo's Membership Card", &card)) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::SetQuestBit; cmd.A = 22; cmd.B = card ? 1 : 0; QueueSaveEdit(cmd);
    }

    SectionHeading("DUNGEON ITEMS & SMALL KEYS");
    static int selectedDungeon = 0;
    ImGui::TextUnformatted("Dungeon");
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::BeginCombo("##DungeonSelect", SaveDungeons[size_t(selectedDungeon)].Name)) {
        for (int i = 0; i < int(SaveDungeons.size()); ++i)
            if (ImGui::Selectable(SaveDungeons[size_t(i)].Name, i == selectedDungeon))
                selectedDungeon = i;
        ImGui::EndCombo();
    }
    const uint8_t dIdx = SaveDungeons[size_t(selectedDungeon)].Index;
    bool bossKey = (snap.DungeonItems[dIdx] & 1u) != 0;
    bool compass = (snap.DungeonItems[dIdx] & 2u) != 0;
    bool map = (snap.DungeonItems[dIdx] & 4u) != 0;
    if (Toggle("Boss Key", &bossKey)) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::SetDungeonItem; cmd.A = dIdx; cmd.B = 0; cmd.C = bossKey ? 1 : 0; QueueSaveEdit(cmd);
    }
    if (Toggle("Compass", &compass)) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::SetDungeonItem; cmd.A = dIdx; cmd.B = 1; cmd.C = compass ? 1 : 0; QueueSaveEdit(cmd);
    }
    if (Toggle("Dungeon Map", &map)) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::SetDungeonItem; cmd.A = dIdx; cmd.B = 2; cmd.C = map ? 1 : 0; QueueSaveEdit(cmd);
    }
    int keys = std::clamp(int(snap.DungeonKeys[dIdx]), 0, 9);
    if (SliderIntRow("##EdSmallKeys", "Small keys", &keys, 0, 9)) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::SetDungeonKeys; cmd.A = dIdx; cmd.B = keys; QueueSaveEdit(cmd);
    }

    if (!status.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", status.c_str());
    }
}

inline void DrawWarpAndPositionSection() {
    SaveEditorSnapshot snap;
    SavedPlayerPosition savedPos;
    std::string status;
    {
        std::lock_guard lock(SaveEditor.Mutex);
        snap = SaveEditor.Snapshot;
        savedPos = SaveEditor.SavedPos;
        status = SaveEditor.Status;
    }
    if (!snap.Ready) {
        ImGui::TextWrapped("Load a save file in gameplay to save positions or warp.");
        return;
    }
    DrawSaveSummaryBar(snap);

    SectionHeading("POSITION BOOKMARK", true);
    if (snap.HasPlayer) {
        ImGui::TextWrapped("Current: X %.1f   Y %.1f   Z %.1f   (Scene %d)",
                           snap.PlayerPos[0], snap.PlayerPos[1], snap.PlayerPos[2], int(snap.SceneId));
    }
    if (ImGui::Button("Save current position")) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::SavePosition; QueueSaveEdit(cmd);
    }
    ImGui::SameLine();
    const bool canLoad = savedPos.Valid && savedPos.SceneId == snap.SceneId;
    ImGui::BeginDisabled(!canLoad);
    if (ImGui::Button("Teleport to saved position")) {
        SaveEditCommand cmd; cmd.Kind = SaveEditKind::LoadPosition; QueueSaveEdit(cmd);
    }
    ImGui::EndDisabled();
    if (savedPos.Valid) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("Bookmarked: X %.1f, Y %.1f, Z %.1f (Scene %d%s)",
                           savedPos.Pos[0], savedPos.Pos[1], savedPos.Pos[2],
                           int(savedPos.SceneId),
                           savedPos.SceneId == snap.SceneId ? " - ready" : " - different scene");
        ImGui::PopStyleColor();
    }

    SectionHeading("BETTER WARP");
    static int ageChoice = 0;  // 0=Keep, 1=Adult, 2=Child
    static int timeChoice = 0; // 0=Keep, 1=Day, 2=Night
    const int cols = EditorColumns();
    ImGui::TextUnformatted("Age on arrival");
    ImGui::SetNextItemWidth(-1.f);
    ImGui::Combo("##WarpAge", &ageChoice, "Keep current\0Adult Link\0Child Link\0");
    ImGui::TextUnformatted("Time on arrival");
    ImGui::SetNextItemWidth(-1.f);
    ImGui::Combo("##WarpTime", &timeChoice, "Keep current\0Day (Noon)\0Night (Midnight)\0");

    const int warpCols = ImGui::GetContentRegionAvail().x >= ImGui::GetFontSize() * 54.f ? 3 : cols;
    const char* currentGroup = nullptr;
    bool inTable = false;
    for (size_t i = 0; i < SaveWarpDestinations.size(); ++i) {
        const auto& dest = SaveWarpDestinations[i];
        if (!currentGroup || std::string_view(currentGroup) != dest.Group) {
            if (inTable) { ImGui::EndTable(); inTable = false; }
            currentGroup = dest.Group;
            ImGui::Spacing();
            ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", currentGroup);
            if (warpCols > 1) {
                char tid[32];
                std::snprintf(tid, sizeof(tid), "##Warp_%s", currentGroup);
                inTable = ImGui::BeginTable(tid, warpCols, ImGuiTableFlags_SizingStretchSame);
            }
        }
        if (inTable) ImGui::TableNextColumn();
        ImGui::PushID(500 + int(i));
        if (ImGui::Button(dest.Name, ImVec2(-1, std::max(ImGui::GetFontSize() * 2.0f, 36.f)))) {
            SaveEditCommand cmd;
            cmd.Kind = SaveEditKind::Warp;
            cmd.A = int(dest.Entrance);
            cmd.B = ageChoice == 0 ? -1 : (ageChoice == 1 ? 0 : 1);
            cmd.C = timeChoice == 0 ? -1 : (timeChoice == 1 ? 0 : 1);
            QueueSaveEdit(cmd);
        }
        ImGui::PopID();
    }
    if (inTable) ImGui::EndTable();

    if (!status.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", status.c_str());
    }
}

inline void DrawCheatsSectionByIndex(int section) {
    switch (section) {
        case 0: DrawLiveCheatsSection(); break;
        case 1: DrawStatsEditorSection(); break;
        case 2: DrawItemsEditorSection(); break;
        case 3: DrawGearEditorSection(); break;
        case 4: DrawQuestEditorSection(); break;
        case 5: DrawWarpAndPositionSection(); break;
        default: DrawLiveCheatsSection(); break;
    }
}

inline int ActiveLiveCheatsCount() {
    int n = 0;
    {
        std::lock_guard lock(Cheats.Mutex);
        if (Cheats.Options.Health) ++n;
        if (Cheats.Options.Magic) ++n;
        if (Cheats.Options.Rupees) ++n;
        for (bool a : Cheats.Options.Ammo) if (a) ++n;
    }
    {
        std::lock_guard lock(SaveEditor.Mutex);
        if (SaveEditor.Options.InfiniteSmallKeys) ++n;
        if (SaveEditor.Options.MoonJump) ++n;
        if (SaveEditor.Options.FreezeTimers) ++n;
        if (SaveEditor.Options.FreezeTime) ++n;
        if (SaveEditor.Options.UnbreakableKnife) ++n;
        if (SaveEditor.Options.HeartCap != 0) ++n;
    }
    return n;
}

inline void DrawCheatsAndSaveEditor() {
    static int section = 0;
    DrawSaveEditorSubTabs(section);
    DrawCheatsSectionByIndex(section);
}

inline bool ProgressLeftOptionBar(const char* id, const char* key, const char* value,
                                  const GameIconRect& iconRect, bool selected,
                                  bool valueAccent = false, bool* outFocused = nullptr) {
    const float f = ImGui::GetFontSize();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = std::max(f * 2.55f, 46.f);
    const auto p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {width, height}, ImGuiButtonFlags_EnableNav);
    const bool focused = ImGui::IsItemFocused();
    const bool hovered = ImGui::IsItemHovered();
    if (outFocused) *outFocused = focused;
    auto* draw = ImGui::GetWindowDrawList();
    const ImU32 fill = selected ? IM_COL32(36, 84, 146, 165)
        : (hovered || focused ? IM_COL32(30, 62, 108, 145) : IM_COL32(16, 24, 40, 210));
    const ImU32 border = focused ? IM_COL32(144, 206, 255, 255)
        : (selected ? IM_COL32(114, 176, 248, 225)
        : (hovered ? IM_COL32(112, 168, 236, 165) : IM_COL32(90, 122, 168, 68)));
    draw->AddRectFilled(p, {p.x + width, p.y + height}, fill, 12.f);
    draw->AddRect(p, {p.x + width, p.y + height}, border, 12.f, 0, (focused || selected) ? 2.0f : 1.0f);
    if (selected)
        draw->AddRectFilled({p.x + 4.f, p.y + 9.f}, {p.x + 7.5f, p.y + height - 9.f}, IM_COL32(132, 198, 255, 255), 2.f);

    const float padX = f * 0.95f;
    float textX = p.x + padX + (selected ? f * 0.25f : 0.f);
    const auto sprite = ResolveGameIcon(iconRect);
    if (sprite.Valid()) {
        const float iconSize = std::max(f * 1.05f, 20.f);
        const ImVec2 b0(textX, p.y + (height - iconSize) * 0.5f);
        const ImVec2 b1(b0.x + iconSize, b0.y + iconSize);
        DrawGameIconInBox(draw, sprite, b0, b1, true);
        textX = b1.x + f * 0.55f;
    }

    const float valueW = (value && *value) ? ImGui::CalcTextSize(value).x : 0.f;
    const float rightLimit = p.x + width - padX - (valueW > 0.f ? valueW + f * 0.7f : 0.f);
    const ImU32 keyCol = selected || focused ? IM_COL32(252, 254, 255, 255) : IM_COL32(230, 238, 248, 240);
    draw->PushClipRect({textX, p.y}, {std::max(textX + 4.f, rightLimit), p.y + height}, true);
    draw->AddText({textX, p.y + (height - f) * 0.5f}, keyCol, key);
    draw->PopClipRect();
    if (value && *value) {
        const ImU32 valCol = valueAccent ? IM_COL32(112, 228, 168, 255)
            : (selected || focused ? IM_COL32(198, 226, 255, 255) : IM_COL32(158, 180, 210, 220));
        draw->AddText({p.x + width - padX - valueW, p.y + (height - f) * 0.5f}, valCol, value);
    }
    return pressed;
}

inline bool ProgressIconRow(const char* id, const char* label, const GameIconRect& iconRect,
                            bool collected, const char* badge, float progressFraction = -1.f) {
    const float f = ImGui::GetFontSize();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = std::max(f * 2.45f, 44.f);
    const auto p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {width, height}, ImGuiButtonFlags_EnableNav);
    const bool focused = ImGui::IsItemFocused();
    const bool hovered = ImGui::IsItemHovered();
    auto* draw = ImGui::GetWindowDrawList();

    const ImU32 fill = collected ? IM_COL32(30, 74, 130, 175)
        : (hovered || focused ? IM_COL32(28, 56, 98, 155) : IM_COL32(16, 25, 42, 215));
    const ImU32 border = focused ? IM_COL32(148, 208, 255, 255)
        : (collected ? IM_COL32(104, 186, 244, 195) : IM_COL32(84, 114, 158, 72));
    draw->AddRectFilled(p, {p.x + width, p.y + height}, fill, 12.f);
    draw->AddRect(p, {p.x + width, p.y + height}, border, 12.f, 0, (focused || collected) ? 1.8f : 1.0f);

    const float padX = f * 0.95f;
    float textX = p.x + padX;
    const auto sprite = ResolveGameIcon(iconRect);
    if (sprite.Valid()) {
        const float boxH = std::max(f * 1.20f, 22.f);
        const float boxW = iconRect.IsSongSheet ? std::max(boxH * 1.65f, 36.f) : boxH;
        const ImVec2 b0(p.x + padX, p.y + (height - boxH) * 0.5f);
        const ImVec2 b1(b0.x + boxW, b0.y + boxH);
        DrawGameIconInBox(draw, sprite, b0, b1, collected);
        textX = b1.x + f * 0.65f;
    }

    const bool hasBar = progressFraction >= 0.f;
    const float barW = hasBar ? std::clamp(width * 0.22f, 74.f, 150.f) : 0.f;
    const float barH = std::max(5.f, f * 0.30f);
    const float badgeW = (badge && *badge) ? ImGui::CalcTextSize(badge).x : 0.f;
    const float rightClusterW = (hasBar ? barW + f * 0.75f : 0.f) + badgeW;
    const float textLimit = p.x + width - padX - (rightClusterW > 0.f ? rightClusterW + f * 0.75f : 0.f);

    const ImU32 textCol = collected || focused ? IM_COL32(252, 254, 255, 255) : IM_COL32(190, 204, 224, 205);
    draw->PushClipRect({textX, p.y}, {std::max(textX + 4.f, textLimit), p.y + height}, true);
    draw->AddText({textX, p.y + (height - f) * 0.5f}, textCol, label);
    draw->PopClipRect();

    float cursorRight = p.x + width - padX;
    if (hasBar) {
        const float ratio = std::clamp(progressFraction, 0.f, 1.f);
        const float bx0 = cursorRight - barW;
        const float by0 = p.y + (height - barH) * 0.5f;
        draw->AddRectFilled({bx0, by0}, {cursorRight, by0 + barH}, IM_COL32(255, 255, 255, 34), barH * 0.5f);
        if (ratio > 0.f) {
            const ImU32 barCol = collected ? IM_COL32(112, 228, 168, 255) : IM_COL32(118, 188, 255, 255);
            draw->AddRectFilled({bx0, by0}, {bx0 + std::max(barH, barW * ratio), by0 + barH}, barCol, barH * 0.5f);
        }
        cursorRight = bx0 - f * 0.75f;
    }
    if (badge && *badge) {
        const ImU32 badgeCol = collected ? IM_COL32(112, 228, 168, 255) : IM_COL32(158, 178, 206, 205);
        draw->AddText({cursorRight - badgeW, p.y + (height - f) * 0.5f}, badgeCol, badge);
    }
    return pressed;
}

inline void DrawProgressSectionByIndex(int section) {
    SaveEditorSnapshot snap;
    {
        std::lock_guard lock(SaveEditor.Mutex);
        snap = SaveEditor.Snapshot;
    }
    if (!snap.Ready) {
        ImGui::TextWrapped("Load a save file in gameplay to view your live completion checklist.");
        return;
    }
    const auto summary = ComputeSaveProgress(snap);
    static bool onlyMissing = false;

    auto drawHeaderBar = [&](int have, int total, const char* unit) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%d / %d %s", have, total, unit);
        ImGui::ProgressBar(total > 0 ? float(have) / float(total) : 0.f,
                           ImVec2(-1, ImGui::GetFontSize() * 1.55f), buf);
        ImGui::Spacing();
        Toggle("Show only missing", &onlyMissing);
        ImGui::Spacing();
    };

    switch (section) {
        case 0: {
            char overlay[64];
            std::snprintf(overlay, sizeof(overlay), "%d%% complete (%d / %d)", summary.Percent, summary.Collected, summary.Total);
            ImGui::ProgressBar(summary.Total > 0 ? float(summary.Collected) / float(summary.Total) : 0.f,
                               ImVec2(-1, ImGui::GetFontSize() * 1.7f), overlay);
            ImGui::Spacing();
            for (int i = 0; i < int(summary.Categories.size()); ++i) {
                const auto& cat = summary.Categories[size_t(i)];
                char badge[32];
                std::snprintf(badge, sizeof(badge), "%d / %d", cat.Collected, cat.Total);
                char id[64];
                std::snprintf(id, sizeof(id), "##ProgCat_%s", cat.Name);
                const float ratio = cat.Total > 0 ? float(cat.Collected) / float(cat.Total) : 0.f;
                ProgressIconRow(id, cat.Name, ProgressCategoryIconRect(i),
                                cat.Collected >= cat.Total && cat.Total > 0, badge, ratio);
            }
            break;
        }
        case 1: {
            SectionHeading("SPIRITUAL STONES", true);
            for (const auto& item : SaveSpiritualStones) {
                const bool owned = (snap.QuestItems & (1u << item.Bit)) != 0;
                char id[64]; std::snprintf(id, sizeof(id), "##PS_%s", item.Name);
                ProgressIconRow(id, item.Name, GameItemIconRect(QuestBitToIconItemId(item.Bit)),
                                owned, owned ? "COLLECTED" : "MISSING");
            }
            SectionHeading("MEDALLIONS");
            for (const auto& item : SaveMedallions) {
                const bool owned = (snap.QuestItems & (1u << item.Bit)) != 0;
                char id[64]; std::snprintf(id, sizeof(id), "##PM_%s", item.Name);
                ProgressIconRow(id, item.Name, GameItemIconRect(QuestBitToIconItemId(item.Bit)),
                                owned, owned ? "COLLECTED" : "MISSING");
            }
            break;
        }
        case 2: {
            int have = 0;
            for (const auto& item : SaveSongs)
                if (snap.QuestItems & (1u << item.Bit)) ++have;
            drawHeaderBar(have, int(SaveSongs.size()), "collected");
            for (const auto& item : SaveSongs) {
                const bool owned = (snap.QuestItems & (1u << item.Bit)) != 0;
                if (onlyMissing && owned) continue;
                char id[96]; std::snprintf(id, sizeof(id), "##Prog_Song_%u", unsigned(item.Bit));
                ProgressIconRow(id, item.Name, GameSongIconRect(item.Bit),
                                owned, owned ? "COLLECTED" : "MISSING");
            }
            break;
        }
        case 3: {
            int have = 0;
            for (const auto& spec : SaveInventorySpecs)
                if (snap.Items[spec.Slot] != 0xFF) ++have;
            drawHeaderBar(have, int(SaveInventorySpecs.size()), "items");
            for (const auto& spec : SaveInventorySpecs) {
                const uint8_t cur = snap.Items[spec.Slot];
                const bool owned = cur != 0xFF;
                if (onlyMissing && owned) continue;
                const uint8_t iconItem = owned ? cur : (spec.AltItem != 0xFF ? spec.AltItem : spec.DefaultItem);
                char id[64]; std::snprintf(id, sizeof(id), "##PInv_%u", unsigned(spec.Slot));
                ProgressIconRow(id, spec.Name, GameItemIconRect(iconItem),
                                owned, owned ? "COLLECTED" : "MISSING");
            }
            break;
        }
        case 4: {
            int have = 0;
            for (const auto& item : SaveEquipmentBits)
                if (snap.Equipment & (1u << item.Bit)) ++have;
            drawHeaderBar(have, int(SaveEquipmentBits.size()), "collected");
            for (const auto& item : SaveEquipmentBits) {
                const bool owned = (snap.Equipment & (1u << item.Bit)) != 0;
                if (onlyMissing && owned) continue;
                char id[96]; std::snprintf(id, sizeof(id), "##Prog_Eq_%u", unsigned(item.Bit));
                ProgressIconRow(id, item.Name, GameItemIconRect(EquipmentBitToIconItemId(item.Bit)),
                                owned, owned ? "COLLECTED" : "MISSING");
            }
            break;
        }
        case 5: {
            char sk[64], ht[64], hp[64];
            std::snprintf(ht, sizeof(ht), "%d / 20", snap.MaxHearts());
            std::snprintf(hp, sizeof(hp), "%d / 4", snap.HeartPieces());
            std::snprintf(sk, sizeof(sk), "%d / 100", int(snap.Skulltulas));
            ProgressIconRow("##PCol_Hearts", "Heart Containers", GameItemIconRect(0x72),
                            snap.MaxHearts() >= 20, ht, float(snap.MaxHearts()) / 20.f);
            ProgressIconRow("##PCol_Pieces", "Pieces of Heart (next container)", GameItemIconRect(0x73),
                            snap.HeartPieces() > 0, hp, float(snap.HeartPieces()) / 4.f);
            ProgressIconRow("##PCol_Skulls", "Gold Skulltulas", GameItemIconRect(0x71),
                            snap.Skulltulas >= 100, sk, float(std::clamp(int(snap.Skulltulas), 0, 100)) / 100.f);
            const bool agony = (snap.QuestItems & (1u << 21)) != 0;
            const bool card = (snap.QuestItems & (1u << 22)) != 0;
            const bool dd = snap.DoubleDefense != 0;
            ProgressIconRow("##PCol_Agony", "Shard of Agony", GameItemIconRect(0x6F),
                            agony, agony ? "COLLECTED" : "MISSING");
            ProgressIconRow("##PCol_Gerudo", "Gerudo's Card", GameItemIconRect(0x70),
                            card, card ? "COLLECTED" : "MISSING");
            ProgressIconRow("##PCol_DD", "Double Defense", GameItemIconRect(0x72),
                            dd, dd ? "ACTIVE" : "MISSING");
            break;
        }
    }
}

inline void DrawProgressChecklist() {
    DrawProgressSectionByIndex(0);
}

} // namespace RetunedFrontend
