// SPDX-License-Identifier: GPL-2.0-or-later
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

namespace {
constexpr NSUInteger kMaxRunBundleBytes = 16 * 1024 * 1024;
std::mutex TransferMutex;
bool TransferBusy = false;
bool HasEvent = false;
bool EventIsImport = false;
unsigned EventSlot = 0;
std::string EventBytes;
std::string TransferStatus;
NSURL* TempExportURL = nil;

UIViewController* TopViewController() {
    UIWindow* window = nil;
    for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:UIWindowScene.class]) continue;
        for (UIWindow* candidate in ((UIWindowScene*)scene).windows) {
            if (candidate.isKeyWindow) { window = candidate; break; }
        }
        if (window) break;
    }
    UIViewController* controller = window.rootViewController;
    while (controller.presentedViewController) controller = controller.presentedViewController;
    return controller;
}

void CleanupTempExport() {
    if (TempExportURL) {
        [NSFileManager.defaultManager removeItemAtURL:TempExportURL error:nil];
        TempExportURL = nil;
    }
}
}

@interface RetunedRunDocumentPicker : NSObject <UIDocumentPickerDelegate>
@property (nonatomic, assign) BOOL exporting;
@property (nonatomic, assign) unsigned slot;
@end

@implementation RetunedRunDocumentPicker
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)controller {
    std::lock_guard lock(TransferMutex);
    TransferBusy = false;
    HasEvent = true;
    EventIsImport = !self.exporting;
    EventSlot = self.slot;
    EventBytes.clear();
    TransferStatus = self.exporting ? "Export cancelled." : "Import cancelled.";
    CleanupTempExport();
}

- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    NSURL* url = urls.firstObject;
    if (self.exporting) {
        std::lock_guard lock(TransferMutex);
        TransferBusy = false;
        HasEvent = true;
        EventIsImport = false;
        EventSlot = self.slot;
        EventBytes.clear();
        TransferStatus = url ? "Run exported." : "Export cancelled.";
        CleanupTempExport();
        return;
    }
    std::string loaded;
    std::string message;
    if (url) {
        const BOOL scoped = [url startAccessingSecurityScopedResource];
        NSError* error = nil;
        NSData* data = [NSData dataWithContentsOfURL:url options:0 error:&error];
        if (scoped) [url stopAccessingSecurityScopedResource];
        if (!data || error) {
            message = "Could not read the selected run file.";
        } else if (data.length == 0 || data.length > kMaxRunBundleBytes) {
            message = "Run file is empty or exceeds the 16 MiB size limit.";
        } else {
            loaded.assign(static_cast<const char*>(data.bytes), data.length);
            message = "Importing run…";
        }
    } else {
        message = "Import cancelled.";
    }
    std::lock_guard lock(TransferMutex);
    TransferBusy = false;
    HasEvent = true;
    EventIsImport = true;
    EventSlot = self.slot;
    EventBytes = std::move(loaded);
    TransferStatus = std::move(message);
}
@end

static RetunedRunDocumentPicker* ActiveRunPicker = nil;

extern "C" void RetunedIOS_RandomizerPickImport(unsigned slot) {
    {
        std::lock_guard lock(TransferMutex);
        TransferBusy = true;
        HasEvent = false;
        EventBytes.clear();
        TransferStatus = "Choose a .retuned-run file in Files…";
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController* controller = TopViewController();
        if (!controller) {
            std::lock_guard lock(TransferMutex);
            TransferBusy = false;
            HasEvent = true;
            EventIsImport = true;
            TransferStatus = "Cannot open Files right now. Try again.";
            return;
        }
        ActiveRunPicker = [RetunedRunDocumentPicker new];
        ActiveRunPicker.exporting = NO;
        ActiveRunPicker.slot = slot;
        UIDocumentPickerViewController* picker =
            [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData, UTTypeItem] asCopy:YES];
        picker.delegate = ActiveRunPicker;
        picker.allowsMultipleSelection = NO;
        [controller presentViewController:picker animated:YES completion:nil];
    });
}

extern "C" void RetunedIOS_RandomizerPickExport(unsigned slot, const char* bytes, unsigned long length) {
    if (!bytes || length == 0 || length > kMaxRunBundleBytes) {
        std::lock_guard lock(TransferMutex);
        TransferBusy = false;
        HasEvent = true;
        EventIsImport = false;
        TransferStatus = "Run export data is invalid.";
        return;
    }
    NSData* payload = [NSData dataWithBytes:bytes length:length];
    {
        std::lock_guard lock(TransferMutex);
        TransferBusy = true;
        HasEvent = false;
        EventBytes.clear();
        TransferStatus = "Choose where to export the run in Files…";
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController* controller = TopViewController();
        if (!controller) {
            std::lock_guard lock(TransferMutex);
            TransferBusy = false;
            HasEvent = true;
            EventIsImport = false;
            TransferStatus = "Cannot open Files right now. Try again.";
            return;
        }
        CleanupTempExport();
        NSString* filename = [NSString stringWithFormat:@"randomizer-slot-%u.retuned-run", slot + 1];
        NSURL* tempURL = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:filename]];
        NSError* error = nil;
        if (![payload writeToURL:tempURL options:NSDataWritingAtomic error:&error]) {
            std::lock_guard lock(TransferMutex);
            TransferBusy = false;
            HasEvent = true;
            EventIsImport = false;
            TransferStatus = "Could not stage run file for export.";
            return;
        }
        TempExportURL = tempURL;
        ActiveRunPicker = [RetunedRunDocumentPicker new];
        ActiveRunPicker.exporting = YES;
        ActiveRunPicker.slot = slot;
        UIDocumentPickerViewController* picker =
            [[UIDocumentPickerViewController alloc] initForExportingURLs:@[tempURL] asCopy:YES];
        picker.delegate = ActiveRunPicker;
        [controller presentViewController:picker animated:YES completion:nil];
    });
}

extern "C" bool RetunedIOS_RandomizerPollTransfer(bool* isImport, unsigned* slot, char** outBytes,
                                                  unsigned long* outLength, char* statusBuffer,
                                                  unsigned long statusSize, bool* busy) {
    std::lock_guard lock(TransferMutex);
    if (busy) *busy = TransferBusy;
    if (statusBuffer && statusSize) {
        std::snprintf(statusBuffer, statusSize, "%s", TransferStatus.c_str());
    }
    if (!HasEvent) return false;
    HasEvent = false;
    if (isImport) *isImport = EventIsImport;
    if (slot) *slot = EventSlot;
    if (outBytes) *outBytes = nullptr;
    if (outLength) *outLength = 0;
    if (!EventBytes.empty() && outBytes && outLength) {
        char* copy = static_cast<char*>(std::malloc(EventBytes.size()));
        if (copy) {
            std::memcpy(copy, EventBytes.data(), EventBytes.size());
            *outBytes = copy;
            *outLength = EventBytes.size();
        }
    }
    EventBytes.clear();
    return true;
}

extern "C" void RetunedIOS_RandomizerFreeBuffer(char* buffer) {
    std::free(buffer);
}
