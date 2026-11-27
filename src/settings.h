#pragma once

// User preferences persisted as readable JSON in ~/.config/tenfold/settings.json:
// audio devices & buffer size, trackpad selection & learned contact calibration,
// export defaults, visualizer preferences, Ableton Link, and MIDI I/O.

#include <QJsonObject>
#include <QString>

namespace tf {

struct AppSettings {
    // Audio: empty device id means the system default.
    QString audioOutput;
    QString audioInput;
    int audioBuffer = 128; // 64, 128, 256, or 512 frames

    // Trackpad: empty id means auto (built-in first).
    QString trackpad;
    float contactFingerSize = 0.0f;
    float contactPressureTypical = 0.0f;
    int contactLearned = 0;

    // Export defaults.
    QString exportFolder;
    // "date" ("yyyy-MM-dd HH.mm "), "song" (song title / "tenfold "), or "none" ("").
    QString exportPrefixStyle = QStringLiteral("date");

    // Visualizer defaults.
    int visualQuality = 1; // 0 draft, 1 normal, 2 fine, 3 full
    bool visualCrt = false;

    // Ableton Link.
    bool linkEnabled = false;
    bool linkStartStopSync = false;

    // Live MIDI I/O.
    bool midiOutEnabled = false;
    QString midiOutPort; // empty: virtual port "tenfold"
    bool midiOutMpe = true;
    bool midiInEnabled = false;
    QString midiInPort; // empty: virtual port "tenfold" (any connected sender)

    static int clampBuffer(int frames);
    static QString normalizePrefixStyle(const QString &style);
    static QString defaultPath();

    QJsonObject toJson() const;
    static AppSettings fromJson(const QJsonObject &obj);

    bool load(const QString &path = {});
    bool save(const QString &path = {}) const;
};

}
