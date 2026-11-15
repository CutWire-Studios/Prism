#pragma once

#include "app/recording/VideoEncoder.h"
#include "app/take/JsonlLog.h"
#include "app/take/TakeEvents.h"
#include "app/take/TakeStore.h"

#include <QDir>
#include <QImage>
#include <QPainter>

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

}
