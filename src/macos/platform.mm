// tenfold on macOS: the trackpad through MultitouchSupport, sound through
// CoreAudio, the Open and Save panels through AppKit.

#include "platform.h"

#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <memory>

#include "coreaudio.h"
#include "coremidi.h"
#include "filepicker.h"
#include "microphone.h"
#include "trackpad.h"

namespace tf {

bool microphoneDenied() {
    const AVAuthorizationStatus status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
    return status == AVAuthorizationStatusDenied || status == AVAuthorizationStatusRestricted;
}

void askForMicrophone(std::function<void(bool)> onResult) {
    if ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] == AVAuthorizationStatusNotDetermined) {
        auto cb = onResult ? std::make_shared<std::function<void(bool)>>(std::move(onResult)) : nullptr;
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                                 completionHandler:^(BOOL granted) {
                                     if (cb && *cb)
                                         (*cb)(granted == YES);
                                 }];
    }
}

namespace {

UTType *songType() { return [UTType typeWithFilenameExtension:@"tenfold"]; }

}

void MacFilePicker::openFile(const QString &title, std::function<void(const QString &)> done) {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.message = title.toNSString();
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    if (UTType *type = songType())
        panel.allowedContentTypes = @[ type ];
    auto answer = std::make_shared<std::function<void(const QString &)>>(std::move(done));
    [panel beginWithCompletionHandler:^(NSModalResponse response) {
        (*answer)(response == NSModalResponseOK && panel.URL ? QString::fromNSString(panel.URL.path) : QString());
    }];
}

void MacFilePicker::openSound(const QString &title, std::function<void(const QString &)> done) {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.message = title.toNSString();
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    panel.allowedContentTypes = @[ UTTypeAudio, UTTypeAudiovisualContent ];
    auto answer = std::make_shared<std::function<void(const QString &)>>(std::move(done));
    [panel beginWithCompletionHandler:^(NSModalResponse response) {
        (*answer)(response == NSModalResponseOK && panel.URL ? QString::fromNSString(panel.URL.path) : QString());
    }];
}

void MacFilePicker::saveFile(const QString &title, const QString &name, const QString &folder,
                             std::function<void(const QString &)> done) {
    NSSavePanel *panel = [NSSavePanel savePanel];
    panel.message = title.toNSString();
    panel.nameFieldStringValue = name.toNSString();
    if (!folder.isEmpty())
        panel.directoryURL = [NSURL fileURLWithPath:folder.toNSString() isDirectory:YES];
    if (UTType *type = songType())
        panel.allowedContentTypes = @[ type ];
    auto answer = std::make_shared<std::function<void(const QString &)>>(std::move(done));
    [panel beginWithCompletionHandler:^(NSModalResponse response) {
        (*answer)(response == NSModalResponseOK && panel.URL ? QString::fromNSString(panel.URL.path) : QString());
    }];
}

void MacFilePicker::pickFolder(const QString &title, const QString &folder, std::function<void(const QString &)> done) {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.message = title.toNSString();
    panel.canChooseFiles = NO;
    panel.canChooseDirectories = YES;
    panel.canCreateDirectories = YES;
    panel.allowsMultipleSelection = NO;
    panel.prompt = @"Choose";
    if (!folder.isEmpty())
        panel.directoryURL = [NSURL fileURLWithPath:folder.toNSString() isDirectory:YES];
    auto answer = std::make_shared<std::function<void(const QString &)>>(std::move(done));
    [panel beginWithCompletionHandler:^(NSModalResponse response) {
        (*answer)(response == NSModalResponseOK && panel.URL ? QString::fromNSString(panel.URL.path) : QString());
    }];
}

namespace platform {

std::unique_ptr<Pad> openPad(FrameSink *sink) { return std::make_unique<Trackpad>(sink); }

std::unique_ptr<Audio> openAudio(Studio *studio) { return std::make_unique<CoreAudioOut>(studio); }

std::unique_ptr<MidiIO> openMidi() { return std::make_unique<CoreMidiIO>(); }

std::unique_ptr<FilePicker> filePicker(std::function<void(const QString &)>) {
    return std::make_unique<MacFilePicker>();
}

bool canInstallPadRule() { return false; }

bool installPadRule(std::string *error) {
    if (error)
        *error = "Not needed on macOS.";
    return false;
}

bool needsAccessibilityPermission() { return !AXIsProcessTrusted(); }

void openAccessibilitySettings() {
    // Also register tenfold in Accessibility's list with a prompt, and open
    // the exact System Settings pane so the user can toggle it in one click.
    NSDictionary *opts = @{(__bridge NSString *)kAXTrustedCheckOptionPrompt : @YES};
    AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)opts);
    NSURL *url = [NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"];
    if (url)
        [[NSWorkspace sharedWorkspace] openURL:url];
}

int runSystemCommand(int, char **) { return -1; }

int measureLatency(bool json) { return reportCoreAudioLatency(json); }

}

}
