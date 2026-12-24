#include "ComposeTakeFixture.h"

#include "app/compose/ComposeRenderer.h"
#include "app/compose/Exporter.h"
#include "app/compose/OfflineRenderer.h"

#include <QCryptographicHash>
#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace {

struct Decoded {
    QList<QByteArray> hashes;
    QList<qint64> ptsInFrames;     // pts rescaled to 1/fps
    int width = 0;
    int height = 0;
    QString codec;
    bool hasAudio = false;
    qint64 audioSamples = 0;
    int audioRate = 0;
};

Decoded decode(const QString &path, int fps)
{
    Decoded out;
    AVFormatContext *fmt = nullptr;
    const QByteArray utf8 = path.toUtf8();
    if (avformat_open_input(&fmt, utf8.constData(), nullptr, nullptr) < 0 || avformat_find_stream_info(fmt, nullptr) < 0)
        return out;
    const int video = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    const int audio = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (video < 0)
        return out;
    const auto open = [&](int index) {
        AVCodecContext *ctx = avcodec_alloc_context3(avcodec_find_decoder(fmt->streams[index]->codecpar->codec_id));
        avcodec_parameters_to_context(ctx, fmt->streams[index]->codecpar);
        ctx->thread_count = 1;
        avcodec_open2(ctx, nullptr, nullptr);
        return ctx;
    };
    AVCodecContext *vctx = open(video);
    AVCodecContext *actx = audio >= 0 ? open(audio) : nullptr;
    out.width = vctx->width;
    out.height = vctx->height;
    out.codec = QString::fromLatin1(vctx->codec->name);
    out.hasAudio = audio >= 0;
    if (actx)
        out.audioRate = actx->sample_rate;

    AVPacket *pkt = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    const auto drain = [&](AVCodecContext *ctx, bool isVideo) {
        while (avcodec_receive_frame(ctx, frame) == 0) {
            if (isVideo) {
                QCryptographicHash h(QCryptographicHash::Sha1);
                for (int p = 0; p < 4 && frame->data[p]; ++p) {
                    const int w = p == 0 ? frame->width : (frame->width + 1) / 2;
                    const int hgt = p == 0 ? frame->height : (frame->height + 1) / 2;
                    if (frame->format == AV_PIX_FMT_PAL8 && p > 0) {
                        h.addData(QByteArrayView(reinterpret_cast<const char *>(frame->data[p]), 1024));
                        continue;
                    }
                    const int pw = frame->format == AV_PIX_FMT_PAL8 ? frame->width : w;
                    const int ph = frame->format == AV_PIX_FMT_PAL8 ? frame->height : hgt;
                    for (int y = 0; y < ph; ++y)
                        h.addData(QByteArrayView(reinterpret_cast<const char *>(frame->data[p] + y * frame->linesize[p]), pw));
                }
                out.hashes << h.result();
                out.ptsInFrames << av_rescale_q(frame->best_effort_timestamp, fmt->streams[video]->time_base, AVRational{1, fps});
            } else {
                out.audioSamples += frame->nb_samples;
            }
            av_frame_unref(frame);
        }
    };
    while (av_read_frame(fmt, pkt) >= 0) {
        AVCodecContext *ctx = pkt->stream_index == video ? vctx : pkt->stream_index == audio ? actx : nullptr;
        if (ctx) {
            avcodec_send_packet(ctx, pkt);
            drain(ctx, ctx == vctx);
        }
        av_packet_unref(pkt);
    }
    avcodec_send_packet(vctx, nullptr);
    drain(vctx, true);
    if (actx) {
        avcodec_send_packet(actx, nullptr);
        drain(actx, false);
    }
    av_frame_free(&frame);
    av_packet_free(&pkt);
    avcodec_free_context(&vctx);
    avcodec_free_context(&actx);
    avformat_close_input(&fmt);
    return out;
}

}

class TestOfflineRender : public QObject {
    Q_OBJECT

private:
    OfflineJob job(const QString &name, const QString &format, int fps, bool deterministic, bool audio)
    {
        OfflineJob j;
        j.take = m_take;
        ComposeGraph graph;
        ComposeDefaults::buildGraph(graph, *m_take);
        const int exportNode = graph.firstOfType(QStringLiteral("Export"))->id;
        graph.setParamSilently(exportNode, QStringLiteral("format"), format);
        graph.setParamSilently(exportNode, QStringLiteral("width"), 320);
        graph.setParamSilently(exportNode, QStringLiteral("height"), 180);
        graph.setParamSilently(exportNode, QStringLiteral("fps"), fps);
        graph.setParamSilently(exportNode, QStringLiteral("deterministic"), deterministic);
        j.plan = ComposePlan::fromGraph(graph, *m_take);
        if (!audio)
            j.plan.audio = {};
        j.outputPath = m_dir->filePath(name);
        j.encoder = QStringLiteral("software");
        return j;
    }

