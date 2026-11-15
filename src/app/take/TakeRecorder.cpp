#include "app/take/TakeRecorder.h"

#include "app/recording/AudioStemWriter.h"
#include "app/mainwindow/SourceFactory.h"
#include "app/take/EncodeWorker.h"
#include "app/take/TakeStore.h"
#include "core/graph/ClipGraph.h"
#include "core/media/AudioInputCapture.h"
#include "core/media/AudioLoopbackCapture.h"
#include "core/media/CameraEnumerator.h"
#include "core/platform/MacPermissions.h"
#include "core/sources/NdiSource.h"
#include "core/time/MonoClock.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlEngine>
#include <QSettings>
#include <QThread>
#include <QUuid>

#include <algorithm>

namespace {

constexpr qint64 kNsPerSecond = 1'000'000'000LL;
constexpr qint64 kSampleRetentionNs = 3 * kNsPerSecond;
constexpr int kClickJoinTimeoutMs = 250;
constexpr int kBytesPerAudioFrame = 2 * int(sizeof(float));
constexpr int kAudioRate = 44100;
const QString kScreenId = QStringLiteral("screen");

const char *stemId(TakeRecorder::Stem stem)
{
    return stem == TakeRecorder::Mic ? "mic" : "system";
}

void probeEntry(QVariantList &list, const QString &id, const QString &label, bool ok, const QString &hint,
                const QString &grantLabel = {})
{
    list.append(QVariantMap{{QStringLiteral("id"), id},
                            {QStringLiteral("label"), label},
                            {QStringLiteral("ok"), ok},
                            {QStringLiteral("hint"), hint},
                            {QStringLiteral("grantLabel"), grantLabel}});
}

QImage frameOf(MediaSource *media)
{
    const QSize size = media->frameSize();
    const uchar *data = media->frameData();
    if (!media->isReady() || size.isEmpty() || !data)
        return {};
    const QImage::Format format = media->hasAlpha() ? QImage::Format_RGBA8888 : QImage::Format_RGB888;
    return QImage(data, size.width(), size.height(), media->frameBytesPerLine(), format).copy();
}

QString toJsonText(const QJsonArray &array)
{
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

}

TakeRecorder::TakeRecorder(QObject *parent)
    : QObject(parent)
{
    m_countdownTimer.setInterval(1000);
    connect(&m_countdownTimer, &QTimer::timeout, this, &TakeRecorder::onCountdownTick);
    m_elapsedTimer.setInterval(200);
    connect(&m_elapsedTimer, &QTimer::timeout, this, &TakeRecorder::elapsedChanged);
    connect(&m_elapsedTimer, &QTimer::timeout, this, &TakeRecorder::updateDrops);
    m_diskTimer.setInterval(3000);
    connect(&m_diskTimer, &QTimer::timeout, this, &TakeRecorder::checkDiskSpace);
    connect(this, &TakeRecorder::configChanged, this, &TakeRecorder::refreshDiskSpace);
    connect(this, &TakeRecorder::sourcesChanged, this, &TakeRecorder::refreshDiskSpace);
    m_clickTimer.setSingleShot(true);
    m_clickTimer.setInterval(kClickJoinTimeoutMs);
    connect(&m_clickTimer, &QTimer::timeout, this, [this] { flushClicks(true, 0); });
    connect(&m_sourceTimer, &QTimer::timeout, this, &TakeRecorder::pullSources);
}

TakeRecorder::~TakeRecorder()
{
    if (m_state == Recording || m_state == Paused)
        finalize();
    else if (m_state == Arming)
        teardownCapture();
    if (m_state == Finalizing) {
        holdEncoding(false);
        for (VideoStream *stream : streams()) {
            if (stream->worker)
                stream->worker->wait();
        }
        checkFinalized();
    }
}

TakeRecorder *TakeRecorder::instance()
{
    static TakeRecorder *recorder = [] {
        auto *r = new TakeRecorder(QCoreApplication::instance());
        r->loadSettings();
        return r;
    }();
    return recorder;
}

TakeRecorder *TakeRecorder::create(QQmlEngine *, QJSEngine *)
{
    TakeRecorder *recorder = instance();
    QJSEngine::setObjectOwnership(recorder, QJSEngine::CppOwnership);
    return recorder;
}

void TakeRecorder::setBackends(ScreenCaptureBackend *backend, InputTelemetry *telemetry)
{
    if (m_state != Idle)
        return;
    delete m_backend;
    delete m_telemetry;
    m_backend = backend;
    m_telemetry = telemetry;
    if (m_backend) {
        m_backend->setParent(this);
        connect(m_backend, &ScreenCaptureBackend::stateChanged, this, &TakeRecorder::onBackendState);
        connect(m_backend, &ScreenCaptureBackend::frameReady, this, &TakeRecorder::onFrame);
        connect(m_backend, &ScreenCaptureBackend::cursorMeta, this, &TakeRecorder::onCursorMeta);
        connect(m_backend, &ScreenCaptureBackend::targetsChanged, this, &TakeRecorder::targetsChanged);
        connect(m_backend, &ScreenCaptureBackend::audioReady, this, [this](const QByteArray &pcm, qint64 endNs) {
            if (m_systemAudio && m_backend->providesSystemAudio())
                feedAudio(System, pcm, endNs);
        });
        connect(m_backend, &ScreenCaptureBackend::error, this, [this](const QString &message) {
            if (m_state == Arming)
                abort(message);
            else if (m_state == Recording || m_state == Paused) {
                emit errorOccurred(message);
                m_lastError = message;
                finalize();
            }
        });
    }
    if (m_telemetry) {
        m_telemetry->setParent(this);
        connect(m_telemetry, &InputTelemetry::cursorEvent, this, &TakeRecorder::onCursorEvent);
        connect(m_telemetry, &InputTelemetry::keyEvent, this, &TakeRecorder::onKeyEvent);
    }
}

void TakeRecorder::ensureBackends()
{
    if (!m_backend && !m_telemetry)
    {
        setBackends(createScreenCaptureBackend(this), createInputTelemetry(this));
        emit targetsChanged();
    }
}

qint64 TakeRecorder::elapsedMs() const
{
    if (m_state != Recording && m_state != Paused)
        return m_state == Finalizing ? m_endTimeline / 1'000'000 : 0;
    const qint64 now = m_pauseStartNs >= 0 ? m_pauseStartNs : prism::MonoClock::nowNs();
    return timelineOf(now) / 1'000'000;
}

void TakeRecorder::refreshProbes()
{
    ensureBackends();
    m_probes.clear();
    const ScreenCaptureBackend::Probe capture = m_backend->probe();
    probeEntry(m_probes, QStringLiteral("capture"), tr("Screen capture"), capture.ok, capture.hint);
    const InputTelemetry::Probe input = m_telemetry->probe();
    probeEntry(m_probes, QStringLiteral("input"), tr("Clicks and keystrokes"), input.ok, input.hint);
    for (const MacPermissions::Permission &p : MacPermissions::recordingPermissions())
        probeEntry(m_probes, p.id, p.label, p.granted, p.hint, p.granted ? QString() : p.grantLabel);
    m_captureAvailable = capture.ok;
    m_cursorMetadata = capture.supportsCursorMetadata;
    m_clicksAvailable = input.ok;
    emit probesChanged();
}

void TakeRecorder::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    if (state == Recording || state == Paused)
        m_elapsedTimer.start();
    else
        m_elapsedTimer.stop();
    emit stateChanged();
    emit elapsedChanged();
}

