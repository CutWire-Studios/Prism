#include "app/recording/ProgramRecorder.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>

namespace {

const QString kEncoderSettingKey = QStringLiteral("recording/videoEncoder");
const QString kCodecSettingKey = QStringLiteral("recording/videoCodec");
const QString kContainerSettingKey = QStringLiteral("recording/container");

} // namespace

QList<ProgramRecorder::EncoderOption> ProgramRecorder::availableEncoders(const QString &codecId)
{
    return VideoEncoder::availableEncoders(codecId.isEmpty() ? codecSetting() : codecId);
}

QString ProgramRecorder::encoderSetting()
{
    const QString id = QSettings().value(kEncoderSettingKey, QStringLiteral("auto")).toString();
    return id == QLatin1String("x264") ? QStringLiteral("software") : id;
}

void ProgramRecorder::setEncoderSetting(const QString &id)
{
    QSettings().setValue(kEncoderSettingKey, id);
}

QList<ProgramRecorder::CodecOption> ProgramRecorder::availableCodecs()
{
    return VideoEncoder::availableCodecs();
}

QString ProgramRecorder::codecSetting()
{
    return VideoEncoder::normalizeCodec(QSettings().value(kCodecSettingKey).toString());
}

void ProgramRecorder::setCodecSetting(const QString &id)
{
    QSettings().setValue(kCodecSettingKey, VideoEncoder::normalizeCodec(id));
}

QString ProgramRecorder::containerSetting()
{
    return resolveContainer(QSettings().value(kContainerSettingKey).toString());
}

void ProgramRecorder::setContainerSetting(const QString &id)
{
    QSettings().setValue(kContainerSettingKey, resolveContainer(id));
}

QString ProgramRecorder::resolveContainer(const QString &requested)
{
    return requested == QLatin1String("mp4") ? QStringLiteral("mp4") : QStringLiteral("mkv");
}

ProgramRecorder::ProgramRecorder(QObject *parent)
    : QObject(parent)
{
    connect(&m_encoder, &VideoEncoder::errorOccurred, this, &ProgramRecorder::errorOccurred);
}

ProgramRecorder::~ProgramRecorder() {
    stopRecording();
}

QString ProgramRecorder::defaultOutputDir() {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    dir = QDir(dir).filePath(QStringLiteral("Prism"));
    QDir().mkpath(dir);
    return dir;
}

QString ProgramRecorder::makeOutputPath(const QString &dir, const QString &stem, const QString &suffix) {
    const QString base = suffix.isEmpty() ? stem : stem + QLatin1Char('_') + suffix;
    return QDir(dir).filePath(base + QLatin1Char('.') + containerSetting());
}

QString ProgramRecorder::defaultOutputPath() {
    const QString dir = defaultOutputDir();
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
    return makeOutputPath(dir, stamp, QStringLiteral("program"));
}

qint64 ProgramRecorder::recordingDurationMs() const {
    if (m_lastDurationMs > 0)
        return m_lastDurationMs;
    return m_recording ? m_timer.elapsed() : 0;
}
bool ProgramRecorder::startRecording(const QString &outputPath, const QString &trackLabel,
                                     bool writeMarkersOnStop, int width, int height) {
    if (m_recording)
        stopRecording();

    m_outputPath  = outputPath.isEmpty() ? defaultOutputPath() : outputPath;
    m_trackLabel  = trackLabel;
    m_writeMarkersOnStop = writeMarkersOnStop;
    m_markersPath = m_outputPath;
    m_markersPath.replace(QRegularExpression(QStringLiteral("\\.[^.]+$")),
                          QStringLiteral(".markers.json"));
    m_markers.clear();
    m_lastPts = -1;
    m_lastDurationMs = 0;

    VideoEncoder::Config config;
    config.outputPath = m_outputPath;
    config.width = width;
    config.height = height;
    config.fps = kFps;
    config.codec = codecSetting();
    config.encoder = encoderSetting();
    if (!m_encoder.open(config))
        return false;

    m_timer.start();
    m_recording = true;
    emit recordingChanged(true);
    return true;
}

void ProgramRecorder::stopRecording() {
    if (!m_recording) return;

    const int framesWritten = m_encoder.close();
    const QString videoPath = m_outputPath;
    const QString markersPath = m_markersPath;

    if (m_writeMarkersOnStop && framesWritten > 0)
        writeMarkersFile();

    m_lastDurationMs = m_timer.elapsed();

    m_recording = false;
    emit recordingChanged(false);

    if (framesWritten == 0) {
        QFile::remove(videoPath);
        QFile::remove(markersPath);
        emit errorOccurred(tr(
            "Recording captured no video frames, so the file was discarded.\n\n"
            "Load media on a deck or start a live source, then try again."));
    }
}

void ProgramRecorder::submitFrame(const QImage &frame) {
    if (!m_recording) return;

    // Timestamp by wall clock rather than a frame counter: under load the
    // dispatch thread coalesces (drops) frames, so a plain counter would make
    // playback run fast. Wall-clock PTS keeps real-time duration; clamp to stay
    // strictly monotonic when two frames land in the same tick.
    int64_t pts = m_timer.elapsed() * kFps / 1000;
    if (pts <= m_lastPts)
        pts = m_lastPts + 1;
    m_lastPts = pts;
    m_encoder.submitFrame(frame, pts);
}

void ProgramRecorder::addMarker(const QString &label) {
    if (!m_recording || label.isEmpty()) return;
    m_markers.append({m_timer.elapsed(), label});
}

void ProgramRecorder::writeMarkersFile() const {
    const QJsonDocument doc = buildMarkersJson(
        m_outputPath, m_markers, m_trackLabel,
        m_lastDurationMs > 0 ? m_lastDurationMs : m_timer.elapsed(), kFps);

    QFile file(m_markersPath);
    if (file.open(QIODevice::WriteOnly))
        file.write(doc.toJson(QJsonDocument::Indented));
}

QJsonDocument ProgramRecorder::buildMarkersJson(const QString &videoPath, const QVector<Marker> &markers,
                                                const QString &trackLabel, qint64 durationMs, int frameRate)
{
    QJsonArray markersArr;
    for (const Marker &m : markers) {
        QJsonObject o;
        o.insert(QStringLiteral("timeMs"), m.timeMs);
        o.insert(QStringLiteral("label"), m.label);
        markersArr.append(o);
    }

    QJsonObject root;
    root.insert(QStringLiteral("video"), videoPath);
    if (!trackLabel.isEmpty())
        root.insert(QStringLiteral("track"), trackLabel);
    root.insert(QStringLiteral("durationMs"), durationMs);
    root.insert(QStringLiteral("frameRate"), frameRate);
    root.insert(QStringLiteral("markers"), markersArr);

    return QJsonDocument(root);
}
