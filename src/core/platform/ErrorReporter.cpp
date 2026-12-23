#include "core/platform/ErrorReporter.h"

#include <QCoreApplication>
#include <QDebug>

namespace {
std::function<void(const QString &)> g_handler;
std::function<void(const QString &)> g_noticeHandler;

// Takes the handler by pointer, not by reference: the queued lambda runs long after this returns,
// and it has to read whichever handler is installed then — one cleared at shutdown must not be
// called. The pointed-to object is a namespace static, so it outlives every queued call.
void post(std::function<void(const QString &)> *handler, const QString &message)
{
    if (!*handler || !QCoreApplication::instance())
        return;
    QMetaObject::invokeMethod(QCoreApplication::instance(), [handler, message]() {
        if (*handler)
            (*handler)(message);
    }, Qt::QueuedConnection);
}
}

namespace ErrorReporter {

void setHandler(std::function<void(const QString &)> handler) { g_handler = std::move(handler); }

void report(const QString &message) {
    qWarning().noquote() << message;
    post(&g_handler, message);
}

void setNoticeHandler(std::function<void(const QString &)> handler) {
    g_noticeHandler = std::move(handler);
}

void notice(const QString &message) {
    qInfo().noquote() << message;
    post(&g_noticeHandler, message);
}

} // namespace ErrorReporter