void TakeRecorder::start()
{
    if (m_state != Idle)
        return;
    ensureBackends();
    refreshProbes();
    m_lastError.clear();

    if (!m_captureAvailable) {
        abort(m_probes.first().toMap().value(QStringLiteral("hint")).toString());
        return;
    }
    if (const qint64 free = freeBytes(); free >= 0 && free < DiskSpace::kRecordFloorBytes) {
        abort(tr("Not enough free disk space to record: %1 available.").arg(DiskSpace::formatBytes(free)));
        return;
    }

    setState(Arming);
    m_latestFrame = {};
    emit previewFrameChanged(kScreenId);
    for (const auto &e : m_extras) {
        e->latest = {};
        emit previewFrameChanged(e->id);
    }
    m_samples.clear();
    m_shapeHash.clear();
    m_shapeImage = {};
    m_countdown = 0;

    CaptureTarget target;
    target.kind = CaptureTarget::Kind(m_targetKind);
    target.targetId = m_targetId;
    target.fps = m_fps;
    if (m_backend->hasTargetList() && m_targetId.isEmpty()) {
        abort(tr("Choose a display or window to record."));
        return;
    }
    m_backend->setSystemAudioEnabled(m_systemAudio);
    m_backend->start(target);
}

void TakeRecorder::abort(const QString &message)
{
    teardownCapture();
    m_lastError = message;
    setState(Idle);
    emit errorOccurred(message);
}

void TakeRecorder::teardownCapture()
{
    m_countdownTimer.stop();
    m_countdown = 0;
    emit countdownChanged();
    m_sourceTimer.stop();
    for (const auto &e : m_extras)
        e->media.reset();
    if (m_backend)
        m_backend->stop();
    if (m_telemetry)
        m_telemetry->stop();
    m_telemetryRunning = false;
    stopAudio();
    m_exclusion.end();
}

void TakeRecorder::onBackendState(ScreenCaptureBackend::State state)
{
    if (m_state != Arming || state != ScreenCaptureBackend::State::Running || m_countdownTimer.isActive())
        return;
    m_exclusion.begin(m_minimizeWhileRecording);
    m_countdown = std::max(0, m_countdownSeconds);
    emit countdownChanged();
    if (m_countdown == 0)
        beginRecording();
    else
        m_countdownTimer.start();
}

void TakeRecorder::onCountdownTick()
{
    if (m_state != Arming)
        return;
    --m_countdown;
    emit countdownChanged();
    if (m_countdown <= 0) {
        m_countdownTimer.stop();
        beginRecording();
    }
}

