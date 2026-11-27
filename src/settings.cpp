#include "settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

namespace tf {

int AppSettings::clampBuffer(int frames) {
    static constexpr int kAllowed[] = {64, 128, 256, 512};
    int best = 128, bestDist = 1 << 30;
    for (int v : kAllowed) {
        const int d = std::abs(frames - v);
        if (d < bestDist) {
            bestDist = d;
            best = v;
        }
    }
    return best;
}

QString AppSettings::normalizePrefixStyle(const QString &style) {
    if (style == QLatin1String("song") || style == QLatin1String("none"))
        return style;
    return QStringLiteral("date");
}

QString AppSettings::defaultPath() {
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (cfg.isEmpty())
        return QDir::homePath() + QStringLiteral("/.config/tenfold/settings.json");
    return cfg + QStringLiteral("/tenfold/settings.json");
}

QJsonObject AppSettings::toJson() const {
    QJsonObject root;
    root[QStringLiteral("version")] = 1;

    QJsonObject audio;
    audio[QStringLiteral("output")] = audioOutput;
    audio[QStringLiteral("input")] = audioInput;
    audio[QStringLiteral("buffer")] = clampBuffer(audioBuffer);
    root[QStringLiteral("audio")] = audio;

    QJsonObject pad;
    pad[QStringLiteral("device")] = trackpad;
    if (contactLearned > 0 && contactFingerSize > 0.0f) {
        QJsonObject cal;
        cal[QStringLiteral("fingerSize")] = double(contactFingerSize);
        cal[QStringLiteral("pressureTypical")] = double(contactPressureTypical);
        cal[QStringLiteral("learned")] = contactLearned;
        pad[QStringLiteral("calibration")] = cal;
    }
    root[QStringLiteral("trackpad")] = pad;

    QJsonObject exp;
    exp[QStringLiteral("folder")] = exportFolder;
    exp[QStringLiteral("prefixStyle")] = normalizePrefixStyle(exportPrefixStyle);
    root[QStringLiteral("export")] = exp;

    QJsonObject vis;
    vis[QStringLiteral("quality")] = std::clamp(visualQuality, 0, 3);
    vis[QStringLiteral("crt")] = visualCrt;
    root[QStringLiteral("visual")] = vis;

    QJsonObject link;
    link[QStringLiteral("enabled")] = linkEnabled;
    link[QStringLiteral("startStopSync")] = linkStartStopSync;
    root[QStringLiteral("link")] = link;

    QJsonObject midi;
    midi[QStringLiteral("outEnabled")] = midiOutEnabled;
    midi[QStringLiteral("outPort")] = midiOutPort;
    midi[QStringLiteral("outMpe")] = midiOutMpe;
    midi[QStringLiteral("inEnabled")] = midiInEnabled;
    midi[QStringLiteral("inPort")] = midiInPort;
    root[QStringLiteral("midi")] = midi;

    return root;
}

AppSettings AppSettings::fromJson(const QJsonObject &obj) {
    AppSettings s;
    const QJsonObject audio = obj.value(QStringLiteral("audio")).toObject();
    s.audioOutput = audio.value(QStringLiteral("output")).toString();
    s.audioInput = audio.value(QStringLiteral("input")).toString();
    if (audio.contains(QStringLiteral("buffer")))
        s.audioBuffer = clampBuffer(audio.value(QStringLiteral("buffer")).toInt(128));

    const QJsonObject pad = obj.value(QStringLiteral("trackpad")).toObject();
    s.trackpad = pad.value(QStringLiteral("device")).toString();
    const QJsonObject cal = pad.value(QStringLiteral("calibration")).toObject();
    const double fs = cal.value(QStringLiteral("fingerSize")).toDouble(0);
    const double pt = cal.value(QStringLiteral("pressureTypical")).toDouble(0);
    const int learned = cal.value(QStringLiteral("learned")).toInt(0);
    if (std::isfinite(fs) && fs > 0 && learned > 0) {
        s.contactFingerSize = float(fs);
        s.contactLearned = std::clamp(learned, 0, 1000000);
    }
    if (std::isfinite(pt) && pt > 0)
        s.contactPressureTypical = float(pt);

    const QJsonObject exp = obj.value(QStringLiteral("export")).toObject();
    s.exportFolder = exp.value(QStringLiteral("folder")).toString();
    s.exportPrefixStyle = normalizePrefixStyle(exp.value(QStringLiteral("prefixStyle")).toString());

    const QJsonObject vis = obj.value(QStringLiteral("visual")).toObject();
    s.visualQuality = std::clamp(vis.value(QStringLiteral("quality")).toInt(1), 0, 3);
    s.visualCrt = vis.value(QStringLiteral("crt")).toBool(false);

    const QJsonObject link = obj.value(QStringLiteral("link")).toObject();
    s.linkEnabled = link.value(QStringLiteral("enabled")).toBool(false);
    s.linkStartStopSync = link.value(QStringLiteral("startStopSync")).toBool(false);

    const QJsonObject midi = obj.value(QStringLiteral("midi")).toObject();
    s.midiOutEnabled = midi.value(QStringLiteral("outEnabled")).toBool(false);
    s.midiOutPort = midi.value(QStringLiteral("outPort")).toString();
    s.midiOutMpe = midi.value(QStringLiteral("outMpe")).toBool(true);
    s.midiInEnabled = midi.value(QStringLiteral("inEnabled")).toBool(false);
    s.midiInPort = midi.value(QStringLiteral("inPort")).toString();

    return s;
}

bool AppSettings::load(const QString &path) {
    const QString file = path.isEmpty() ? defaultPath() : path;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    *this = fromJson(doc.object());
    return true;
}

bool AppSettings::save(const QString &path) const {
    const QString file = path.isEmpty() ? defaultPath() : path;
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    const QByteArray bytes = QJsonDocument(toJson()).toJson(QJsonDocument::Indented);
    if (f.write(bytes) != bytes.size())
        return false;
    return f.commit();
}

}
