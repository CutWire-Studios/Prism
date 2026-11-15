#include "app/recording/VideoEncoder.h"

extern "C" {
#include <libavformat/avformat.h>
}

#include <QtTest>
#include <QTemporaryDir>

class TestVideoEncoder : public QObject {
    Q_OBJECT

private slots:
    void explicitPtsAndFrameCount() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("out.mkv"));
        const int fps = 25;
        const QList<qint64> pts = {0, 1, 2, 3, 4, 6, 7, 8, 9, 12};

        VideoEncoder encoder;
        VideoEncoder::Config config;
        config.outputPath = path;
        config.width = 320;
        config.height = 180;
        config.fps = fps;
        config.encoder = QStringLiteral("software");
        QVERIFY(encoder.open(config));
        QVERIFY(encoder.isOpen());

        for (int i = 0; i < pts.size(); ++i) {
            QImage img(320, 180, QImage::Format_RGB888);
            img.fill(QColor(i * 25, 255 - i * 25, 128));
            QVERIFY(encoder.submitFrame(img, pts[i]));
        }
        QCOMPARE(encoder.frameCount(), pts.size());
        QCOMPARE(encoder.close(), int(pts.size()));
        QVERIFY(!encoder.isOpen());

        AVFormatContext *fmt = nullptr;
        const QByteArray utf8 = path.toUtf8();
        QVERIFY(avformat_open_input(&fmt, utf8.constData(), nullptr, nullptr) == 0);
        QVERIFY(avformat_find_stream_info(fmt, nullptr) >= 0);
        QCOMPARE(int(fmt->nb_streams), 1);
        const AVStream *stream = fmt->streams[0];
        QCOMPARE(stream->codecpar->width, 320);
        QCOMPARE(stream->codecpar->height, 180);

        QList<qint64> got;
        AVPacket *packet = av_packet_alloc();
        while (av_read_frame(fmt, packet) >= 0) {
            got.append(av_rescale_q(packet->pts, stream->time_base, AVRational{1, fps}));
            av_packet_unref(packet);
        }
        av_packet_free(&packet);
        avformat_close_input(&fmt);

        std::sort(got.begin(), got.end());
        QCOMPARE(got, pts);
    }

    void zeroFramesReportsZero() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        VideoEncoder encoder;
        VideoEncoder::Config config;
        config.outputPath = dir.filePath(QStringLiteral("empty.mkv"));
        config.encoder = QStringLiteral("software");
        QVERIFY(encoder.open(config));
        QCOMPARE(encoder.close(), 0);
    }
};

QTEST_MAIN(TestVideoEncoder)
#include "test_videoencoder.moc"