void TakeRecorder::beginRecording()
{
    const QString dir = m_takesDir.isEmpty() ? TakeStore::defaultTakesDir() : m_takesDir;
    m_takeDir = TakeStore::create(dir, m_takeName);
    if (m_takeDir.isEmpty()) {
        abort(tr("Could not create a folder for the take in %1.").arg(dir));
        return;
    }

    m_manifest = TakeManifest();
    m_manifest.createdUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    m_manifest.finalized = false;
    m_dropCounts.clear();
    emit dropsChanged();
    m_pauses.clear();
    m_pauseStartNs = -1;
    m_pendingClicks.clear();
    m_savedShapes.clear();
    m_screen = {};
    m_screen.meta.id = kScreenId;
    m_screen.meta.role = TakeStream::Screen;
    m_screen.meta.file = QStringLiteral("screen.mkv");
    m_recordedIds.clear();
    m_hasLastMove = false;
    m_warnedUnjoined = false;
    m_endTimeline = 0;
    QDir(m_takeDir).mkpath(QStringLiteral("cursor_shapes"));

    if (m_telemetry) {
        m_telemetry->setGeometrySource([backend = m_backend]() -> CaptureGeometry {
            return backend ? backend->geometry() : CaptureGeometry{};
        });
    }
    const bool wantClicks = m_cursorTelemetry;
    const bool wantKeys = m_keystrokes;
    if (wantClicks || wantKeys) {
        if (m_clicksAvailable && m_telemetry->start()) {
            m_telemetryRunning = true;
        } else {
            if (wantClicks)
                warn(tr("Clicks unavailable: no access to input devices."));
            if (wantKeys)
                warn(tr("Keystrokes unavailable: no access to input devices."));
        }
    }
    if (wantClicks && !m_cursorMetadata)
        warn(tr("Cursor position unavailable: this desktop does not report the cursor separately."));

    m_originNs = prism::MonoClock::nowNs();
    m_manifest.originNs = m_originNs;

    if (wantClicks) {
        TakeStream cursor;
        cursor.id = QStringLiteral("cursor");
        cursor.role = TakeStream::Cursor;
        cursor.file = QStringLiteral("cursor.jsonl");
        m_manifest.streams.append(cursor);
        m_cursorLog.open(QDir(m_takeDir).filePath(cursor.file));
    }
    if (wantKeys && m_telemetryRunning) {
        TakeStream keys;
        keys.id = QStringLiteral("keys");
        keys.role = TakeStream::Keys;
        keys.file = QStringLiteral("keys.jsonl");
        m_manifest.streams.append(keys);
        m_keysLog.open(QDir(m_takeDir).filePath(keys.file));
    }
    openSources();
    m_manifest.layout = recordedLayout();
    writeManifest();

    setState(Recording);
    m_diskTimer.start();
    startAudio();

    if (m_cursorLog.isOpen()) {
        writeShape(0);
        if (!m_samples.isEmpty()) {
            const Sample &s = m_samples.last();
            CursorEvent move;
            move.kind = CursorEvent::Move;
            move.x = s.x;
            move.y = s.y;
            move.px = s.px;
            move.py = s.py;
            writeCursorEvent(move);
        }
    }
}

bool TakeRecorder::inPause(qint64 absNs) const
{
    if (m_pauseStartNs >= 0 && absNs >= m_pauseStartNs)
        return true;
    for (const ClockSpan &p : m_pauses) {
        if (absNs >= p.start && absNs < p.end)
            return true;
    }
    return false;
}

qint64 TakeRecorder::timelineOf(qint64 absNs) const
{
    qint64 paused = 0;
    for (const ClockSpan &p : m_pauses) {
        if (absNs >= p.end)
            paused += p.end - p.start;
        else if (absNs > p.start)
            paused += absNs - p.start;
    }
    if (m_pauseStartNs >= 0 && absNs > m_pauseStartNs)
        paused += absNs - m_pauseStartNs;
    return absNs - m_originNs - paused;
}

bool TakeRecorder::accepts(qint64 absNs, qint64 *timeline) const
{
    if ((m_state != Recording && m_state != Paused) || absNs < m_originNs || inPause(absNs))
        return false;
    *timeline = timelineOf(absNs);
    return true;
}

void TakeRecorder::warn(const QString &warning)
{
    if (!m_manifest.warnings.contains(warning))
        m_manifest.warnings.append(warning);
}

void TakeRecorder::pause()
{
    if (m_state != Recording)
        return;
    m_pauseStartNs = prism::MonoClock::nowNs();
    for (const auto &e : m_extras) {
        if (e->media) {
            e->media->pause();
            e->clock.invalidate();
        }
    }
    setState(Paused);
}

void TakeRecorder::resume()
{
    if (m_state != Paused)
        return;
    m_pauses.append({m_pauseStartNs, prism::MonoClock::nowNs()});
    m_pauseStartNs = -1;
    for (const auto &e : m_extras) {
        if (e->media)
            e->media->play();
    }
    setState(Recording);
}

void TakeRecorder::stop()
{
    if (m_state == Arming) {
        teardownCapture();
        setState(Idle);
    } else if (m_state == Recording || m_state == Paused) {
        finalize();
    }
}

void TakeRecorder::startStream(VideoStream &stream, const QSize &size, qint64 index)
{
    VideoEncoder::Config config;
    config.outputPath = QDir(m_takeDir).filePath(stream.meta.file);
    config.width = std::max(2, size.width() & ~1);
    config.height = std::max(2, size.height() & ~1);
    config.fps = m_fps;
    config.codec = QStringLiteral("h264");

    stream.worker = new EncodeWorker(config, m_queueCapacity, this);
    if (stream.meta.role == TakeStream::Screen)
        connect(stream.worker, &EncodeWorker::openFailed, this, &TakeRecorder::onScreenEncoderFailed);
    connect(stream.worker, &EncodeWorker::done, this, &TakeRecorder::checkFinalized);
    stream.worker->setHeld(m_hold);
    stream.worker->start();

    stream.firstIndex = index;
    stream.meta.codec = config.codec;
    stream.meta.w = config.width;
    stream.meta.h = config.height;
    stream.meta.fps = m_fps;
    stream.meta.t0Ns = index * kNsPerSecond / m_fps;
    if (stream.meta.role == TakeStream::Screen)
        m_manifest.streams.prepend(stream.meta);
    else
        m_manifest.streams.append(stream.meta);
    writeManifest();
}

void TakeRecorder::submit(VideoStream &stream, const QImage &frame, qint64 ptsNs)
{
    qint64 timeline = 0;
    if (!accepts(ptsNs, &timeline))
        return;

    const qint64 index = (timeline * m_fps + kNsPerSecond / 2) / kNsPerSecond;
    if (index <= stream.lastIndex) {
        ++stream.duplicates;
        return;
    }

    if (!stream.worker)
        startStream(stream, frame.size(), index);
    if (stream.worker->enqueue(frame, index - stream.firstIndex))
        stream.lastIndex = index;
}

