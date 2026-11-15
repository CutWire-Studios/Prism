#include "core/platform/capture/PortalSession.h"
#include "core/sources/ScreenCapturePersist.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QDebug>
#include <QRandomGenerator>

#include <unistd.h>

namespace {

constexpr const char *PORTAL_SERVICE   = "org.freedesktop.portal.Desktop";
constexpr const char *PORTAL_PATH      = "/org/freedesktop/portal/desktop";
constexpr const char *SCREENCAST_IFACE = "org.freedesktop.portal.ScreenCast";
constexpr const char *REQUEST_IFACE    = "org.freedesktop.portal.Request";
constexpr const char *SESSION_IFACE    = "org.freedesktop.portal.Session";

QString makeToken(const QString &prefix)
{
    return QStringLiteral("%1_%2").arg(prefix).arg(QRandomGenerator::global()->generate());
}

QString senderName()
{
    return QDBusConnection::sessionBus().baseService().mid(1).replace('.', '_');
}

QString requestPath(const QString &token)
{
    return QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(senderName(), token);
}

// Values inside a portal a{sv} results dict can arrive either as plain QVariants
// or wrapped in a QDBusVariant; unwrap both cases to a string.
QString dbusResultString(const QVariant &v)
{
    if (v.canConvert<QDBusVariant>())
        return v.value<QDBusVariant>().variant().toString();
    return v.toString();
}

uint portalProperty(const char *name)
{
    QDBusInterface iface(PORTAL_SERVICE, PORTAL_PATH, SCREENCAST_IFACE, QDBusConnection::sessionBus());
    if (!iface.isValid())
        return 0;
    return iface.property(name).toUInt();
}

}

PortalSession::PortalSession(QObject *parent)
    : QObject(parent)
{
}

PortalSession::~PortalSession()
{
    close();
}

bool PortalSession::isAvailable()
{
    QDBusInterface iface(PORTAL_SERVICE, PORTAL_PATH, SCREENCAST_IFACE, QDBusConnection::sessionBus());
    return iface.isValid();
}

uint PortalSession::availableCursorModes()
{
    return portalProperty("AvailableCursorModes");
}

uint PortalSession::availableSourceTypes()
{
    return portalProperty("AvailableSourceTypes");
}

bool PortalSession::start(const Options &options)
{
    if (m_state != State::Idle || !m_sessionHandle.isEmpty())
        close();

    m_options = options;

    const QString reqToken = makeToken("req");
    const QString sesToken = makeToken("ses");
    const QString reqPath = requestPath(reqToken);

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(PORTAL_SERVICE, reqPath, REQUEST_IFACE, "Response",
                this, SLOT(onCreateSessionResponse(uint,QVariantMap)));

    QDBusInterface iface(PORTAL_SERVICE, PORTAL_PATH, SCREENCAST_IFACE, bus);
    if (!iface.isValid()) {
        qWarning() << "PortalSession: org.freedesktop.portal.ScreenCast not available";
        bus.disconnect(PORTAL_SERVICE, reqPath, REQUEST_IFACE, "Response",
                       this, SLOT(onCreateSessionResponse(uint,QVariantMap)));
        return false;
    }

    QVariantMap opts;
    opts["handle_token"]         = reqToken;
    opts["session_handle_token"] = sesToken;

    QDBusMessage reply = iface.call("CreateSession", opts);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qWarning() << "PortalSession: CreateSession error:" << reply.errorMessage();
        bus.disconnect(PORTAL_SERVICE, reqPath, REQUEST_IFACE, "Response",
                       this, SLOT(onCreateSessionResponse(uint,QVariantMap)));
        return false;
    }

    qDebug() << "PortalSession: CreateSession sent — awaiting portal picker…";
    m_state = State::CreatingSession;
    return true;
}

void PortalSession::close()
{
    if (!m_sessionHandle.isEmpty()) {
        QDBusInterface session(PORTAL_SERVICE, m_sessionHandle, SESSION_IFACE,
                               QDBusConnection::sessionBus());
        session.call("Close");
        m_sessionHandle.clear();
    }
    m_state = State::Idle;
}

