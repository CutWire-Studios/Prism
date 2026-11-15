#include "app/editor/WorkspaceStore.h"

#include <QtTest>
#include <QSettings>

class TestWorkspaces : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("PrismTest"));
        QCoreApplication::setApplicationName(QStringLiteral("test_workspaces"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings().clear();
    }

    void presetsAreSortedByOrder()
    {
        WorkspaceStore store;
        const QVariantList all = store.workspaces();
        QVERIFY(all.size() >= 2);
        QCOMPARE(all.at(0).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("live"));
        QCOMPARE(all.at(1).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("record"));
        int previous = -1;
        for (const QVariant &v : all) {
            const QVariantMap ws = v.toMap();
            if (!ws.value(QStringLiteral("builtin")).toBool())
                continue;
            QVERIFY(ws.value(QStringLiteral("order")).toInt() >= previous);
            previous = ws.value(QStringLiteral("order")).toInt();
        }
    }

    void liveStaysTheDefault()
    {
        QSettings().clear();
        WorkspaceStore store;
        QCOMPARE(store.activeId(), QStringLiteral("live"));
    }

    void recordWorkspaceValidatesAndHoldsItsPanels()
    {
        WorkspaceStore store;
        const QVariantMap record = store.workspace(QStringLiteral("record"));
        QVERIFY(!record.isEmpty());
        QCOMPARE(store.validate(record), QString());
        for (const char *panel : {"capture", "recordPreview", "takes", "permissions"})
            QCOMPARE(store.workspaceWithPanel(QLatin1String(panel)), QStringLiteral("record"));
        QCOMPARE(store.workspaceWithPanel(QStringLiteral("nodeGraph")), QStringLiteral("live"));
    }

    void composeWorkspaceValidatesAndHoldsItsPanels()
    {
        WorkspaceStore store;
        const QVariantList all = store.workspaces();
        QVERIFY(all.size() >= 3);
        QCOMPARE(all.at(2).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("compose"));
        const QVariantMap compose = store.workspace(QStringLiteral("compose"));
        QCOMPARE(store.validate(compose), QString());
        for (const char *panel : {"composeGraph", "composePreview", "timeStrip", "composeInspector", "exportQueue"})
            QCOMPARE(store.workspaceWithPanel(QLatin1String(panel)), QStringLiteral("compose"));
    }

    void newPanelTypesAreOffered()
    {
        WorkspaceStore store;
        QStringList types;
        for (const QVariant &v : store.panelTypes())
            types << v.toMap().value(QStringLiteral("type")).toString();
        for (const char *panel : {"capture", "recordPreview", "takes", "permissions"})
            QVERIFY(types.contains(QLatin1String(panel)));
    }
};

QTEST_MAIN(TestWorkspaces)
#include "test_workspaces.moc"