void TakeRecorder::onFrame(const QImage &frame, qint64 ptsNs)
{
    if (m_state == Idle || m_state == Finalizing)
        return;
    m_latestFrame = frame;
    emit previewFrameChanged(kScreenId);
    submit(m_screen, frame, ptsNs);
}

void TakeRecorder::onScreenEncoderFailed()
{
    if (m_state != Recording && m_state != Paused)
        return;
    const QString message = tr("Could not start the video encoder.");
    m_lastError = message;
    emit errorOccurred(message);
    finalize();
}

void TakeRecorder::onCursorMeta(const CursorSample &sample)
{
    if (m_state == Idle || m_state == Finalizing)
        return;

    if (!sample.shape.isNull()) {
        QByteArray bytes(reinterpret_cast<const char *>(sample.shape.constBits()),
                         qsizetype(sample.shape.sizeInBytes()));
        bytes.append(reinterpret_cast<const char *>(&sample.hotX), sizeof(int));
        bytes.append(reinterpret_cast<const char *>(&sample.hotY), sizeof(int));
        m_shapeHash = QString::fromLatin1(
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex().left(16));
        m_shapeImage = sample.shape;
        m_shapeHotX = sample.hotX;
        m_shapeHotY = sample.hotY;
        m_shapePending = true;
    }
    if (!sample.visible)
        return;

    m_samples.append({sample.ptsNs, sample.x, sample.y, sample.px, sample.py});
    const qint64 cutoff = sample.ptsNs - kSampleRetentionNs;
    while (m_samples.size() > 1 && m_samples.at(1).tNs < cutoff)
        m_samples.removeFirst();

    qint64 timeline = 0;
    if (m_cursorLog.isOpen() && accepts(sample.ptsNs, &timeline)) {
        if (m_shapePending)
            writeShape(timeline);
        if (!m_hasLastMove || sample.px != m_lastMovePx || sample.py != m_lastMovePy) {
            CursorEvent move;
            move.tNs = timeline;
            move.kind = CursorEvent::Move;
            move.x = sample.x;
            move.y = sample.y;
            move.px = sample.px;
            move.py = sample.py;
            writeCursorEvent(move);
        }
    }
    flushClicks(false, sample.ptsNs);
}

void TakeRecorder::writeShape(qint64 tNs)
{
    m_shapePending = false;
    if (m_shapeHash.isEmpty())
        return;
    if (!m_savedShapes.contains(m_shapeHash)) {
        m_shapeImage.save(QDir(m_takeDir).filePath(
            QStringLiteral("cursor_shapes/%1.png").arg(m_shapeHash)));
        m_savedShapes.insert(m_shapeHash);
    }
    CursorEvent shape;
    shape.tNs = tNs;
    shape.kind = CursorEvent::Shape;
    shape.shapeHash = m_shapeHash;
    shape.hotX = m_shapeHotX;
    shape.hotY = m_shapeHotY;
    m_cursorLog.append(shape.toJson());
}

void TakeRecorder::writeCursorEvent(const CursorEvent &event)
{
    if (event.kind == CursorEvent::Move) {
        m_hasLastMove = true;
        m_lastMovePx = event.px;
        m_lastMovePy = event.py;
    }
    m_cursorLog.append(event.toJson());
}

void TakeRecorder::onCursorEvent(const CursorEvent &event)
{
    qint64 timeline = 0;
    if (!m_cursorLog.isOpen() || !accepts(event.tNs, &timeline))
        return;

    CursorEvent out = event;
    out.tNs = timeline;
    if (m_telemetry->reportsPosition()) {
        writeCursorEvent(out);
        return;
    }
    m_pendingClicks.append({out, event.tNs});
    if (!m_samples.isEmpty() && m_samples.last().tNs >= event.tNs)
        flushClicks(false, m_samples.last().tNs);
    if (!m_pendingClicks.isEmpty())
        m_clickTimer.start();
}

void TakeRecorder::flushClicks(bool force, qint64 latestAbsNs)
{
    if (m_pendingClicks.isEmpty())
        return;
    QVector<PendingClick> keep;
    for (PendingClick &click : m_pendingClicks) {
        if (!force && click.absNs > latestAbsNs) {
            keep.append(click);
            continue;
        }
        if (m_samples.isEmpty()) {
            if (!m_warnedUnjoined) {
                m_warnedUnjoined = true;
                warn(tr("Some clicks could not be matched to a cursor position."));
            }
        } else {
            const Sample *nearest = &m_samples.first();
            for (const Sample &s : std::as_const(m_samples)) {
                if (qAbs(s.tNs - click.absNs) < qAbs(nearest->tNs - click.absNs))
                    nearest = &s;
            }
            click.event.x = nearest->x;
            click.event.y = nearest->y;
            click.event.px = nearest->px;
            click.event.py = nearest->py;
        }
        writeCursorEvent(click.event);
    }
    m_pendingClicks = keep;
    if (keep.isEmpty())
        m_clickTimer.stop();
}

void TakeRecorder::onKeyEvent(const KeyEvent &event)
{
    qint64 timeline = 0;
    if (!m_keysLog.isOpen() || !accepts(event.tNs, &timeline))
        return;
    KeyEvent out = event;
    out.tNs = timeline;
    m_keysLog.append(out.toJson());
}