void PortalSession::onCreateSessionResponse(uint response, QVariantMap results)
{
    if (response != 0) {
        qWarning() << "PortalSession: CreateSession rejected (code" << response << ")";
        m_state = State::Idle;
        emit configured(false, {});
        return;
    }

    m_sessionHandle = results.value("session_handle").toString();

    const QString reqToken = makeToken("req");
    const QString reqPath = requestPath(reqToken);

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(PORTAL_SERVICE, reqPath, REQUEST_IFACE, "Response",
                this, SLOT(onSelectSourcesResponse(uint,QVariantMap)));

    QVariantMap opts;
    opts["handle_token"] = reqToken;
    opts["types"]        = m_options.sourceTypes;
    opts["multiple"]     = false;
    opts["cursor_mode"]  = m_options.cursorMode;
    // Ask the portal to remember this selection until the app revokes it.
    opts["persist_mode"] = uint(2);
    if (!m_options.forcePick && !m_options.captureId.isEmpty()) {
        const QString token = ScreenCapturePersist::restoreToken(m_options.captureId);
        qDebug() << "PortalSession: SelectSources — captureId" << m_options.captureId
                 << "restore_token" << (token.isEmpty() ? "<none>" : "<restoring>");
        if (!token.isEmpty())
            opts["restore_token"] = token;
    }

    QDBusInterface iface(PORTAL_SERVICE, PORTAL_PATH, SCREENCAST_IFACE, bus);
    QDBusMessage reply = iface.call("SelectSources",
                                    QVariant::fromValue(QDBusObjectPath(m_sessionHandle)),
                                    opts);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qWarning() << "PortalSession: SelectSources error:" << reply.errorMessage();
        m_state = State::Idle;
        emit configured(false, {});
        return;
    }

    m_state = State::SelectingSources;
}

void PortalSession::onSelectSourcesResponse(uint response, QVariantMap)
{
    if (response != 0) {
        qWarning() << "PortalSession: SelectSources rejected (code" << response << ")";
        m_state = State::Idle;
        emit configured(false, {});
        return;
    }

    const QString reqToken = makeToken("req");
    const QString reqPath = requestPath(reqToken);

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(PORTAL_SERVICE, reqPath, REQUEST_IFACE, "Response",
                this, SLOT(onStartResponse(uint,QVariantMap)));

    QVariantMap opts;
    opts["handle_token"] = reqToken;

    QDBusInterface iface(PORTAL_SERVICE, PORTAL_PATH, SCREENCAST_IFACE, bus);
    QDBusMessage reply = iface.call("Start",
                                    QVariant::fromValue(QDBusObjectPath(m_sessionHandle)),
                                    QString(),
                                    opts);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qWarning() << "PortalSession: Start error:" << reply.errorMessage();
        m_state = State::Idle;
        emit configured(false, {});
        return;
    }

    m_state = State::Starting;
}

void PortalSession::onStartResponse(uint response, QVariantMap results)
{
    if (response != 0) {
        qWarning() << "PortalSession: Start rejected (code" << response << ")";
        m_state = State::Idle;
        emit configured(false, {});
        return;
    }

    // The portal returns a fresh restore token whenever it grants (or renews)
    // persistence. Remember it so future captures of this source restore the
    // same selection without prompting.
    const QString restoreToken = dbusResultString(results.value(QStringLiteral("restore_token")));
    qDebug() << "PortalSession: Start ok — captureId" << m_options.captureId
             << "restore_token" << (restoreToken.isEmpty() ? "<empty>" : "<received>")
             << "result keys" << results.keys();
    if (!restoreToken.isEmpty())
        ScreenCapturePersist::setRestoreToken(m_options.captureId, restoreToken);
    m_state = State::Started;
    emit configured(true, restoreToken);

    // configured() may have closed the session (pick-only runs).
    if (m_state != State::Started || m_options.pickOnly)
        return;

    uint32_t nodeId = 0;
    if (results.contains("streams")) {
        const QDBusArgument &arg = results["streams"].value<QDBusArgument>();
        arg.beginArray();
        if (!arg.atEnd()) {
            uint id;
            QVariantMap props;
            arg.beginStructure();
            arg >> id >> props;
            arg.endStructure();
            nodeId = id;
        }
        arg.endArray();
    }

    QDBusInterface iface(PORTAL_SERVICE, PORTAL_PATH, SCREENCAST_IFACE,
                         QDBusConnection::sessionBus());
    QDBusMessage reply = iface.call("OpenPipeWireRemote",
                                    QVariant::fromValue(QDBusObjectPath(m_sessionHandle)),
                                    QVariantMap{});
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qWarning() << "PortalSession: OpenPipeWireRemote error:" << reply.errorMessage();
        m_state = State::Idle;
        emit streamFailed(reply.errorMessage());
        return;
    }

    QDBusUnixFileDescriptor ufd = reply.arguments().first().value<QDBusUnixFileDescriptor>();
    emit streamReady(dup(ufd.fileDescriptor()), nodeId);
}
