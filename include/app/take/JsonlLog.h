#pragma once

#include <QFile>
#include <QJsonObject>
#include <QList>
#include <QString>

/// Appends one compact JSON object per line and flushes each, so a crash loses at most the line
/// being written.
class JsonlWriter {
public:
    JsonlWriter() = default;

    bool open(const QString &path);
    bool isOpen() const { return m_file.isOpen(); }
    bool append(const QJsonObject &object);
    void close();

private:
    QFile m_file;
};

class JsonlReader {
public:
    /// Every parseable line in order. A truncated or invalid final line (a crash mid-write) is
    /// dropped; so is any other line that is not a JSON object.
    static QList<QJsonObject> readAll(const QString &path);
};