void TakeRecorder::startAudio()
{
    if (m_externalAudio)
        return;
    if (m_micEnabled) {
        m_micCapture = std::make_unique<AudioInputCapture>();
        m_micCapture->setInputDeviceId(m_micDeviceId);
        // A device id nothing plays to, so the mic is not also mixed into any playback.
        m_micCapture->setTargetOutputDeviceId(QStringLiteral("__take_mic__"));
        m_micCapture->setStampedTap([this](const QByteArray &pcm, qint64 endNs) {
            feedAudio(Mic, pcm, endNs);
        });
        if (!m_micCapture->start()) {
            m_micCapture.reset();
            warn(tr("Microphone unavailable: the device could not be opened."));
        }
    }
    if (m_systemAudio && !(m_backend && m_backend->providesSystemAudio())) {
        m_systemCapture = std::make_unique<AudioLoopbackCapture>();
        m_systemCapture->setPlaybackDeviceId(m_systemDeviceId);
        m_systemCapture->setTargetOutputDeviceId(QStringLiteral("__take_system__"));
        m_systemCapture->setStampedTap([this](const QByteArray &pcm, qint64 endNs) {
            feedAudio(System, pcm, endNs);
        });
        if (!m_systemCapture->start()) {
            m_systemCapture.reset();
            warn(tr("System audio unavailable: the playback device could not be captured."));
        }
    }
}

void TakeRecorder::stopAudio()
{
    if (m_micCapture)
        m_micCapture->stop();
    if (m_systemCapture)
        m_systemCapture->stop();
    m_micCapture.reset();
    m_systemCapture.reset();
}

void TakeRecorder::feedAudio(Stem stem, const QByteArray &pcm, qint64 endNs)
{
    if ((m_state != Recording && m_state != Paused) || pcm.isEmpty())
        return;
    const qint64 frames = pcm.size() / kBytesPerAudioFrame;
    if (frames <= 0)
        return;

    qint64 startNs = endNs - frames * kNsPerSecond / kAudioRate;
    if (endNs <= m_originNs || inPause(endNs))
        return;

    QByteArray data = pcm;
    if (startNs < m_originNs) {
        const qint64 trim = (m_originNs - startNs) * kAudioRate / kNsPerSecond;
        if (trim >= frames)
            return;
        data.remove(0, int(trim * kBytesPerAudioFrame));
        startNs = m_originNs;
    }

    std::unique_ptr<AudioStemWriter> &writer = m_stems[stem];
    if (!writer) {
        writer = std::make_unique<AudioStemWriter>();
        const QString file = QStringLiteral("%1.flac").arg(QLatin1String(stemId(stem)));
        if (!writer->open(QDir(m_takeDir).filePath(file), timelineOf(startNs))) {
            writer.reset();
            warn(tr("Could not write the %1 audio file.").arg(QLatin1String(stemId(stem))));
            return;
        }
        TakeStream entry;
        entry.id = QLatin1String(stemId(stem));
        entry.role = stem == Mic ? TakeStream::Mic : TakeStream::System;
        entry.file = file;
        entry.codec = QStringLiteral("flac");
        entry.t0Ns = writer->t0Ns();
        m_manifest.streams.append(entry);
        writeManifest();
    }
    writer->write(data);
}

void TakeRecorder::finalize()
{
    const qint64 endAbs = m_pauseStartNs >= 0 ? m_pauseStartNs : prism::MonoClock::nowNs();
    m_endTimeline = timelineOf(endAbs);
    setState(Finalizing);
    m_diskTimer.stop();

    teardownCapture();
    flushClicks(true, 0);
    m_clickTimer.stop();

    for (int i = 0; i < 2; ++i) {
        std::unique_ptr<AudioStemWriter> &writer = m_stems[i];
        if (!writer)
            continue;
        writer->close();
        TakeStream stream;
        stream.id = QLatin1String(stemId(Stem(i)));
        stream.role = i == Mic ? TakeStream::Mic : TakeStream::System;
        stream.file = stream.id + QStringLiteral(".flac");
        stream.codec = QStringLiteral("flac");
        stream.t0Ns = writer->t0Ns();
        stream.durationNs = writer->durationNs();
        for (int n = 0; n < m_manifest.streams.size(); ++n) {
            if (m_manifest.streams.at(n).id != stream.id)
                continue;
            if (writer->hasSamples())
                m_manifest.streams[n] = stream;
            else
                m_manifest.streams.removeAt(n);
            break;
        }
        writer.reset();
    }

    m_cursorLog.close();
    m_keysLog.close();
    for (TakeStream &s : m_manifest.streams) {
        if (s.role == TakeStream::Cursor || s.role == TakeStream::Keys)
            s.durationNs = m_endTimeline;
    }
    sortLog(QDir(m_takeDir).filePath(QStringLiteral("cursor.jsonl")));

    for (VideoStream *stream : streams()) {
        if (stream->worker)
            stream->worker->finish();
    }
    checkFinalized();
}

void TakeRecorder::checkFinalized()
{
    if (m_state != Finalizing)
        return;
    for (VideoStream *stream : streams()) {
        if (stream->worker && !stream->worker->isDone())
            return;
    }

    if (!m_screen.worker)
        warn(tr("No video frames were captured."));
    if (m_screen.duplicates > 0)
        warn(tr("%n frame(s) were dropped.", nullptr, m_screen.duplicates));

    for (VideoStream *stream : streams()) {
        if (!stream->worker)
            continue;
        const QString label = stream->meta.role == TakeStream::Screen ? tr("Screen") : stream->meta.label;
        for (const QString &error : stream->worker->errors())
            warn(error);
        if (const int dropped = stream->worker->droppedFrames(); dropped > 0)
            warn(tr("%1: %n frame(s) were dropped because encoding could not keep up.", nullptr, dropped)
                     .arg(label));
        if (const int failed = stream->worker->failedFrames(); failed > 0)
            warn(tr("%1: %n frame(s) could not be encoded.", nullptr, failed).arg(label));

        const bool written = stream->worker->framesWritten() > 0;
        for (int i = 0; i < m_manifest.streams.size(); ++i) {
            if (m_manifest.streams.at(i).id != stream->meta.id)
                continue;
            if (written)
                m_manifest.streams[i].durationNs = std::max(
                    m_endTimeline - m_manifest.streams.at(i).t0Ns,
                    (stream->lastIndex - stream->firstIndex + 1) * kNsPerSecond / m_fps);
            else
                m_manifest.streams.removeAt(i);
            break;
        }
        if (!written)
            warn(tr("No video frames were recorded for %1.").arg(label));
        delete stream->worker;
        stream->worker = nullptr;
    }

    m_manifest.finalized = true;
    writeManifest();

    m_lastTakePath = m_takeDir;
    setState(Idle);
    emit takeFinished(m_lastTakePath);
}