    std::unique_ptr<QTemporaryDir> m_dir;
    std::shared_ptr<ComposeTake> m_take;
    std::unique_ptr<QOffscreenSurface> m_surface;
    bool m_haveGL = false;

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        QVERIFY(ComposeFixture::writeFullTake(m_dir->path()));
        const auto take = ComposeTake::load(m_dir->path());
        QVERIFY(take);
        m_take = std::make_shared<ComposeTake>(*take);
        m_surface = ComposeRenderer::createSurface();
        // A valid QOffscreenSurface does not mean a context can be made on it: on a machine with
        // no GL the surface still comes back valid and every render then fails with "No OpenGL
        // context is available for rendering". ComposeRenderer::isValid() creates the context, so
        // it is the probe that actually answers the question. Recorded rather than skipped here,
        // so the tests that need no GL still run.
        ComposeRenderer probe;
        probe.useSurface(m_surface.get());
        m_haveGL = m_surface->isValid() && probe.isValid();
    }

    void frameMath()
    {
        QCOMPARE(OfflineRenderer::frameCount(3'000'000'000, 30), qint64(90));
        QCOMPARE(OfflineRenderer::frameCount(3'000'000'000, 60), qint64(180));
        QCOMPARE(OfflineRenderer::frameCount(1'000, 30), qint64(1));
        QCOMPARE(OfflineRenderer::frameTimeNs(1, 30), qint64(33'333'333));
        QCOMPARE(OfflineRenderer::frameTimeNs(90, 30), qint64(3'000'000'000));
        QCOMPARE(OfflineRenderer::frameTimeNs(1, 30000, 1001), qint64(33'366'666));
    }

    void mp4IsReproducibleWithExactFramesAndPts_data()
    {
        QTest::addColumn<int>("fps");
        QTest::newRow("30") << 30;
        QTest::newRow("60") << 60;
    }

    void mp4IsReproducibleWithExactFramesAndPts()
    {
        if (!m_haveGL)
            QSKIP("No OpenGL context available in this environment");
        QFETCH(int, fps);
        std::atomic_bool cancel{false};
        OfflineRenderer renderer;
        const OfflineResult a = renderer.run(job(QStringLiteral("a.mp4"), QStringLiteral("mp4"), fps, true, true), m_surface.get(), cancel, {});
        QVERIFY2(a.ok, qPrintable(a.error));
        const OfflineResult b = renderer.run(job(QStringLiteral("b.mp4"), QStringLiteral("mp4"), fps, true, true), m_surface.get(), cancel, {});
        QVERIFY2(b.ok, qPrintable(b.error));
        QCOMPARE(a.frames, qint64(3 * fps));

        const Decoded da = decode(m_dir->filePath(QStringLiteral("a.mp4")), fps);
        const Decoded db = decode(m_dir->filePath(QStringLiteral("b.mp4")), fps);
        QCOMPARE(da.hashes.size(), 3 * fps);
        QCOMPARE(da.hashes, db.hashes);
        QCOMPARE(da.width, 320);
        QCOMPARE(da.height, 180);
        for (int i = 0; i < da.ptsInFrames.size(); ++i)
            QCOMPARE(da.ptsInFrames[i], qint64(i));
        QCOMPARE(da.ptsInFrames, db.ptsInFrames);
        QVERIFY(da.hashes.first() != da.hashes.last());
        QVERIFY(da.hasAudio);
        QCOMPARE(da.audioRate, 48000);
        QVERIFY(std::abs(da.audioSamples - 3 * 48000) <= 2048);
        QCOMPARE(decode(m_dir->filePath(QStringLiteral("b.mp4")), fps).audioSamples, da.audioSamples);
    }

    void videoOnlyWhenNoAudioPlanned()
    {
        if (!m_haveGL)
            QSKIP("No OpenGL context available in this environment");
        std::atomic_bool cancel{false};
        OfflineRenderer renderer;
        const OfflineResult r = renderer.run(job(QStringLiteral("silent.mp4"), QStringLiteral("mp4"), 30, true, false), m_surface.get(), cancel, {});
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(!decode(m_dir->filePath(QStringLiteral("silent.mp4")), 30).hasAudio);
    }

    void cancelMidExportRemovesPartialFile()
    {
        if (!m_haveGL)
            QSKIP("No OpenGL context available in this environment");
        std::atomic_bool cancel{false};
        OfflineRenderer renderer;
        OfflineJob j = job(QStringLiteral("cancelled.mp4"), QStringLiteral("mp4"), 30, true, true);
        const OfflineResult r = renderer.run(j, m_surface.get(), cancel, [&](double f) {
            if (f > 0.3)
                cancel = true;
        });
        QVERIFY(!r.ok);
        QVERIFY(r.cancelled);
        QVERIFY(!QFile::exists(j.outputPath));
    }

    void gifHasCappedFrameCount()
    {
        if (!m_haveGL)
            QSKIP("No OpenGL context available in this environment");
        std::atomic_bool cancel{false};
        OfflineRenderer renderer;
        OfflineJob j = job(QStringLiteral("clip.gif"), QStringLiteral("gif"), 60, false, true);
        const OfflineResult r = renderer.run(j, m_surface.get(), cancel, {});
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.frames, qint64(90));
        QFile f(j.outputPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.read(6), QByteArray("GIF89a"));
        f.close();
        const Decoded d = decode(j.outputPath, 30);
        QCOMPARE(d.codec, QStringLiteral("gif"));
        QCOMPARE(d.hashes.size(), 90);
        QCOMPARE(d.width, 320);
        QVERIFY(!d.hasAudio);

        OfflineJob once = j;
        once.plan.exportSettings.gifLoop = false;
        once.outputPath = m_dir->filePath(QStringLiteral("once.gif"));
        QVERIFY(renderer.run(once, m_surface.get(), cancel, {}).ok);
        QFile looping(j.outputPath);
        QFile single(once.outputPath);
        QVERIFY(looping.open(QIODevice::ReadOnly) && single.open(QIODevice::ReadOnly));
        QVERIFY(looping.readAll().contains("NETSCAPE2.0"));
        QVERIFY(!single.readAll().contains("NETSCAPE2.0"));
    }

    void pipAndKeystrokesDrawIntoTheFrame()
    {
        if (!m_haveGL)
            QSKIP("No OpenGL context available in this environment");
        OfflineJob j = job(QStringLiteral("unused.mp4"), QStringLiteral("mp4"), 30, true, false);
        ComposeRenderer r;
        r.useSurface(m_surface.get());
        r.setTake(m_take);
        const QSize size(640, 360);
        const auto render = [&](const ComposePlan &plan, qint64 t) {
            r.setPlan(plan);
            [&] { QVERIFY(r.renderFrame(t, size)); }();
            return r.image();
        };
        QVERIFY(j.plan.layers.size() == 2 && j.plan.layers.at(1).pip);

        const QImage withPip = render(j.plan, 1'000'000'000);
        QCOMPARE(render(j.plan, 1'000'000'000), withPip);
        ComposePlan noPip = j.plan;
        noPip.layers.removeLast();
        const QImage without = render(noPip, 1'000'000'000);
        QVERIFY(withPip != without);
        const QPoint inPip(int(0.75 * size.width()), int(0.75 * size.height()));
        QVERIFY(withPip.pixelColor(inPip) != without.pixelColor(inPip));

        ComposePlan keys = j.plan;
        keys.keystrokes = KeystrokeStyle();
        const QImage typed = render(keys, 600'000'000);
        QVERIFY(typed != render(j.plan, 600'000'000));
        QCOMPARE(typed, render(keys, 600'000'000));
        QCOMPARE(render(keys, 2'900'000'000), render(j.plan, 2'900'000'000));    // label long gone
    }

    void exporterRunsOnWorkerAndCancels()
    {
        if (!m_haveGL)
            QSKIP("No OpenGL context available in this environment");
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        OfflineJob j = job(QStringLiteral("threaded.mp4"), QStringLiteral("mp4"), 30, true, true);
        QVERIFY(exporter.start(j));
        QVERIFY(exporter.isRunning());
        QVERIFY(!exporter.start(j));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 30000);
        auto r = finished.takeFirst().at(0).value<OfflineResult>();
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(QFileInfo(j.outputPath).size() > 0);
        QVERIFY(!exporter.isRunning());

        OfflineJob big = job(QStringLiteral("big.mp4"), QStringLiteral("mp4"), 60, true, true);
        big.plan.exportSettings.width = 1280;
        big.plan.exportSettings.height = 720;
        QSignalSpy progress(&exporter, &Exporter::progress);
        QVERIFY(exporter.start(big));
        QTRY_VERIFY_WITH_TIMEOUT(!progress.isEmpty(), 30000);
        exporter.cancel();
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 30000);
        r = finished.takeFirst().at(0).value<OfflineResult>();
        QVERIFY(r.cancelled);
        QVERIFY(!QFile::exists(big.outputPath));
    }
};

QTEST_MAIN(TestOfflineRender)
#include "test_offline_render.moc"
