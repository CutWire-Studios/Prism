#include "app/take/TakeRecorder.h"

#include "app/recording/AudioStemWriter.h"
#include "app/recording/VideoEncoder.h"
#include "app/take/TakeStore.h"
#include "core/media/AudioInputCapture.h"
#include "core/media/AudioLoopbackCapture.h"
#include "core/time/MonoClock.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QQmlEngine>

#include <algorithm>

namespace {

constexpr qint64 kNsPerSecond = 1'000'000'000LL;
constexpr qint64 kSampleRetentionNs = 3 * kNsPerSecond;
constexpr int kClickJoinTimeoutMs = 250;
constexpr int kBytesPerAudioFrame = 2 * int(sizeof(float));
constexpr int kAudioRate = 44100;

const char *stemId(TakeRecorder::Stem stem)
{
    return stem == TakeRecorder::Mic ? "mic" : "system";
}

void probeEntry(QVariantList &list, const QString &id, const QString &label, bool ok, const QString &hint)
{
    list.append(QVariantMap{{QStringLiteral("id"), id},
                            {QStringLiteral("label"), label},
                            {QStringLiteral("ok"), ok},
                            {QStringLiteral("hint"), hint}});
}

}

TakeRecorder::TakeRecorder(QObject *parent)
    : QObject(parent)
{
    m_countdownTimer.setInterval(1000);
    connect(&m_countdownTimer, &QTimer::timeout, this, &TakeRecorder::onCountdownTick);
    m_elapsedTimer.setInterval(200);
    connect(&m_elapsedTimer, &QTimer::timeout, this, &TakeRecorder::elapsedChanged);
    m_clickTimer.setSingleShot(true);
    m_clickTimer.setInterval(kClickJoinTimeoutMs);
    connect(&m_clickTimer, &QTimer::timeout, this, [this] { flushClicks(true, 0); });
}

TakeRecorder::~TakeRecorder()
{
    if (m_state == Recording || m_state == Paused)
        finalize();
    else if (m_state == Arming)
        teardownCapture();
}

TakeRecorder *TakeRecorder::instance()
{
    static TakeRecorder *recorder = new TakeRecorder(QCoreApplication::instance());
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
        setBackends(createScreenCaptureBackend(this), createInputTelemetry(this));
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

    setState(Arming);
    m_latestFrame = {};
    emit previewFrameChanged();
    m_samples.clear();
    m_shapeHash.clear();
    m_shapeImage = {};
    m_countdown = 0;

    CaptureTarget target;
    target.kind = CaptureTarget::Kind(m_targetKind);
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
    if (m_backend)
        m_backend->stop();
    if (m_telemetry)
        m_telemetry->stop();
    m_telemetryRunning = false;
    stopAudio();
}

void TakeRecorder::onBackendState(ScreenCaptureBackend::State state)
{
    if (m_state != Arming || state != ScreenCaptureBackend::State::Running || m_countdownTimer.isActive())
        return;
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
    m_pauses.clear();
    m_pauseStartNs = -1;
    m_pendingClicks.clear();
    m_savedShapes.clear();
    m_firstIndex = m_lastIndex = -1;
    m_droppedFrames = 0;
    m_hasLastMove = false;
    m_warnedUnjoined = false;
    m_endTimeline = 0;
    m_encoder.reset();
    QDir(m_takeDir).mkpath(QStringLiteral("cursor_shapes"));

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
    writeManifest();

    setState(Recording);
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
    setState(Paused);
}

void TakeRecorder::resume()
{
    if (m_state != Paused)
        return;
    m_pauses.append({m_pauseStartNs, prism::MonoClock::nowNs()});
    m_pauseStartNs = -1;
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

bool TakeRecorder::openEncoder(const QSize &size)
{
    VideoEncoder::Config config;
    config.outputPath = QDir(m_takeDir).filePath(QStringLiteral("screen.mkv"));
    config.width = std::max(2, size.width() & ~1);
    config.height = std::max(2, size.height() & ~1);
    config.fps = m_fps;
    config.codec = QStringLiteral("h264");
    m_encoder = std::make_unique<VideoEncoder>();
    connect(m_encoder.get(), &VideoEncoder::errorOccurred, this, [this](const QString &message) {
        warn(message);
    });
    return m_encoder->open(config);
}

void TakeRecorder::onFrame(const QImage &frame, qint64 ptsNs)
{
    if (m_state == Idle || m_state == Finalizing)
        return;
    m_latestFrame = frame;
    emit previewFrameChanged();

    qint64 timeline = 0;
    if (!accepts(ptsNs, &timeline))
        return;

    const qint64 index = (timeline * m_fps + kNsPerSecond / 2) / kNsPerSecond;
    if (index <= m_lastIndex) {
        ++m_droppedFrames;
        return;
    }

    if (!m_encoder) {
        if (!openEncoder(frame.size())) {
            m_encoder.reset();
            const QString message = tr("Could not start the video encoder.");
            m_lastError = message;
            emit errorOccurred(message);
            finalize();
            return;
        }
        m_firstIndex = index;
        TakeStream screen;
        screen.id = QStringLiteral("screen");
        screen.role = TakeStream::Screen;
        screen.file = QStringLiteral("screen.mkv");
        screen.codec = QStringLiteral("h264");
        screen.w = m_encoder->width();
        screen.h = m_encoder->height();
        screen.fps = m_fps;
        screen.t0Ns = index * kNsPerSecond / m_fps;
        m_manifest.streams.prepend(screen);
        writeManifest();
    }
    if (m_encoder->submitFrame(frame, index - m_firstIndex))
        m_lastIndex = index;
    else
        ++m_droppedFrames;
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
    if (m_systemAudio) {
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
    }
    writer->write(data);
}

void TakeRecorder::finalize()
{
    const qint64 endAbs = m_pauseStartNs >= 0 ? m_pauseStartNs : prism::MonoClock::nowNs();
    m_endTimeline = timelineOf(endAbs);
    setState(Finalizing);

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
        if (writer->hasSamples())
            m_manifest.streams.append(stream);
        writer.reset();
    }

    if (m_encoder) {
        m_encoder->close();
        m_encoder.reset();
        for (TakeStream &s : m_manifest.streams) {
            if (s.role == TakeStream::Screen)
                s.durationNs = std::max<qint64>(0, m_endTimeline - s.t0Ns);
        }
    } else {
        warn(tr("No video frames were captured."));
    }
    if (m_droppedFrames > 0)
        warn(tr("%n frame(s) were dropped.", nullptr, m_droppedFrames));

    m_cursorLog.close();
    m_keysLog.close();
    for (TakeStream &s : m_manifest.streams) {
        if (s.role == TakeStream::Cursor || s.role == TakeStream::Keys)
            s.durationNs = m_endTimeline;
    }
    sortLog(QDir(m_takeDir).filePath(QStringLiteral("cursor.jsonl")));
    writeManifest();

    m_lastTakePath = m_takeDir;
    setState(Idle);
    emit takeFinished(m_lastTakePath);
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
