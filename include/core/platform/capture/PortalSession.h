#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

/// The xdg-desktop-portal ScreenCast handshake: CreateSession, SelectSources, Start and
/// OpenPipeWireRemote, with the portal's restore token remembered through ScreenCapturePersist.
class PortalSession : public QObject {
    Q_OBJECT

public:
    enum CursorMode : uint { CursorHidden = 1, CursorEmbedded = 2, CursorMetadata = 4 };
    enum SourceType : uint { Monitor = 1, Window = 2, Any = 3 };

    struct Options {
        uint    sourceTypes = Monitor;
        uint    cursorMode  = CursorEmbedded;
        /// Keys the stored restore token; empty never restores or stores one.
        QString captureId;
        /// Skips the stored token so the picker always appears (the token is still renewed).
        bool    forcePick   = false;
        /// Stop after Start instead of opening the PipeWire remote.
        bool    pickOnly    = false;
    };

    explicit PortalSession(QObject *parent = nullptr);
    ~PortalSession() override;

    static bool isAvailable();
    /// Bitmask of CursorMode values the portal offers; 0 when it is unreachable.
    static uint availableCursorModes();
    /// Bitmask of SourceType values the portal offers; 0 when it is unreachable.
    static uint availableSourceTypes();

    /// False when the portal is unreachable or CreateSession fails; later failures come as signals.
    bool start(const Options &options);
    /// Closes the portal session and drops any handshake in flight.
    void close();
    bool isPending() const { return m_state == State::CreatingSession || m_state == State::SelectingSources
                                    || m_state == State::Starting; }
    bool isOpen() const { return !m_sessionHandle.isEmpty(); }

signals:
    /// After the picker completes. `ok` is false when the user cancelled or a step failed.
    void configured(bool ok, const QString &restoreToken);
    /// The caller owns `fd`.
    void streamReady(int fd, quint32 nodeId);
    void streamFailed(const QString &message);

private slots:
    void onCreateSessionResponse(uint response, QVariantMap results);
    void onSelectSourcesResponse(uint response, QVariantMap results);
    void onStartResponse(uint response, QVariantMap results);

private:
    enum class State { Idle, CreatingSession, SelectingSources, Starting, Started };

    State   m_state = State::Idle;
    Options m_options;
    QString m_sessionHandle;
};
