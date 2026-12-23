#include "core/platform/Diagnostics.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QtTest>

using namespace prism::diagnostics;

class TestDiagnostics : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("Prism"));
        QCoreApplication::setApplicationName(QStringLiteral("PrismTest"));
    }

    void scrubsCredentialsAndKeepsEverythingElse() {
        // Query parameters, JSON fields and bare key=value pairs are the three shapes a secret
        // reaches a log line in.
        QCOMPARE(scrubSecrets(QStringLiteral("wss://relay.example/ws?token=abc123def&room=5")),
                 QStringLiteral("wss://relay.example/ws?token=[removed]&room=5"));
        QCOMPARE(scrubSecrets(QStringLiteral("{\"password\": \"hunter2\"}")),
                 QStringLiteral("{\"password\": \"[removed]\"}"));
        QCOMPARE(scrubSecrets(QStringLiteral("pairing code=193824")),
                 QStringLiteral("pairing code=[removed]"));
        QCOMPARE(scrubSecrets(QStringLiteral("api_key=zzz")), QStringLiteral("api_key=[removed]"));
        QCOMPARE(scrubSecrets(QStringLiteral("Authorization: Bearer xyz")),
                 QStringLiteral("Authorization: [removed] xyz"));

        // Case does not matter, and an ordinary message is left alone.
        QCOMPARE(scrubSecrets(QStringLiteral("TOKEN=Secret")), QStringLiteral("TOKEN=[removed]"));
        const QString plain = QStringLiteral("VideoEncoder: h264_nvenc did not open, trying the next");
        QCOMPARE(scrubSecrets(plain), plain);
    }

    void handlerWritesALogFileAndFeedsTheReport() {
        installMessageHandler();
        const QString path = logFilePath();
        QVERIFY2(!path.isEmpty(), "no log file was opened in test mode");
        QVERIFY(QFileInfo(path).isFile());

        qWarning("test_diagnostics: a marker warning");
        QVERIFY(recentLog().contains(QStringLiteral("a marker warning")));

        // Warnings are flushed as they happen, so the file has it without closing anything.
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
        QVERIFY(QString::fromUtf8(f.readAll()).contains(QStringLiteral("a marker warning")));
    }

    void reportCarriesVersionAndSystemAndScrubsTheLog() {
        installMessageHandler();
        qWarning("test_diagnostics: connecting with token=supersecret");

        const QString text = report();
        QVERIFY(text.contains(QStringLiteral("Prism v")));
        QVERIFY(text.contains(QStringLiteral("OS:")));
        QVERIFY(text.contains(QStringLiteral("Qt:")));
        QVERIFY(text.contains(QStringLiteral("GPU:")));
        QVERIFY(text.contains(QStringLiteral("Recent log:")));
        QVERIFY(text.contains(QStringLiteral("token=[removed]")));
        QVERIFY2(!text.contains(QStringLiteral("supersecret")),
                 "the report leaked a credential from the log");
    }

    void installingTwiceKeepsOneHandler() {
        installMessageHandler();
        const QString first = logFilePath();
        installMessageHandler();
        QCOMPARE(logFilePath(), first);

        // A second install that chained onto itself would duplicate every line from here on.
        qWarning("test_diagnostics: duplicate check");
        const QString log = recentLog();
        QCOMPARE(log.count(QStringLiteral("duplicate check")), 1);
    }
};

QTEST_MAIN(TestDiagnostics)
#include "test_diagnostics.moc"
