#pragma once

#include <QAbstractListModel>
#include <QSet>
#include <QString>
#include <QThread>
#include <QtQml/qqmlregistration.h>

/// The takes in the takes folder, newest first.
class TakeModel : public QAbstractListModel {
    Q_OBJECT
    QML_NAMED_ELEMENT(Takes)
    QML_SINGLETON

    Q_PROPERTY(QString directory READ directory WRITE setDirectory NOTIFY directoryChanged)

public:
    enum Role { NameRole = Qt::UserRole + 1, PathRole, CreatedRole, DurationMsRole, WarningsRole, RecoveredRole, RecoveringRole };
    Q_ENUM(Role)

    explicit TakeModel(QObject *parent = nullptr);
    ~TakeModel() override;

    QString directory() const { return m_directory; }
    void setDirectory(const QString &dir);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void refresh();
    /// Renames the take's folder, keeping its date prefix. False if the name is taken or empty.
    Q_INVOKABLE bool rename(int row, const QString &name);
    Q_INVOKABLE void reveal(int row) const;
    /// Moves the folder to the trash.
    Q_INVOKABLE bool remove(int row);

signals:
    void directoryChanged();

private:
    struct Row {
        QString name;
        QString path;
        QString created;
        qint64 durationMs = 0;
        int warnings = 0;
        bool recovered = false;
        bool recovering = false;
    };

    void recoverUnfinished();

    QString m_directory;
    QList<Row> m_rows;
    QSet<QString> m_recoveryTried;
    QThread *m_recovery = nullptr;
};