std::vector<TakeRecorder::VideoStream *> TakeRecorder::streams()
{
    std::vector<VideoStream *> out{&m_screen};
    for (const auto &e : m_extras)
        out.push_back(&e->stream);
    return out;
}

QString TakeRecorder::formatElapsed(qint64 ms)
{
    const qint64 total = std::max<qint64>(0, ms) / 1000;
    const qint64 h = total / 3600;
    const qint64 m = total / 60 % 60;
    const qint64 sec = total % 60;
    return h > 0 ? QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(sec, 2, 10, QLatin1Char('0'))
                 : QStringLiteral("%1:%2").arg(m).arg(sec, 2, 10, QLatin1Char('0'));
}

QString TakeRecorder::takesDir() const
{
    return m_takesDir.isEmpty() ? TakeStore::defaultTakesDir() : m_takesDir;
}

qint64 TakeRecorder::freeBytes() const
{
    const QString dir = takesDir();
    return m_freeSpace ? m_freeSpace(dir) : DiskSpace::freeBytes(dir);
}

QString TakeRecorder::freeSpaceText() const
{
    return m_freeBytes >= 0 ? DiskSpace::formatBytes(m_freeBytes) : QString();
}

void TakeRecorder::refreshDiskSpace()
{
    DiskSpace::RecordPlan plan;
    const QScreen *screen = QGuiApplication::primaryScreen();
    plan.screen = screen ? screen->size() * screen->devicePixelRatio() : QSize(1920, 1080);
    plan.fps = m_fps;
    for (const auto &e : m_extras)
        plan.sources.append(e->latest.isNull() ? QSize(1280, 720) : e->latest.size());
    plan.audioStems = int(m_micEnabled) + int(m_systemAudio);
    plan.logs = m_cursorTelemetry || m_keystrokes;

    const qint64 free = freeBytes();
    const double minutes = DiskSpace::minutesRemaining(free, DiskSpace::recordBytesPerSecond(plan));
    if (free == m_freeBytes && qFuzzyCompare(minutes + 1, m_minutesLeft + 1))
        return;
    m_freeBytes = free;
    m_minutesLeft = minutes;
    emit diskChanged();
}

void TakeRecorder::checkDiskSpace()
{
    if (m_state != Recording && m_state != Paused)
        return;
    const qint64 free = freeBytes();
    if (free < 0 || free >= DiskSpace::kRecordFloorBytes) {
        refreshDiskSpace();
        return;
    }
    const QString message = tr("Recording stopped: free disk space fell below %1.")
                                .arg(DiskSpace::formatBytes(DiskSpace::kRecordFloorBytes));
    warn(message);
    m_lastError = message;
    emit errorOccurred(message);
    finalize();
}

void TakeRecorder::updateDrops()
{
    QVariantList counts;
    for (VideoStream *stream : streams()) {
        if (!stream->worker)
            continue;
        const QString label = stream->meta.role == TakeStream::Screen ? tr("Screen") : stream->meta.label;
        counts.append(QVariantMap{{QStringLiteral("label"), label},
                                  {QStringLiteral("dropped"), stream->worker->droppedFrames()}});
    }
    if (counts == m_dropCounts)
        return;
    m_dropCounts = counts;
    emit dropsChanged();
}

void TakeRecorder::sortLog(const QString &path)
{
    if (!QFile::exists(path))
        return;
    QList<QJsonObject> lines = JsonlReader::readAll(path);
    std::stable_sort(lines.begin(), lines.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value(QStringLiteral("t")).toDouble() < b.value(QStringLiteral("t")).toDouble();
    });
    QFile::remove(path);
    JsonlWriter writer;
    if (!writer.open(path))
        return;
    for (const QJsonObject &line : std::as_const(lines))
        writer.append(line);
}

void TakeRecorder::writeManifest()
{
    TakeStore::writeManifest(m_takeDir, m_manifest);
}

void TakeRecorder::holdEncoding(bool hold)
{
    m_hold = hold;
    for (VideoStream *stream : streams()) {
        if (stream->worker)
            stream->worker->setHeld(hold);
    }
}

QImage TakeRecorder::latestFrame(const QString &streamId) const
{
    if (streamId.isEmpty() || streamId == kScreenId)
        return m_latestFrame;
    const ExtraSource *e = extra(streamId);
    return e ? e->latest : QImage();
}

TakeRecorder::ExtraSource *TakeRecorder::extra(const QString &id) const
{
    for (const auto &e : m_extras) {
        if (e->id == id)
            return e.get();
    }
    return nullptr;
}

QVariantList TakeRecorder::sources() const
{
    QVariantList list;
    for (const auto &e : m_extras)
        list.append(QVariantMap{{QStringLiteral("id"), e->id}, {QStringLiteral("label"), e->label}});
    return list;
}

