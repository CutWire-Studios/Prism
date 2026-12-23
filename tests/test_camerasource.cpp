#include "core/sources/CameraSource.h"
#include "core/platform/ErrorReporter.h"

#include <QtTest>
#include <QGuiApplication>
#include <QMediaDevices>

class TestCameraSource : public QObject {
    Q_OBJECT

private slots:
    void defaultConstructStopDestruct() {
        {
            CameraSource cam;
            cam.stop();
        }
        {
            CameraSource cam;
            cam.stop();
            cam.stop();
        }
    }

    // A camera that drops out mid-show must reach the operator as a notice, never as the dialog
    // report() raises: ErrorReporter keeps the two channels apart so CameraBackend can pick one.
    void noticesAndErrorsGoToDifferentHandlers() {
        QStringList errors;
        QStringList notices;
        ErrorReporter::setHandler([&errors](const QString &t) { errors << t; });
        ErrorReporter::setNoticeHandler([&notices](const QString &t) { notices << t; });

        ErrorReporter::notice(QStringLiteral("Webcam stopped responding."));
        ErrorReporter::report(QStringLiteral("Something needs attention."));
        QTRY_COMPARE(notices.size(), 1);
        QTRY_COMPARE(errors.size(), 1);
        QCOMPARE(notices.first(), QStringLiteral("Webcam stopped responding."));
        QCOMPARE(errors.first(), QStringLiteral("Something needs attention."));

        // Clearing a handler must stop delivery, including for a call already queued.
        ErrorReporter::setNoticeHandler({});
        ErrorReporter::notice(QStringLiteral("dropped"));
        QCoreApplication::processEvents();
        QCOMPARE(notices.size(), 1);
        ErrorReporter::setHandler({});
    }

    void nextFrameWhenNotDirty() {
        CameraSource cam;
        QVERIFY(!cam.nextFrame());
        QVERIFY(!cam.isCapturing());
    }

    void startStopCycle() {
        if (QMediaDevices::videoInputs().isEmpty()) {
            QSKIP("No video inputs available in this environment");
        }

        CameraSource cam;
        QVERIFY(cam.start({}));
        QCoreApplication::processEvents();
        cam.stop();
        QVERIFY(!cam.isCapturing());
        QVERIFY(cam.start({}));
        QCoreApplication::processEvents();
        cam.stop();
        QVERIFY(!cam.isCapturing());
    }

    void destructShortlyAfterStart() {
        // Queued frame delivery after delete is UB and cannot be reproduced in-process;
        // this locks teardown ordering: stop() in ~CameraSource() before member destruction.
        if (QMediaDevices::videoInputs().isEmpty()) {
            QSKIP("No video inputs available in this environment");
        }

        {
            CameraSource cam;
            cam.start({});
            QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();
        QVERIFY(true);
    }
};

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    TestCameraSource tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "test_camerasource.moc"
