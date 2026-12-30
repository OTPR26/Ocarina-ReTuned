// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "menu_binding.h"
#include <TargetConditionals.h>
#include <string>

#if defined(__APPLE__) && TARGET_OS_IOS && !TARGET_OS_TV
extern "C" {
void RetunedIOS_RandomizerPickImport(unsigned slot);
void RetunedIOS_RandomizerPickExport(unsigned slot, const char* bytes, unsigned long length);
bool RetunedIOS_RandomizerPollTransfer(bool* isImport, unsigned* slot, char** outBytes,
                                       unsigned long* outLength, char* statusBuffer, unsigned long statusSize,
                                       bool* busy);
void RetunedIOS_RandomizerFreeBuffer(char* buffer);
}

namespace RetunedRandomizer {
class AppleDocuments {
public:
    AppleDocuments(RetunedFrontend::RandomizerMenuState& menu, std::function<bool()> startup)
        : menu_(menu), startup_(std::move(startup)) {
        menu_.ChooseImport = [this](unsigned slot) {
            if (!menu_.CanCreate(slot, startup_())) return;
            menu_.TransferBusy = true;
            menu_.TransferStatus = "Choose a .retuned-run file in Files…";
            RetunedIOS_RandomizerPickImport(slot);
        };
        menu_.ChooseExport = [this](unsigned slot) {
            if (!menu_.CanStart(slot, startup_()) || !menu_.Export) return;
            try {
                const auto bundle = menu_.Export(slot);
                menu_.TransferBusy = true;
                menu_.TransferStatus = "Choose where to export the run in Files…";
                RetunedIOS_RandomizerPickExport(slot, bundle.data(), bundle.size());
            } catch (const std::exception& error) {
                menu_.TransferBusy = false;
                menu_.TransferStatus = error.what();
            }
        };
    }
    ~AppleDocuments() {
        menu_.ChooseImport = {};
        menu_.ChooseExport = {};
    }
    void Poll() {
        bool isImport = false, busy = false;
        unsigned slot = 0;
        char* bytes = nullptr;
        unsigned long length = 0;
        char status[512]{};
        if (!RetunedIOS_RandomizerPollTransfer(&isImport, &slot, &bytes, &length, status, sizeof(status), &busy)) {
            menu_.TransferBusy = busy;
            if (status[0]) menu_.TransferStatus = status;
            return;
        }
        menu_.TransferBusy = busy;
        if (status[0]) menu_.TransferStatus = status;
        if (isImport && bytes && length > 0) {
            std::string bundle(bytes, length);
            RetunedIOS_RandomizerFreeBuffer(bytes);
            if (menu_.Import && menu_.CanCreate(slot, startup_())) {
                menu_.Import(slot, bundle);
            }
        } else if (bytes) {
            RetunedIOS_RandomizerFreeBuffer(bytes);
        }
    }
private:
    RetunedFrontend::RandomizerMenuState& menu_;
    std::function<bool()> startup_;
};
}
#endif
