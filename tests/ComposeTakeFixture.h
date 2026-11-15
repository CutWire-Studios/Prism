#pragma once

#include "app/recording/AudioStemWriter.h"
#include "app/recording/VideoEncoder.h"
#include "app/take/JsonlLog.h"
#include "app/take/TakeEvents.h"
#include "app/take/TakeStore.h"

#include <QDir>
#include <QImage>
#include <QPainter>

#include <cmath>
#include <functional>

namespace ComposeFixture {

constexpr int kWidth = 320;
constexpr int kHeight = 180;
constexpr int kFps = 30;
constexpr int kFrames = 90;

inline CursorEvent cursorEvent(qint64 ms, CursorEvent::Kind kind, double x, double y, int button = 0)
{
    CursorEvent e;
    e.tNs = ms * 1'000'000;
    e.kind = kind;
    e.x = x;
    e.y = y;
    e.px = int(x * kWidth);
    e.py = int(y * kHeight);
    e.button = button;
    return e;
}

/// A 3 s take: a moving-block screen video and a cursor that clicks at (0.75, 0.25) at 1 s.
inline bool writeTake(const QString &dir)
{
    VideoEncoder encoder;
    VideoEncoder::Config config;
    config.outputPath = QDir(dir).filePath(QStringLiteral("screen.mkv"));
    config.width = kWidth;
    config.height = kHeight;
    config.fps = kFps;
    config.encoder = QStringLiteral("software");
    if (!encoder.open(config))
        return false;
    for (int i = 0; i < kFrames; ++i) {
        QImage img(kWidth, kHeight, QImage::Format_RGB888);
        img.fill(QColor(30 + (i * 2) % 60, 60, 120));
        QPainter p(&img);
        p.fillRect(QRect(10 + i * 3, 20 + (i % 30), 60, 40), QColor(230, 200, 40));
        p.fillRect(QRect(220, 100, 80, 50), QColor(200, 60, 60));
        p.end();
        if (!encoder.submitFrame(img, i))
            return false;
    }
    if (encoder.close() != kFrames)
        return false;

    const QList<CursorEvent> events = {
        cursorEvent(0, CursorEvent::Move, 0.2, 0.2),
        cursorEvent(900, CursorEvent::Move, 0.75, 0.25),
        cursorEvent(1000, CursorEvent::Down, 0.75, 0.25, 1),
        cursorEvent(1100, CursorEvent::Up, 0.75, 0.25, 1),
        cursorEvent(2000, CursorEvent::Move, 0.3, 0.7),
        cursorEvent(3000, CursorEvent::Move, 0.3, 0.7),
    };
    JsonlWriter log;
    if (!log.open(QDir(dir).filePath(QStringLiteral("cursor.jsonl"))))
        return false;
    for (const CursorEvent &e : events)
        log.append(e.toJson());
    log.close();

    TakeManifest manifest;
    TakeStream screen;
    screen.id = QStringLiteral("screen");
    screen.role = TakeStream::Screen;
    screen.file = QStringLiteral("screen.mkv");
    screen.codec = QStringLiteral("h264");
    screen.w = kWidth;
    screen.h = kHeight;
    screen.fps = kFps;
    screen.durationNs = qint64(kFrames) * 1'000'000'000 / kFps;
    TakeStream cursor;
    cursor.id = QStringLiteral("cursor");
    cursor.role = TakeStream::Cursor;
    cursor.file = QStringLiteral("cursor.jsonl");
    manifest.streams << screen << cursor;
    return TakeStore::writeManifest(dir, manifest);
}


/// One synthetic audio stem: `signal(t)` for t seconds from the stem's own start, written as stereo.
struct StemSpec {
    QString id;
    TakeStream::Role role = TakeStream::Mic;
    qint64 t0Ns = 0;
    double seconds = 3.0;
    std::function<float(double)> signal;
};

inline std::function<float(double)> sine(double hz, double amp)
{
    return [hz, amp](double t) { return float(amp * std::sin(2.0 * M_PI * hz * t)); };
}

inline bool writeStem(const QString &dir, const StemSpec &spec)
{
    AudioStemWriter writer;
    if (!writer.open(QDir(dir).filePath(spec.id + QStringLiteral(".flac")), spec.t0Ns))
        return false;
    const int rate = 44100;
    const qint64 frames = qint64(spec.seconds * rate);
    QByteArray pcm;
    for (qint64 start = 0; start < frames; start += 4096) {
        const int n = int(std::min<qint64>(4096, frames - start));
        pcm.resize(n * 2 * int(sizeof(float)));
        auto *out = reinterpret_cast<float *>(pcm.data());
        for (int i = 0; i < n; ++i) {
            out[i * 2] = out[i * 2 + 1] = spec.signal(double(start + i) / rate);
        }
        writer.write(pcm);
    }
    writer.close();
    return true;
}

/// writeTake() plus a keys log, an extra source stream with a layout entry, and the given audio
/// stems (a 440 Hz mic and an 880 Hz system stem by default).
inline bool writeFullTake(const QString &dir, QList<StemSpec> stems = {})
{
    if (!writeTake(dir))
        return false;
    if (stems.isEmpty()) {
        stems << StemSpec{QStringLiteral("mic"), TakeStream::Mic, 0, 3.0, sine(440, 0.5)}
              << StemSpec{QStringLiteral("system"), TakeStream::System, 0, 3.0, sine(880, 0.5)};
    }
    auto manifest = TakeStore::load(dir);
    if (!manifest)
        return false;

    VideoEncoder encoder;
    VideoEncoder::Config config;
    config.outputPath = QDir(dir).filePath(QStringLiteral("src_cam.mkv"));
    config.width = 160;
    config.height = 90;
    config.fps = kFps;
    config.encoder = QStringLiteral("software");
    if (!encoder.open(config))
        return false;
    for (int i = 0; i < kFrames; ++i) {
        QImage img(160, 90, QImage::Format_RGB888);
        img.fill(QColor(40 + i, 180, 90));
        if (!encoder.submitFrame(img, i))
            return false;
    }
    if (encoder.close() != kFrames)
        return false;
    TakeStream cam;
    cam.id = QStringLiteral("cam");
    cam.role = TakeStream::Source;
    cam.label = QStringLiteral("Camera");
    cam.file = QStringLiteral("src_cam.mkv");
    cam.codec = QStringLiteral("h264");
    cam.w = 160;
    cam.h = 90;
    cam.fps = kFps;
    cam.durationNs = qint64(kFrames) * 1'000'000'000 / kFps;
    manifest->streams << cam;
    manifest->layout << QVariantMap{{QStringLiteral("streamId"), QStringLiteral("cam")},
                                    {QStringLiteral("x"), 0.6}, {QStringLiteral("y"), 0.55},
                                    {QStringLiteral("w"), 0.3}, {QStringLiteral("h"), 0.4},
                                    {QStringLiteral("z"), 2}, {QStringLiteral("shape"), QStringLiteral("circle")}};

    JsonlWriter keys;
    if (!keys.open(QDir(dir).filePath(QStringLiteral("keys.jsonl"))))
        return false;
    for (const KeyEvent &e : {KeyEvent{500'000'000, true, Qt::Key_S, Qt::ControlModifier, QString()},
                              KeyEvent{600'000'000, false, Qt::Key_S, Qt::ControlModifier, QString()},
                              KeyEvent{1'000'000'000, true, Qt::Key_H, 0, QStringLiteral("h")},
                              KeyEvent{1'100'000'000, true, Qt::Key_I, 0, QStringLiteral("i")}})
        keys.append(e.toJson());
    keys.close();
    TakeStream keyStream;
    keyStream.id = QStringLiteral("keys");
    keyStream.role = TakeStream::Keys;
    keyStream.file = QStringLiteral("keys.jsonl");
    manifest->streams << keyStream;

    for (const StemSpec &spec : std::as_const(stems)) {
        if (!writeStem(dir, spec))
            return false;
        TakeStream s;
        s.id = spec.id;
        s.role = spec.role;
        s.file = spec.id + QStringLiteral(".flac");
        s.codec = QStringLiteral("flac");
        s.t0Ns = spec.t0Ns;
        s.durationNs = qint64(spec.seconds * 1e9);
        manifest->streams << s;
    }
    return TakeStore::writeManifest(dir, *manifest);
}

}
