#include "app/take/JsonlLog.h"

#include <QJsonDocument>

bool JsonlWriter::open(const QString &path)
{
    close();
    m_file.setFileName(path);
    return m_file.open(QIODevice::WriteOnly | QIODevice::Append);
}

bool JsonlWriter::append(const QJsonObject &object)
{
    if (!m_file.isOpen())
        return false;
    QByteArray line = QJsonDocument(object).toJson(QJsonDocument::Compact);
    line.append('\n');
    if (m_file.write(line) != line.size())
        return false;
    return m_file.flush();
}

void JsonlWriter::close()
{
    if (m_file.isOpen())
        m_file.close();
}

QList<QJsonObject> JsonlReader::readAll(const QString &path)
{
    QList<QJsonObject> out;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const QByteArray data = file.readAll();
    qsizetype pos = 0;
    while (pos < data.size()) {
        qsizetype end = data.indexOf('\n', pos);
        if (end < 0)
            end = data.size();
        const QByteArray line = data.mid(pos, end - pos).trimmed();
        pos = end + 1;
        if (line.isEmpty())
            continue;
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (doc.isObject())
            out.append(doc.object());
    }
    return out;
}
