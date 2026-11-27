#pragma once

// Everything tenfold needs from the system it runs on, and nothing else: the
// trackpad read raw, the sound card, the desktop's file dialogs and the
// clock. The studio, the pages and the window only ever see these
// interfaces; each system implements them in a folder of its own (src/linux
// today, src/macos and src/windows when they come) and the project file
// compiles the one it is built on.
//
// A port is done when it implements everything below and `bin/test` passes
// on it: the tests never touch the platform, so they say nothing about it.

#include <QString>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "contacts.h"

namespace tf {

class FilePicker;
class FrameSink;
class Studio;

// A selectable hardware or virtual device (audio sink/source, trackpad, MIDI port).
struct DeviceInfo {
    std::string id;
    std::string name;
    bool isDefault = false;
};

// A short MIDI 1.0 channel or system-realtime message.
struct MidiMessage {
    uint8_t data[3] = {};
    uint8_t len = 0;
    double t = 0; // monotonicSeconds() when received, or 0 for immediate send
};

// Seconds on the system's monotonic clock. The audio engine runs on it and
// the trackpad stamps every touch with it, so loop timing comes from when
// each finger really landed. (On Linux this is CLOCK_MONOTONIC, the clock the
// kernel stamps input events with.)
inline double monotonicSeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The trackpad as an instrument: every finger with its size, pressure and
// angle, timestamped on monotonicSeconds(), delivered to the sink from a
// thread of the pad's own (never through the GUI). Taking it (grab) stops it
// from moving the pointer until it's given back.
class Pad {
public:
    enum Status { Idle, Starting, Ready, Grabbed, Failed };

    virtual ~Pad() = default;

    // A trackpad was found at all.
    virtual bool found() const = 0;
    // Starting will ask the person for their password (or the system's
    // equivalent permission dialog) before frames arrive.
    virtual bool needsPermission() const = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
    virtual void grab(bool on) = 0;

    virtual Status status() const = 0;
    // Why it failed, said to the player as is.
    virtual std::string error() const = 0;
    virtual std::string name() const = 0;
    // Width over height, for drawing the pad the shape it is.
    virtual float aspect() const = 0;

    // Multi-trackpad selection, hot-plug rescan, and learned contact calibration.
    virtual std::vector<DeviceInfo> listDevices() const { return {}; }
    virtual std::string deviceId() const { return {}; }
    virtual bool selectDevice(const std::string &id) {
        (void)id;
        return false;
    }
    virtual bool rescan() { return false; }
    virtual Contacts::Calibration calibration() const { return {}; }
    virtual void setCalibration(const Contacts::Calibration &c) { (void)c; }
};

// The sound card: renders the studio on the system's real-time audio thread
// at the smallest buffer it allows, and feeds the default microphone to the
// studio for the Vocal page.
class Audio {
public:
    virtual ~Audio() = default;

    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual bool running() const = 0;
    // Why there is no sound, or "".
    virtual std::string error() const = 0;
    // Why there is no microphone, or "".
    virtual std::string inputError() const = 0;
    // Frames per render and the sample rate the system settled on.
    virtual int quantum() const = 0;
    virtual int rate() const = 0;

    // Device enumeration and live reconfiguration (output, input, buffer frames).
    virtual std::vector<DeviceInfo> listOutputs() const { return {}; }
    virtual std::vector<DeviceInfo> listInputs() const { return {}; }
    virtual bool configure(const std::string &outputId, const std::string &inputId, int bufferFrames) {
        (void)outputId, (void)inputId, (void)bufferFrames;
        return false;
    }
    virtual std::string outputDevice() const { return {}; }
    virtual std::string inputDevice() const { return {}; }
    virtual int targetQuantum() const { return 128; }
};

// Live MIDI I/O: virtual port ("tenfold") plus optional direct connection to
// hardware or software MIDI ports. Implemented per OS (ALSA seq on Linux,
// CoreMIDI on macOS).
class MidiIO {
public:
    virtual ~MidiIO() = default;

    virtual std::vector<DeviceInfo> listOutputs() const = 0;
    virtual std::vector<DeviceInfo> listInputs() const = 0;
    virtual bool openOutput(const std::string &portId) = 0;
    virtual void closeOutput() = 0;
    virtual bool outputOpen() const = 0;
    virtual bool openInput(const std::string &portId, std::function<void(const MidiMessage &)> onMessage) = 0;
    virtual void closeInput() = 0;
    virtual bool inputOpen() const = 0;
    virtual void send(const MidiMessage &msg) = 0;
    virtual std::string error() const { return {}; }
};

namespace platform {

// The built-in trackpad (or the first one found), feeding frames to sink.
std::unique_ptr<Pad> openPad(FrameSink *sink);

std::unique_ptr<Audio> openAudio(Studio *studio);

// Live MIDI ports (ALSA sequencer on Linux, CoreMIDI on macOS).
std::unique_ptr<MidiIO> openMidi();

// Linux: whether the udev rule can be installed through pkexec, and doing so
// so future runs need no password. macOS: returns false.
bool canInstallPadRule();
bool installPadRule(std::string *error = nullptr);

// macOS: whether Accessibility permission is missing (needed to hold back
// system 3/4-finger swipe gestures), and deep-linking to System Settings.
bool needsAccessibilityPermission();
void openAccessibilitySettings();

// The desktop's own Open and Save dialogs. onError is told when no dialog
// can be shown, since to the player that would look like a key that does
// nothing.
std::unique_ptr<FilePicker> filePicker(std::function<void(const QString &)> onError);

// Commands only this system has, run before any of Qt starts (the Linux
// trackpad helper runs as root this way). Returns the exit code, or -1 when
// argv isn't one of them.
int runSystemCommand(int argc, char **argv);

// `tenfold latency`: what the system's audio path costs, measured, as
// text or JSON. Returns the exit code.
int measureLatency(bool json);

}

}