QString TakeRecorder::addSource(const SourceDescriptor &desc, const QString &label)
{
    auto e = std::make_unique<ExtraSource>();
    e->id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    e->label = label;
    e->desc = desc;
    const QString id = e->id;
    const int n = int(m_extras.size());
    m_extras.push_back(std::move(e));
    m_layout.append(QVariantMap{{QStringLiteral("streamId"), id},
                                {QStringLiteral("x"), 0.7},
                                {QStringLiteral("y"), std::min(0.7, 0.05 + 0.28 * n)},
                                {QStringLiteral("w"), 0.25},
                                {QStringLiteral("h"), 0.25},
                                {QStringLiteral("z"), n + 1},
                                {QStringLiteral("shape"), QStringLiteral("rounded")}});
    emit sourcesChanged();
    emit layoutChanged();
    saveSettings();
    return id;
}

void TakeRecorder::removeSource(const QString &id)
{
    if (m_state != Idle)
        return;
    const auto it = std::find_if(m_extras.begin(), m_extras.end(),
                                 [&](const auto &e) { return e->id == id; });
    if (it == m_extras.end())
        return;
    m_extras.erase(it);
    for (int i = 0; i < m_layout.size(); ++i) {
        if (m_layout.at(i).toMap().value(QStringLiteral("streamId")).toString() == id) {
            m_layout.removeAt(i);
            break;
        }
    }
    emit sourcesChanged();
    emit layoutChanged();
    saveSettings();
}

QVariantList TakeRecorder::cameraDevices() const
{
    QVariantList list;
    for (const CameraDeviceInfo &info : CameraEnumerator::listDevices())
        list.append(QVariantMap{{QStringLiteral("id"), info.id}, {QStringLiteral("label"), info.label}});
    return list;
}

QString TakeRecorder::addCameraSource(const QString &deviceId, const QString &label)
{
    SourceDescriptor desc;
    desc.kind = SourceDescriptor::Kind::Camera;
    desc.path = deviceId;
    desc.displayName = label;
    return addSource(desc, label);
}

QString TakeRecorder::addFileSource(const QString &path)
{
    static const QStringList imageSuffixes = {QStringLiteral("png"), QStringLiteral("jpg"),
                                              QStringLiteral("jpeg"), QStringLiteral("bmp"),
                                              QStringLiteral("webp")};
    const QFileInfo info(path);
    SourceDescriptor desc;
    desc.kind = imageSuffixes.contains(info.suffix().toLower()) ? SourceDescriptor::Kind::Image
                                                                : SourceDescriptor::Kind::VideoFile;
    desc.path = path;
    desc.displayName = info.fileName();
    return addSource(desc, info.fileName());
}

QString TakeRecorder::addNdiSource(const QString &name)
{
    SourceDescriptor desc;
    desc.kind = SourceDescriptor::Kind::Ndi;
    desc.path = name;
    desc.displayName = name;
    return addSource(desc, name);
}

QString TakeRecorder::addSceneSource(const QString &sceneId, const QString &name)
{
    SourceDescriptor desc;
    desc.kind = SourceDescriptor::Kind::Scene;
    desc.sceneId = sceneId;
    desc.displayName = name;
    return addSource(desc, name);
}

QVariantList TakeRecorder::targets() const
{
    QVariantList list;
    if (!m_backend)
        return list;
    for (const CaptureTargetInfo &t : m_backend->targets()) {
        list.append(QVariantMap{{QStringLiteral("id"), t.id},
                                {QStringLiteral("label"), t.label},
                                {QStringLiteral("kind"), int(t.kind)}});
    }
    return list;
}

bool TakeRecorder::hasTargetList() const
{
    return m_backend && m_backend->hasTargetList();
}

void TakeRecorder::refreshTargets()
{
    ensureBackends();
    m_backend->refreshTargets();
    emit targetsChanged();
}

void TakeRecorder::grantPermission(const QString &id)
{
    MacPermissions::requestPermission(id);
    refreshProbes();
}

bool TakeRecorder::ndiAvailable() const
{
    return NdiSource::isAvailable();
}

