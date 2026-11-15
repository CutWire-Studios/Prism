#pragma once

#include "app/compose/Exporter.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class ComposeGraphController;
class QJSEngine;
class QQmlEngine;

/// The Compose workspace's export jobs. Each job snapshots the take and graph when it is queued,
/// so later edits do not change it; jobs run one at a time on a worker thread.
class ExportQueue : public QAbstractListModel {
    Q_OBJECT
    QML_NAMED_ELEMENT(ExportQueue)
    QML_SINGLETON

    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, PathRole, StateRole, ProgressRole, EtaMsRole, ErrorRole };

    explicit ExportQueue(QObject *parent = nullptr);
    ~ExportQueue() override;

    static ExportQueue *instance();
    static ExportQueue *create(QQmlEngine *engine, QJSEngine *jsEngine);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool busy() const { return m_running >= 0; }
    QString lastError() const { return m_lastError; }

    /// `<take>/exports/<name>.<mp4|gif>` for the open take and its Export node's format.
    Q_INVOKABLE QString defaultPath(const QString &name = {}) const;
    Q_INVOKABLE QUrl defaultUrl(const QString &name = {}) const;
    /// Queues the open take's current graph. A path without the format's extension gets it.
    Q_INVOKABLE bool enqueue(const QString &outputPath);
    Q_INVOKABLE bool enqueueFrom(ComposeGraphController *controller, const QString &outputPath);
    /// Stops a running job, or drops a queued one.
    Q_INVOKABLE void cancel(int id);
    Q_INVOKABLE void remove(int id);
    Q_INVOKABLE void clearFinished();
    /// Opens the folder holding the job's output.
    Q_INVOKABLE void reveal(int id);

signals:
    void busyChanged();
    void errorChanged();

private:
    struct Entry {
        int id = 0;
        QString name;
        OfflineJob job;
        QString state = QStringLiteral("queued");     // queued, running, done, failed or cancelled
        double progress = 0;
        qint64 etaMs = -1;
        QString error;
    };

    int rowOfId(int id) const;
    void startNext();
    void onProgress(double fraction);
    void onFinished(const OfflineResult &result);
    void setError(const QString &message);

    QList<Entry> m_entries;
    Exporter m_exporter;
    QElapsedTimer m_clock;
    int m_nextId = 1;
    int m_running = -1;     // id of the running job, or -1
    QString m_lastError;
};
