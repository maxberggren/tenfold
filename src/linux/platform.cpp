// tenfold on Linux: the trackpad through evdev (and pkexec when it isn't
// readable as this user), sound through PipeWire, file dialogs through
// xdg-desktop-portal, live MIDI through ALSA sequencer.

#include "platform.h"

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

#include "alsamidi.h"
#include "helper.h"
#include "pipewire.h"
#include "portalfilepicker.h"
#include "touchpads.h"
#include "touchsource.h"

namespace tf::platform {

namespace {

bool programOnPath(const char *program) {
    const char *path = std::getenv("PATH");
    const std::string dirs = path ? path : "/usr/bin:/bin";
    size_t start = 0;
    while (start <= dirs.size()) {
        const size_t end = std::min(dirs.find(':', start), dirs.size());
        const std::string dir = dirs.substr(start, end - start);
        if (!dir.empty() && access((dir + "/" + program).c_str(), X_OK) == 0)
            return true;
        start = end + 1;
    }
    return false;
}

}

std::unique_ptr<Pad> openPad(FrameSink *sink) {
    const auto pads = Device::findTouchpads();
    return std::make_unique<TouchSource>(sink, pads.isEmpty() ? std::string() : pads.first().path.toStdString());
}

std::unique_ptr<Audio> openAudio(Studio *studio) { return std::make_unique<PipeWireAudio>(studio); }

std::unique_ptr<MidiIO> openMidi() { return std::make_unique<AlsaMidi>(); }

std::unique_ptr<FilePicker> filePicker(std::function<void(const QString &)> onError) {
    auto picker = std::make_unique<PortalFilePicker>();
    picker->onError = std::move(onError);
    return picker;
}

bool canInstallPadRule() {
    if (!programOnPath("pkexec"))
        return false;
    const auto pads = Device::findTouchpads();
    for (const auto &p : pads)
        if (access(p.path.toStdString().c_str(), R_OK) != 0)
            return true;
    return false;
}

bool installPadRule(std::string *error) {
    if (!programOnPath("pkexec")) {
        if (error)
            *error = "pkexec (polkit) isn't installed.";
        return false;
    }
    char self[4096] = {};
    const ssize_t len = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (len <= 0) {
        if (error)
            *error = "Cannot find my own binary.";
        return false;
    }
    const pid_t pid = fork();
    if (pid < 0) {
        if (error)
            *error = std::strerror(errno);
        return false;
    }
    if (pid == 0) {
        execlp("pkexec", "pkexec", self, "install-udev-rule", (char *)nullptr);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid) {
        if (error)
            *error = "Failed waiting for pkexec.";
        return false;
    }
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (code == 0)
        return true;
    if (error) {
        if (code == 126)
            *error = "The password prompt was closed.";
        else if (code == 127)
            *error = "Not allowed, or no polkit agent is running.";
        else
            *error = "Could not install the udev rule.";
    }
    return false;
}

bool needsAccessibilityPermission() { return false; }

void openAccessibilitySettings() {}

int runSystemCommand(int argc, char **argv) {
    // `tenfold helper /dev/input/eventN` runs as root under pkexec: no GUI,
    // no Qt, no environment.
    if (argc == 3 && std::strcmp(argv[1], "helper") == 0)
        return runHelper(argv[2]);
    if (argc == 2 && std::strcmp(argv[1], "install-udev-rule") == 0)
        return installUdevRule();
    if (argc == 2 && std::strcmp(argv[1], "output") == 0)
        return describePipeWireOutput();
    return -1;
}

int measureLatency(bool json) { return measurePipeWireLatency(json); }

}