void TakeRecorder::discoverNdi()
{
    if (m_discovering)
        return;
    m_discovering = true;
    QThread *thread = QThread::create([this] {
        const QStringList names = NdiSource::discoverSources(2000);
        QMetaObject::invokeMethod(this, [this, names] {
            m_discovering = false;
            emit ndiDiscovered(names);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void TakeRecorder::setLayoutEntry(const QString &streamId, const QVariantMap &fields)
{
    for (int i = 0; i < m_layout.size(); ++i) {
        QVariantMap entry = m_layout.at(i).toMap();
        if (entry.value(QStringLiteral("streamId")).toString() != streamId)
            continue;
        entry.insert(fields);
        m_layout[i] = entry;
        emit layoutChanged();
        saveSettings();
        if (m_state == Recording || m_state == Paused) {
            m_manifest.layout = recordedLayout();
            writeManifest();
        }
        return;
    }
}

QVariantList TakeRecorder::recordedLayout() const
{
    QVariantList out;
    for (const QVariant &v : m_layout) {
        if (m_recordedIds.contains(v.toMap().value(QStringLiteral("streamId")).toString()))
            out.append(v);
    }
    return out;
}

void TakeRecorder::openSources()
{
    for (const auto &e : m_extras) {
        e->stream = {};
        e->latest = {};
        e->primed = false;
        e->clock.invalidate();
        e->stream.meta.id = e->id;
        e->stream.meta.role = TakeStream::Source;
        e->stream.meta.file = QStringLiteral("src_%1.mkv").arg(e->id);
        e->stream.meta.label = e->label;
        e->stream.meta.source = QJsonObject::fromVariantMap(ClipGraph::sourceToMap(e->desc));

        e->media = m_sourceBuilder ? m_sourceBuilder(e->desc) : SourceFactory::create(e->desc);
        if (!e->media || e->media->innermost()->isMissing()) {
            e->media.reset();
            warn(tr("%1 could not be opened and was not recorded.").arg(e->label));
            continue;
        }
        e->media->play();
        m_recordedIds.insert(e->id);
    }
    if (!m_recordedIds.isEmpty()) {
        m_sourceTimer.setInterval(std::max(1, 1000 / std::max(1, m_fps)));
        m_sourceTimer.start();
    }
}

void TakeRecorder::pullSources()
{
    if (m_state != Arming && m_state != Recording && m_state != Paused)
        return;
    for (const auto &e : m_extras) {
        MediaSource *media = e->media.get();
        if (!media)
            continue;
        bool changed = false;
        if (media->duration() > 0.0) {
            if (m_state != Recording)
                continue;
            if (!e->clock.isValid()) {
                e->anchor = media->currentTime();
                e->clock.start();
            }
            changed = media->presentAt(e->anchor + e->clock.elapsed() / 1000.0);
        } else {
            changed = media->nextFrame();
        }
        if (!changed && e->primed)
            continue;
        const QImage frame = frameOf(media);
        if (frame.isNull())
            continue;
        e->primed = true;
        feedSourceFrame(e->id, frame, prism::MonoClock::nowNs());
    }
}

void TakeRecorder::feedSourceFrame(const QString &id, const QImage &frame, qint64 ptsNs)
{
    ExtraSource *e = extra(id);
    if (!e || m_state == Idle || m_state == Finalizing || !m_recordedIds.contains(id))
        return;
    e->latest = frame;
    emit previewFrameChanged(id);
    submit(e->stream, frame, ptsNs);
}

void TakeRecorder::loadSettings()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("record"));
    m_targetKind = settings.value(QStringLiteral("targetKind"), m_targetKind).toInt();
    m_targetId = settings.value(QStringLiteral("targetId")).toString();
    m_minimizeWhileRecording = settings.value(QStringLiteral("minimizeWhileRecording"),
                                              m_minimizeWhileRecording).toBool();
    m_micEnabled = settings.value(QStringLiteral("micEnabled"), m_micEnabled).toBool();
    m_micDeviceId = settings.value(QStringLiteral("micDeviceId")).toString();
    m_systemAudio = settings.value(QStringLiteral("systemAudio"), m_systemAudio).toBool();
    m_systemDeviceId = settings.value(QStringLiteral("systemDeviceId")).toString();
    m_cursorTelemetry = settings.value(QStringLiteral("cursorTelemetry"), m_cursorTelemetry).toBool();
    m_keystrokes = settings.value(QStringLiteral("keystrokes"), m_keystrokes).toBool();
    m_countdownSeconds = settings.value(QStringLiteral("countdownSeconds"), m_countdownSeconds).toInt();
    m_fps = std::max(1, settings.value(QStringLiteral("fps"), m_fps).toInt());

    const QJsonArray sourceArr = QJsonDocument::fromJson(
        settings.value(QStringLiteral("sources")).toString().toUtf8()).array();
    for (const QJsonValue &v : sourceArr) {
        const QJsonObject o = v.toObject();
        auto e = std::make_unique<ExtraSource>();
        e->id = o.value(QStringLiteral("id")).toString();
        e->label = o.value(QStringLiteral("label")).toString();
        e->desc = ClipGraph::sourceFromMap(o.value(QStringLiteral("source")).toObject().toVariantMap());
        if (!e->id.isEmpty())
            m_extras.push_back(std::move(e));
    }
    m_layout = QJsonDocument::fromJson(
        settings.value(QStringLiteral("layout")).toString().toUtf8()).array().toVariantList();
    settings.endGroup();

    m_persist = true;
    connect(this, &TakeRecorder::configChanged, this, &TakeRecorder::saveSettings);
}

void TakeRecorder::saveSettings()
{
    if (!m_persist)
        return;
    QSettings settings;
    settings.beginGroup(QStringLiteral("record"));
    settings.setValue(QStringLiteral("targetKind"), m_targetKind);
    settings.setValue(QStringLiteral("targetId"), m_targetId);
    settings.setValue(QStringLiteral("minimizeWhileRecording"), m_minimizeWhileRecording);
    settings.setValue(QStringLiteral("micEnabled"), m_micEnabled);
    settings.setValue(QStringLiteral("micDeviceId"), m_micDeviceId);
    settings.setValue(QStringLiteral("systemAudio"), m_systemAudio);
    settings.setValue(QStringLiteral("systemDeviceId"), m_systemDeviceId);
    settings.setValue(QStringLiteral("cursorTelemetry"), m_cursorTelemetry);
    settings.setValue(QStringLiteral("keystrokes"), m_keystrokes);
    settings.setValue(QStringLiteral("countdownSeconds"), m_countdownSeconds);
    settings.setValue(QStringLiteral("fps"), m_fps);

    QJsonArray sourceArr;
    for (const auto &e : m_extras) {
        sourceArr.append(QJsonObject{{QStringLiteral("id"), e->id},
                                     {QStringLiteral("label"), e->label},
                                     {QStringLiteral("source"),
                                      QJsonObject::fromVariantMap(ClipGraph::sourceToMap(e->desc))}});
    }
    settings.setValue(QStringLiteral("sources"), toJsonText(sourceArr));
    settings.setValue(QStringLiteral("layout"), toJsonText(QJsonArray::fromVariantList(m_layout)));
}
