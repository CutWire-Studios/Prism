#include <QCameraDevice>
#include "app/AppController.h"

#include "app/bin/MediaThumbnailProvider.h"
#include "app/common/ThumbHelper.h"
#include "app/graph/GraphRuntime.h"
#include "app/mainwindow/DeckController.h"
#include "app/mainwindow/SourceFactory.h"
#include "app/output/FrameCaptureHelper.h"
#include "app/output/OutputHub.h"
#include "app/session/SessionManager.h"
#include "app/show/Scene.h"
#include "app/show/GlobalsModel.h"
#include "app/show/SceneListModel.h"
#include "app/show/SceneThumbnails.h"
#include "app/show/ShowManager.h"
#include "app/show/VenueProfile.h"
#include "core/sources/SharedSourcePool.h"
#include "app/transitions/TransitionController.h"
#include "core/effects/Generators.h"
#include "core/graph/ProcessEffects.h"
#include "core/media/MediaFormats.h"
#include "core/media/MediaProbe.h"
#include "core/media/VideoDecoder.h"
#include "core/project/ProjectPackager.h"
#include "mcp/McpJson.h"
#include "mcp/McpServer.h"
#include "core/platform/ErrorReporter.h"
#include "app/hotkeys/AppShortcuts.h"
#include "app/hotkeys/HotkeyManager.h"
#include "app/common/MainWindowUtils.h"
#include "app/obs/ObsIntegration.h"
#include "app/obs/ObsWebSocketClient.h"
#include "app/recording/RecordingOptions.h"
#include "app/remote/OscServer.h"
#include "app/remote/RemoteControlServer.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <utility>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJSEngine>
#include <QKeySequence>
#include <QUndoStack>
#include <QMediaDevices>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cstring>
#include <functional>
#include <optional>
#include <unordered_set>

AppController *AppController::s_instance = nullptr;

namespace {

constexpr int kMaxRecentSessions = 10;

QString sessionFilter()
{
    return QStringLiteral("CutWire Prism Session (*%1);;All Files (*)")
        .arg(QString::fromUtf8(SessionManager::kSessionExtension));
}

QString projectFilter()
{
    return QStringLiteral("CutWire Prism Project (*%1);;All Files (*)")
        .arg(QString::fromUtf8(ProjectPackager::kExtension));
}

QString mcpKindName(SourceDescriptor::Kind kind)
{
    using K = SourceDescriptor::Kind;
    switch (kind) {
    case K::VideoFile: return QStringLiteral("video");
    case K::Image:     return QStringLiteral("image");
    case K::Slideshow: return QStringLiteral("slideshow");
    case K::Camera:    return QStringLiteral("camera");
    case K::Screen:    return QStringLiteral("screen");
    case K::Canvas:    return QStringLiteral("canvas");
    case K::Window:    return QStringLiteral("window");
    case K::Shader:    return QStringLiteral("shader");
    case K::Ndi:       return QStringLiteral("ndi");
    case K::WebRtc:    return QStringLiteral("webrtc");
    case K::Text:      return QStringLiteral("text");
    case K::Shape:     return QStringLiteral("shape");
    case K::AudioFile: return QStringLiteral("audio");
    case K::SvgTemplate: return QStringLiteral("svg_template");
    case K::Scene:     return QStringLiteral("scene");
    case K::SceneInput: return QStringLiteral("scene_input");
    default: break;
    }
    return QStringLiteral("unknown");
}

QString normalizePanic(const QString &mode)
{
    const QString m = mode.trimmed().toLower();
    if (m == QLatin1String("none") || m.isEmpty())
        return QStringLiteral("none");
    if (m == QLatin1String("blackout"))
        return m;
    if (m == QLatin1String("freeze") || m == QLatin1String("pause"))
        return QStringLiteral("freeze");
    if (m == QLatin1String("stay_tuned") || m == QLatin1String("staytuned"))
        return QStringLiteral("stay_tuned");
    return {};
}

} // namespace

AppController *AppController::instance()
{
    return s_instance;
}

AppController *AppController::create(QQmlEngine *engine, QJSEngine *)
{
    if (!s_instance)
        return nullptr;
    if (engine && !s_instance->m_engine)
        s_instance->setEngine(engine);
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

AppController::AppController(QObject *parent)
    : QObject(parent)
{
    s_instance = this;
    ErrorReporter::setHandler([this](const QString &text) { emit errorOccurred(text); });
    // A notice is shown as a toast: it must never stop a show the way errorOccurred's dialog does.
    ErrorReporter::setNoticeHandler([this](const QString &text) { emit statusMessage(text, 8000); });

    m_compositor = std::make_unique<Compositor>();
    m_venue = std::make_unique<VenueProfile>(VenueProfile::fromSettings());
    m_show = new ShowManager(this);
    applyVenue(*m_venue, false);
    {
        QSettings settings;
        setStandbyStyle(settings.value(QStringLiteral("output/standbyStyle"), QStringLiteral("text")).toString());
        m_compositor->setStandbyText(settings.value(QStringLiteral("output/standbyText")).toString());
    }

    const RecordingOptions recOpts = RecordingOptions::loadSaved();
    m_outputHub = new OutputHub(this);
    m_outputHub->setProgramSource(m_compositor.get());
    m_outputHub->setOutputDir(recOpts.effectiveOutputDir());

    m_obsIntegration = new ObsIntegration(this);
    m_deckController = new DeckController(m_compositor.get(), m_outputHub, this);
    m_deckController->setMeterBank(&m_meterBank);
    m_deckController->setDeviceResolver([this](const QString &logical) { return m_venue->resolveDevice(logical); });
    SharedSourcePool::instance().setDeviceResolver([this](const QString &logical) { return m_venue->resolveDevice(logical); });
    m_hotkeyManager = new HotkeyManager(m_show, this);
    m_sessionManager = new SessionManager(m_show, m_compositor.get(), &m_clipManager, this);
    m_sessionManager->setBpmClock(&m_bpmClock);
    connect(&m_bpmClock, &BpmClock::bpmChanged, this, &AppController::bpmChanged);
    connect(&m_bpmClock, &BpmClock::bpmChanged, this, &AppController::markDirty);
    m_transitionCtrl = new TransitionController(m_compositor.get(), this);
    m_remoteServer = new RemoteControlServer(this, this);
    m_oscServer = new OscServer(this, this);
    connect(m_oscServer, &OscServer::learned, this, &AppController::oscLearned);
    connect(m_oscServer, &OscServer::learnTimedOut, this, &AppController::oscLearnTimedOut);
    m_mcp = new prism::mcp::McpServer(this, this);

    const auto buildSceneOutput = [this](const QString &sceneId) -> std::unique_ptr<MediaSource> {
        const Scene *target = m_show->scene(sceneId);
        if (!target)
            return nullptr;
        ClipGraph *graph = target->graph();
        const NodeId producer = graph->outputSingleProducer();
        if (!producer)
            return nullptr;
        const ClipGraph::ResolvedStream stream = graph->evaluateVideoInput(producer);
        if (stream.layers.isEmpty())
            return nullptr;
        return SourceFactory::buildLayerSource(stream.layers.first(), graph, target->runtime());
    };
    const auto updateSceneOutput = [this](const QString &sceneId, MediaSource *content) {
        const Scene *target = m_show->scene(sceneId);
        if (!target)
            return false;
        ClipGraph *graph = target->graph();
        const NodeId producer = graph->outputSingleProducer();
        if (!producer)
            return false;
        const ClipGraph::ResolvedStream stream = graph->evaluateVideoInput(producer);
        if (stream.layers.isEmpty())
            return false;
        return SourceFactory::updateLayerParams(content, stream.layers.first(), graph);
    };
    SourceFactory::setSceneResolver(buildSceneOutput);
    SourceFactory::setSceneParamUpdater(updateSceneOutput);
    // Outside a post-processed deck a Scene input shows the Live scene, except when Live is the post
    // scene itself (it would only show itself).
    SourceFactory::setSceneInputFallback(
        [this, buildSceneOutput]() -> std::unique_ptr<MediaSource> {
            const QString live = m_show->liveSceneId();
            return live == m_show->postSceneId() ? nullptr : buildSceneOutput(live);
        },
        [this, updateSceneOutput](MediaSource *content) {
            return updateSceneOutput(m_show->liveSceneId(), content);
        });

    m_pushTimer = new QTimer(this);
    m_pushTimer->setSingleShot(true);
    m_pushTimer->setInterval(0);
    connect(m_pushTimer, &QTimer::timeout, this, &AppController::pushDecks);

    m_warnTimer = new QTimer(this);
    m_warnTimer->setSingleShot(true);
    m_warnTimer->setInterval(500);
    connect(m_warnTimer, &QTimer::timeout, this, &AppController::refreshSceneWarnings);

    m_updateTimer = new QTimer(this);
    connect(m_updateTimer, &QTimer::timeout, this, &AppController::onTimerTick);

    m_meterTimer = new QTimer(this);
    m_meterTimer->setTimerType(Qt::PreciseTimer);
    connect(m_meterTimer, &QTimer::timeout, this, &AppController::pollAudioLevels);

    m_autosaveTimer = new QTimer(this);
    connect(m_autosaveTimer, &QTimer::timeout, this, &AppController::performAutosave);

    connectSignals();
}

AppController::~AppController()
{
    shutdown(false);
    delete m_mcp;
    delete m_oscServer;
    delete m_remoteServer;
    delete m_hotkeyManager;
    delete m_transitionCtrl;
    delete m_sessionManager;
    delete m_deckController;
    delete m_outputHub;
    SourceFactory::setSceneResolver({});
    SourceFactory::setSceneParamUpdater({});
    SourceFactory::setSceneInputFallback({}, {});
    delete m_show;
    GraphRuntime::waitForRetiredScripts(2000);
    m_compositor.reset();
    if (s_instance == this) {
        ErrorReporter::setHandler({});
        ErrorReporter::setNoticeHandler({});
        s_instance = nullptr;
    }
}

QString AppController::localPath(const QUrl &url) const
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

void AppController::setEngine(QQmlEngine *engine)
{
    m_engine = engine;
    m_outputHub->setQmlEngine(engine);
    // ── Media library ──
    engine->addImageProvider(QStringLiteral("mediabin"), new MediaThumbnailProvider);
}

// ── Media library ──
void AppController::notifyLibraryChanged()
{
    markDirty();
}

void AppController::connectSignals()
{
    for (Scene *scene : m_show->scenes())
        attachScene(scene);
    connect(m_show, &ShowManager::sceneAdded, this, &AppController::attachScene);
    connect(m_show, &ShowManager::changed, this, &AppController::markDirty);
    connect(m_show, &ShowManager::changed, m_warnTimer, qOverload<>(&QTimer::start));
    connect(m_show, &ShowManager::sceneMetaChanged, this, &AppController::scenesEdited);
    connect(m_show, &ShowManager::scenesReset, this, &AppController::selectedSceneChanged);
    connect(m_hotkeyManager, &HotkeyManager::bindingsChanged, this, &AppController::scenesEdited);
    connect(m_show, &ShowManager::postSceneChanged, this, [this]() {
        m_pushTimer->start();
        emit showChanged();
    });
    connect(m_show, &ShowManager::sceneMetaChanged, this, [this](Scene *scene) {
        if (scene->keepResident() || m_preloads.count(scene->id()) || !m_show->postSceneId().isEmpty())
            m_pushTimer->start();
        if (scene == m_show->liveScene()) {
            applyLiveEndAction();
            m_show->rearmEndTimer();
        }
    });
    connect(m_show->undoStack(), &QUndoStack::canUndoChanged, this, &AppController::showUndoChanged);
    connect(m_show->undoStack(), &QUndoStack::canRedoChanged, this, &AppController::showUndoChanged);
    m_show->model()->setHotkeyLookup([this](const QString &id) { return sceneHotkey(id); });
    m_show->model()->setWarningLookup([this](const QString &id) { return m_sceneWarnings.value(id); });
    connect(m_hotkeyManager, &HotkeyManager::bindingsChanged, m_show->model(), &SceneListModel::refresh);
    connect(m_show, &ShowManager::stagingSceneChanged, this, [this]() {
        if (!m_show->stagingSceneId().isEmpty())
            scheduleThumbnail(Deck::Staging);
    });
    connect(m_show, &ShowManager::liveSceneChanged, this, [this]() { scheduleThumbnail(Deck::Live); });
    connect(m_show, &ShowManager::liveSceneChanged, this, [this]() {
        m_pushTimer->start();
        emit showChanged();
    });
    connect(m_show, &ShowManager::stagingSceneChanged, this, [this]() {
        m_pushTimer->start();
        emit showChanged();
    });
    connect(m_show, &ShowManager::editedSceneChanged, this, [this]() {
        emit showChanged();
        if (m_show->editedSceneId() != m_lastEditedId) {
            m_lastEditedId = m_show->editedSceneId();
            clearNodePreview();
            emit editedGraphChanged();
            setSelectedSceneId(m_lastEditedId);
        }
    });
    connect(m_show, &ShowManager::sceneAboutToBeRemoved, this, [this](Scene *scene) {
        m_preloads.erase(scene->id());
        clearNodePreview();
        m_pushTimer->start();
    });
    connect(m_show, &ShowManager::sceneAdded, this, [this]() { m_pushTimer->start(); });
    connect(m_show, &ShowManager::scenesReset, this, [this]() {
        m_preloads.clear();
        clearNodePreview();
        m_pushTimer->start();
        emit showChanged();
        if (m_show->editedSceneId() != m_lastEditedId) {
            m_lastEditedId = m_show->editedSceneId();
            clearNodePreview();
            emit editedGraphChanged();
        }
    });
    connect(m_show, &ShowManager::defaultTransitionChanged, this, [this]() {
        if (!m_applyingTransition)
            applyTransition(m_show->defaultTransition().mode, m_show->defaultTransition().durationMs);
    });
    connect(m_show, &ShowManager::liveEnded, this, &AppController::onLiveEnded);
    connect(m_show, &ShowManager::sceneAdded, m_hotkeyManager, &HotkeyManager::syncWithShow);
    connect(m_show, &ShowManager::scenesReset, m_hotkeyManager, &HotkeyManager::syncWithShow);
    connect(m_hotkeyManager, &HotkeyManager::sceneTriggered, this, [this](const QString &id, bool takeNow) {
        if (takeNow)
            stageAndTake(id);
        else
            stageScene(id);
    });

    connect(m_sessionManager, &SessionManager::sessionLoaded, this, &AppController::onSessionLoaded);
    connect(m_sessionManager, &SessionManager::loadFailed, this, &AppController::errorOccurred);
    connect(m_sessionManager, &SessionManager::assetsMissing, this,
            [this](int count, const QString &notes) {
        emit infoMessage(tr("Missing assets"), tr("%1 asset(s) could not be found.\n%2").arg(count).arg(notes));
    });

    connect(m_transitionCtrl, &TransitionController::faderValueChanged, this, [this]() { emit faderValueChanged(); });
    connect(m_transitionCtrl, &TransitionController::crossfadeChanged, this, [this]() {
        m_deckController->updateDeckAudioGain(Deck::Live);
        m_deckController->updateDeckAudioGain(Deck::Staging);
    });
    connect(m_compositor.get(), &Compositor::deckReady, this, [this]() { emit deckClockChanged(); });
    connect(m_transitionCtrl, &TransitionController::takeStarted, this, [this]() {
        m_deckController->startDeckPlayback(Deck::Staging);
    });
    connect(m_transitionCtrl, &TransitionController::takeCommitted, this, &AppController::onTakeCommitted);
    connect(m_transitionCtrl, &TransitionController::takeCancelled, this, [this]() {
        m_deckController->parkDeck(Deck::Staging);
        applyTransition(m_show->defaultTransition().mode, m_show->defaultTransition().durationMs);
    });
    connect(m_transitionCtrl, &TransitionController::modeChanged, this, [this]() {
        emit transitionSettingsChanged();
        if (!m_applyingTransition)
            m_show->setDefaultTransition({m_transitionCtrl->currentModeIndex(),
                                          qRound(m_transitionCtrl->currentDurationSecs() * 1000.0)});
    });
    connect(m_transitionCtrl, &TransitionController::durationChanged, this, [this]() {
        emit transitionSettingsChanged();
        if (!m_applyingTransition)
            m_show->setDefaultTransition({m_transitionCtrl->currentModeIndex(),
                                          qRound(m_transitionCtrl->currentDurationSecs() * 1000.0)});
    });
    connect(m_transitionCtrl, &TransitionController::runningChanged, this, [this](bool running) {
        emit transitionRunningChanged();
        if (!running && m_pushDeferred)
            m_pushTimer->start();
    });

    connect(m_outputHub, &OutputHub::recordingStateChanged, this, [this]() {
        emit recordingChanged();
    });
    connect(m_outputHub, &OutputHub::recordingProgress, this, &AppController::recordingProgress);
    connect(m_outputHub, &OutputHub::recordingError, this, [this](const QString &msg) {
        if (!msg.isEmpty())
            emit errorOccurred(msg);
    });
    connect(m_outputHub, &OutputHub::ndiOutputEnabledChanged, this, &AppController::outputsChanged);
    connect(m_outputHub, &OutputHub::virtualCameraEnabledChanged, this, &AppController::outputsChanged);

    connect(m_obsIntegration, &ObsIntegration::connectedChanged, this, [this](bool on) {
        if (!on)
            m_obsScenes.clear();
        emit obsChanged();
    });
    connect(m_obsIntegration, &ObsIntegration::sceneListUpdated, this, [this](const QStringList &scenes) {
        m_obsScenes = scenes;
        emit obsChanged();
    });

    connect(m_mcp, &prism::mcp::McpServer::runningChanged, this, &AppController::mcpEnabledChanged);
}

// ── Lifecycle ─────────────────────────────────────────────────────────────────

void AppController::start()
{
    if (m_started)
        return;
    m_started = true;

    applyOscSettings();

    QTimer::singleShot(0, []() {
        [[maybe_unused]] auto _ = QMediaDevices::videoInputs();
    });

    m_updateTimer->start(100);
    m_meterClock.start();
    m_meterTimer->start(40);
    for (const QString &id : m_venue->outputs)
        setOutputEnabled(id, true);

    const SessionManager::RecoveryInfo recovery = SessionManager::checkRecovery();
    if (recovery.uncleanShutdown) {
        emit recoveryRequested(recovery.autosavePath, recovery.backupPaths);
    } else if (QFile::exists(SessionManager::autosavePath())) {
        loadSessionFile(SessionManager::autosavePath());
    }
    m_autosaveTimer->start(SessionManager::kDefaultAutosaveIntervalMs);
    SessionManager::markRunning();
    refreshOutputsList();
}

void AppController::shutdown(bool saveAndMarkClean)
{
    if (m_shuttingDown)
        return;
    if (saveAndMarkClean)
        performAutosave();
    m_shuttingDown = true;

    m_updateTimer->stop();
    m_meterTimer->stop();
    m_autosaveTimer->stop();
    m_pushTimer->stop();

    m_remoteServer->stopServer();
    m_oscServer->stop();
    m_mcp->stop();
    m_transitionCtrl->shutdown();

    m_deckController->setActiveNode(Deck::Live, 0);
    m_deckController->setActiveNode(Deck::Staging, 0);
    m_deckController->releaseAllDeckAudio();
    m_deckController->releaseAllMasterAudioInputs();
    for (int i = 0; i < 2; ++i) {
        m_deckBase[i].clear();
        m_deckOverlays[i].clear();
    }

    disconnect(m_outputHub, nullptr, this, nullptr);
    m_outputHub->stopAllRecording();
    m_outputHub->setNdiOutputEnabled(false);
    m_outputHub->setVirtualCameraEnabled(false);
    m_outputHub->closeMirrorOutputs();
    m_outputHub->setProgramSource(nullptr);

    m_preloads.clear();
    m_compositor->shutdownPlayback();
    m_obsIntegration->disconnectFromObs();

    if (saveAndMarkClean)
        SessionManager::markCleanExit();
}

// ── Edited scene / show ─────────────────────────────────────────────────────────

ClipGraph *AppController::clipGraph() const { return m_show->editedScene()->graph(); }
ClipGraphController *AppController::graphController() const { return m_show->editedScene()->controller(); }
GraphRuntime *AppController::graphRuntime() const { return m_show->editedScene()->runtime(); }
QAbstractItemModel *AppController::sceneModel() const { return m_show->model(); }
QAbstractItemModel *AppController::globalsModel() const { return m_show->globalsModel(); }
QString AppController::addGlobal(const QString &name) { return m_show->addGlobal(name); }
bool AppController::removeGlobal(const QString &name) { return m_show->removeGlobal(name); }
bool AppController::renameGlobal(const QString &name, const QString &newName) { return m_show->renameGlobal(name, newName); }
bool AppController::setGlobalValue(const QString &name, double value) { return m_show->setGlobalValue(name, value); }
bool AppController::setGlobalRange(const QString &name, double min, double max) { return m_show->setGlobalRange(name, min, max); }
QString AppController::audioDeviceFor(const QString &logical) const
{
    return m_venue->deviceMap.value(logical);
}

void AppController::setAudioDevice(const QString &logical, const QString &physical)
{
    if (m_venue->deviceMap.contains(logical) && m_venue->deviceMap.value(logical) == physical)
        return;
    m_venue->deviceMap.insert(logical, physical);
    m_venue->saveToSettings();
    refreshDeckAudio();
    emit audioDevicesChanged();
}

void AppController::clearAudioDevice(const QString &logical)
{
    if (m_venue->deviceMap.remove(logical) == 0)
        return;
    m_venue->saveToSettings();
    refreshDeckAudio();
    emit audioDevicesChanged();
}

void AppController::refreshDeckAudio()
{
    for (const Deck deck : {Deck::Live, Deck::Staging}) {
        if (m_deckController->activeNode(deck))
            m_deckController->applyAudioControllerToDeck(deck, m_deckController->activeNode(deck), false);
    }
    m_deckController->syncMasterAudioInputs();
    m_deckController->refreshAudioEffects();
}

void AppController::pollAudioLevels()
{
    const float dt = std::min(m_meterClock.restart() / 1000.0f, 0.25f);
    QList<const ClipGraph *> graphs;
    for (const Scene *scene : {m_show->liveScene(), m_show->stagingScene(), m_show->editedScene()}) {
        if (scene && !graphs.contains(scene->graph()))
            graphs.append(scene->graph());
    }
    const QHash<quint64, float> levels = m_meterBank.poll(dt, graphs);
    QVariantMap next;
    for (auto it = levels.cbegin(); it != levels.cend(); ++it) {
        const float display = AudioMeterBank::toDisplay(it.value());
        if (display > 0.0f)
            next.insert(QString::number(it.key()), display);
    }
    if (next.isEmpty() && m_audioLevels.isEmpty())
        return;
    m_audioLevels = next;
    emit audioLevelsChanged();
}

QString AppController::liveSceneId() const { return m_show->liveSceneId(); }
QString AppController::stagingSceneId() const { return m_show->stagingSceneId(); }
QString AppController::editedSceneId() const { return m_show->editedSceneId(); }
QString AppController::postSceneId() const { return m_show->postSceneId(); }
bool AppController::inScene() const { return m_show->inScene(); }
QString AppController::selectedSceneId() const
{
    return m_show->scene(m_selectedSceneId) ? m_selectedSceneId : m_show->editedSceneId();
}

void AppController::setSelectedSceneId(const QString &id)
{
    if (m_selectedSceneId == id)
        return;
    m_selectedSceneId = id;
    emit selectedSceneChanged();
}

bool AppController::canShowUndo() const { return m_show->undoStack()->canUndo(); }
bool AppController::canShowRedo() const { return m_show->undoStack()->canRedo(); }
bool AppController::editingLive() const
{
    return m_show->inScene() && !m_show->editedSceneId().isEmpty() && m_show->editedSceneId() == m_show->liveSceneId();
}
const VenueProfile &AppController::venue() const { return *m_venue; }

// ── Property getters ──────────────────────────────────────────────────────────

quint64 AppController::activeNodeLive() const { return m_deckController ? m_deckController->activeNode(Deck::Live) : 0; }
quint64 AppController::activeNodeStaging() const { return m_deckController ? m_deckController->activeNode(Deck::Staging) : 0; }
bool AppController::isPlayingLive() const { return m_compositor && m_compositor->isPlayingLive(); }
bool AppController::isPlayingStaging() const { return m_compositor && m_compositor->isPlayingStaging(); }
double AppController::deckTimeLive() const { return m_compositor->getCurrentTimeLive(); }
double AppController::deckTimeStaging() const { return m_compositor->getCurrentTimeStaging(); }
double AppController::deckDurationLive() const { return m_compositor->getDurationLive(); }
double AppController::deckDurationStaging() const { return m_compositor->getDurationStaging(); }

int AppController::faderValue() const { return m_transitionCtrl->faderValue(); }

bool AppController::deckReadyLive() const { return m_compositor && m_compositor->sourceLive() && m_compositor->sourceLive()->isReady(); }
bool AppController::deckReadyStaging() const { return m_compositor && m_compositor->sourceStaging() && m_compositor->sourceStaging()->isReady(); }

int AppController::onAirDeck() const
{
    const auto alphas = m_compositor->computeDeckAlphas();
    return alphas.second > alphas.first ? 1 : 0;
}

int AppController::transitionMode() const { return m_transitionCtrl->currentModeIndex(); }
QStringList AppController::transitionModeNames() const { return m_transitionCtrl->transitionModeNames(); }
double AppController::transitionDuration() const { return m_transitionCtrl->currentDurationSecs(); }
bool AppController::transitionRunning() const { return m_transitionCtrl->isRunning(); }

QString AppController::panicMode() const { return m_panic; }

QStringList AppController::recentSessions() const
{
    return QSettings().value(QStringLiteral("session/recent")).toStringList();
}

bool AppController::isRecording() const { return m_outputHub && m_outputHub->isRecording(); }
qint64 AppController::recordingElapsedMs() const { return m_outputHub ? m_outputHub->longestActiveRecordingMs() : 0; }
QStringList AppController::recordingTracks() const
{
    return m_outputHub ? m_outputHub->activeRecordingTrackLabels() : QStringList{};
}
QString AppController::outputDir() const { return m_outputHub ? m_outputHub->outputDir() : QString(); }

QVariantList AppController::outputs() const
{
    QVariantList list;
    bool windowOpen = false;
    for (const auto &w : m_outputHub->mirrorOutputs())
        windowOpen = windowOpen || (w && w->isVisible());
    list.append(QVariantMap{{"id", "window"}, {"label", tr("Program output window")},
                            {"available", true}, {"enabled", windowOpen}, {"detail", QString()}});
    list.append(QVariantMap{{"id", "ndi"}, {"label", tr("NDI output")},
                            {"available", m_outputHub->ndiAvailable()},
                            {"enabled", m_outputHub->ndiOutputEnabled()},
                            {"detail", m_outputHub->ndiStreamName()}});
    list.append(QVariantMap{{"id", "virtualCamera"}, {"label", tr("Virtual camera")},
                            {"available", m_outputHub->virtualCameraAvailable()},
                            {"enabled", m_outputHub->virtualCameraEnabled()},
                            {"detail", m_outputHub->virtualCameraDevicePath()}});
    return list;
}

int AppController::programWidth() const { return Compositor::programWidth(); }
int AppController::programHeight() const { return Compositor::programHeight(); }
int AppController::outputScaleModeInt() const { return int(Compositor::outputScaleMode()); }
Compositor::OutputScaleMode AppController::outputScaleMode() const { return Compositor::outputScaleMode(); }

bool AppController::obsAvailable() const { return ObsWebSocketClient::isAvailable(); }
bool AppController::obsConnected() const { return m_obsIntegration->isConnected(); }
bool AppController::mcpEnabled() const { return m_mcp && m_mcp->running(); }

// ── Property setters ──────────────────────────────────────────────────────────

void AppController::setFaderValue(int value) { m_transitionCtrl->setFaderValue(qBound(0, value, 100)); }
void AppController::setTransitionMode(int index) { m_transitionCtrl->setTransitionModeIndex(index); }
void AppController::setTransitionDuration(double secs) { m_transitionCtrl->setTransitionDuration(secs); }

void AppController::setPanicMode(const QString &mode)
{
    const QString normalized = normalizePanic(mode);
    if (normalized.isEmpty() || normalized == m_panic)
        return;
    applyPanic(normalized);
}

QString AppController::standbyStyle() const
{
    switch (m_compositor->standbyStyle()) {
    case Compositor::StandbyStyle::ColorBars:    return QStringLiteral("bars");
    case Compositor::StandbyStyle::BouncingLogo: return QStringLiteral("logo");
    case Compositor::StandbyStyle::Text:         break;
    }
    return QStringLiteral("text");
}

QString AppController::standbyText() const { return m_compositor->standbyText(); }

void AppController::setStandbyStyle(const QString &style)
{
    const auto value = style == QLatin1String("bars") ? Compositor::StandbyStyle::ColorBars
                     : style == QLatin1String("logo") ? Compositor::StandbyStyle::BouncingLogo
                                                      : Compositor::StandbyStyle::Text;
    if (value == m_compositor->standbyStyle())
        return;
    m_compositor->setStandbyStyle(value);
    QSettings().setValue(QStringLiteral("output/standbyStyle"), standbyStyle());
    emit standbyChanged();
}

void AppController::setStandbyText(const QString &text)
{
    if (text == m_compositor->standbyText())
        return;
    m_compositor->setStandbyText(text);
    QSettings().setValue(QStringLiteral("output/standbyText"), text);
    emit standbyChanged();
}

void AppController::applyPanic(const QString &mode)
{
    m_panic = mode;
    if (mode == QLatin1String("blackout") || mode == QLatin1String("stay_tuned")) {
        m_compositor->setOutputFrozen(false);
        m_compositor->setPanicOverlay(mode == QLatin1String("blackout")
                                          ? Compositor::PanicOverlay::Blackout
                                          : Compositor::PanicOverlay::StayTuned);
        m_deckController->stopDeckAudio(Deck::Live);
        m_deckController->stopDeckAudio(Deck::Staging);
    } else if (mode == QLatin1String("freeze")) {
        m_compositor->setPanicOverlay(Compositor::PanicOverlay::None);
        m_compositor->setOutputFrozen(true);
        m_deckController->stopDeckAudio(Deck::Live);
        m_deckController->stopDeckAudio(Deck::Staging);
    } else {
        m_compositor->setPanicOverlay(Compositor::PanicOverlay::None);
        m_compositor->setOutputFrozen(false);
        if (m_deckController->activeNode(Deck::Live))
            m_deckController->applyAudioControllerToDeck(Deck::Live, m_deckController->activeNode(Deck::Live));
        if (m_deckController->activeNode(Deck::Staging))
            m_deckController->applyAudioControllerToDeck(Deck::Staging, m_deckController->activeNode(Deck::Staging));
    }
    emit panicModeChanged();
}

void AppController::togglePanic(const QString &mode)
{
    const QString normalized = normalizePanic(mode);
    if (normalized.isEmpty())
        return;
    setPanicMode(normalized == m_panic ? QStringLiteral("none") : normalized);
}

bool AppController::mcpSetPanic(const QString &mode)
{
    const QString normalized = normalizePanic(mode);
    if (normalized.isEmpty())
        return false;
    setPanicMode(normalized);
    return true;
}

void AppController::setOutputDir(const QString &dir)
{
    if (dir.isEmpty() || dir == m_outputHub->outputDir())
        return;
    RecordingOptions::saveOutputDir(dir);
    m_outputHub->setOutputDir(dir);
    emit outputDirChanged();
}

void AppController::setOutputScaleModeInt(int mode)
{
    setOutputScaleMode(static_cast<Compositor::OutputScaleMode>(qBound(0, mode, 2)));
}

void AppController::setOutputScaleMode(Compositor::OutputScaleMode mode)
{
    m_compositor->setOutputScaleMode(mode);
    static const char *names[] = {"stretch", "fit", "crop"};
    m_venue->scaleMode = QString::fromLatin1(names[int(mode)]);
    m_venue->saveToSettings();
    emit outputScaleModeChanged();
}

void AppController::applyVenue(const VenueProfile &venue, bool persist)
{
    *m_venue = venue;
    if (venue.width != Compositor::programWidth() || venue.height != Compositor::programHeight())
        m_compositor->setProgramResolution(venue.width, venue.height);
    m_compositor->setOutputScaleMode(venue.scaleMode == QLatin1String("fit") ? Compositor::OutputScaleMode::Fit
                                     : venue.scaleMode == QLatin1String("crop") ? Compositor::OutputScaleMode::Crop
                                                                              : Compositor::OutputScaleMode::Stretch);
    m_show->setCanvasSize(venue.width, venue.height);
    if (persist)
        venue.saveToSettings();
    if (m_started) {
        for (const QString &id : venue.outputs)
            setOutputEnabled(id, true);
    }
    emit programResolutionChanged();
    emit outputScaleModeChanged();
}

void AppController::setOutputStayOnTop(bool on)
{
    if (m_stayOnTop == on)
        return;
    m_stayOnTop = on;
    for (const auto &w : m_outputHub->mirrorOutputs()) {
        if (w)
            w->setFlag(Qt::WindowStaysOnTopHint, on);
    }
    emit outputsChanged();
}

void AppController::setMcpEnabled(bool on)
{
    if (on)
        m_mcp->start();
    else
        m_mcp->stop();
}

void AppController::setProgramResolution(int width, int height)
{
    if (width == Compositor::programWidth() && height == Compositor::programHeight())
        return;
    // Recorders keep the size they started with; a change would stretch every later frame.
    if (m_outputHub->isRecording())
        return;
    m_compositor->setProgramResolution(width, height);
    m_show->setCanvasSize(width, height);
    m_venue->width = width;
    m_venue->height = height;
    m_venue->saveToSettings();
    emit programResolutionChanged();
}

// ── Decks ─────────────────────────────────────────────────────────────────────

void AppController::togglePlay(int deck)
{
    const Deck d = static_cast<Deck>(deck);
    playDeck(deck, !(isLive(d) ? m_compositor->isPlayingLive() : m_compositor->isPlayingStaging()));
}

void AppController::playDeck(int deck, bool play)
{
    const Deck d = static_cast<Deck>(deck);
    if (isLive(d)) {
        if (play) m_compositor->playLive(); else m_compositor->pauseLive();
    } else {
        if (play) m_compositor->playStaging(); else m_compositor->pauseStaging();
    }
    m_deckController->applyAudioControllerToDeck(d, m_deckController->activeNode(d));
}

void AppController::seekDeck(int deck, double seconds)
{
    if (isLive(static_cast<Deck>(deck)))
        m_compositor->seekLive(seconds);
    else
        m_compositor->seekStaging(seconds);
}

void AppController::seekDeckFraction(int deck, double fraction)
{
    const Deck d = static_cast<Deck>(deck);
    const double dur = isLive(d) ? m_compositor->getDurationLive() : m_compositor->getDurationStaging();
    if (dur <= 0)
        return;
    const double t = qBound(0.0, fraction, 1.0) * dur;
    seekDeck(deck, t);
    const NodeId id = m_deckController->activeNode(d);
    if (id)
        m_deckController->updateDeckAudio(d, id, t, true);
}

bool AppController::stageScene(const QString &id)
{
    if (m_transitionCtrl->isRunning() || (!id.isEmpty() && id == m_show->liveSceneId()))
        return false;
    return m_show->stageScene(id);
}

bool AppController::stageAndTake(const QString &id)
{
    if (m_transitionCtrl->isRunning())
        return retargetTake(id);
    if (!stageScene(id))
        return false;
    take();
    return true;
}

bool AppController::retargetTake(const QString &id)
{
    if (id.isEmpty() || id == m_show->liveSceneId() || !m_show->scene(id))
        return false;
    if (id == m_show->stagingSceneId())
        return true;

    const QImage frame = m_compositor->captureProgramFrame();
    m_transitionCtrl->abortForRetarget();
    m_pushTimer->stop();
    m_show->stageScene(id);
    pushDecks();

    if (m_compositor->sourceStaging()) {
        if (!frame.isNull()) {
            m_compositor->holdLayerAsStill(Deck::Live, -1, frame);
            m_compositor->setNodeChainLive({});
            m_compositor->setBaseLive(0.f, 0.f, 1.f, 1.f);
            m_compositor->setCropLive(0.f, 0.f, 1.f, 1.f);
            m_compositor->setFlipLive(false, false);
            m_compositor->setCanvasSizeLive(0, 0);
            m_deckBase[0].clear();
            m_deckOverlays[0].clear();
            m_deckBaseParams[0].clear();
            m_deckOverlayParams[0].clear();
        }
        const TransitionSpec spec = m_show->resolveTransition(m_show->stagingScene());
        applyTransition(spec.mode, spec.durationMs);
        m_transitionCtrl->autoTransition();
    }
    emit decksChanged();
    return true;
}

bool AppController::stageRelative(int delta)
{
    const int target = m_show->indexOf(m_show->liveSceneId()) + delta;
    if (target < 0 || target >= m_show->scenes().size())
        return false;
    return stageScene(m_show->scenes().at(target)->id());
}

bool AppController::moveScene(const QString &id, int toIndex)
{
    return m_show->moveScene(m_show->indexOf(id), toIndex);
}

void AppController::deleteScene(const QString &id)
{
    const Scene *scene = m_show->scene(id);
    if (!scene)
        return;
    if (id == m_show->liveSceneId()) {
        emit errorOccurred(tr("The Live scene cannot be deleted. Take another scene first."));
        return;
    }
    if (id != m_show->stagingSceneId()) {
        removeScene(id);
        return;
    }
    requestConfirm(tr("Delete scene"), tr("\"%1\" is on Staging. Delete it?").arg(scene->name()),
                   [this, id](bool ok) {
                       if (ok)
                           removeScene(id);
                   });
}

void AppController::undoShow() { m_show->undoStack()->undo(); }
void AppController::redoShow() { m_show->undoStack()->redo(); }

QString AppController::sceneHotkey(const QString &id) const
{
    const Qt::Key key = m_hotkeyManager->bindingForScene(id);
    return key == Qt::Key_unknown ? QString() : QKeySequence(key).toString(QKeySequence::PortableText);
}

QString AppController::setSceneHotkey(const QString &id, const QString &chord)
{
    if (chord.isEmpty()) {
        m_hotkeyManager->clearBinding(id);
        return {};
    }
    const QKeySequence seq(chord, QKeySequence::PortableText);
    if (seq.count() != 1 || seq[0].keyboardModifiers() != Qt::NoModifier
        || !HotkeyManager::isBindableKey(seq[0].key()))
        return tr("That key cannot be used.");
    const Qt::Key key = seq[0].key();
    const QString appLabel = m_hotkeyManager->appShortcuts()->labelUsingPlainKey(key);
    if (!appLabel.isEmpty())
        return tr("%1 is used by the app shortcut \"%2\".").arg(QKeySequence(key).toString(), appLabel);
    if (!m_hotkeyManager->setBinding(id, key))
        return tr("%1 is already assigned to another scene.").arg(QKeySequence(key).toString());
    return {};
}

QList<PreflightIssue> AppController::runPreflight(bool deep) const
{
    const QDir sessionDir = deep && !m_sessionPath.isEmpty() ? QFileInfo(m_sessionPath).absoluteDir() : QDir();
    QList<PreflightIssue> issues = Preflight::run(*m_show, sessionDir, &Preflight::cameraMissing);
    for (const Deck deck : {Deck::Live, Deck::Staging}) {
        const Scene *scene = deck == Deck::Live ? m_show->liveScene() : m_show->stagingScene();
        MediaSource *src = deck == Deck::Live ? m_compositor->sourceLive() : m_compositor->sourceStaging();
        if (!scene || !src || !src->innermost()->isMissing())
            continue;
        const bool known = std::any_of(issues.cbegin(), issues.cend(), [&](const PreflightIssue &i) {
            return i.sceneId == scene->id() && i.kind == PreflightIssue::Kind::MissingDevice;
        });
        if (!known)
            issues.append({PreflightIssue::Kind::MissingDevice, scene->id(), scene->name(), src->displayName(),
                           tr("Device unavailable")});
    }
    return issues;
}

QVariantList AppController::preflight() const
{
    QVariantList out;
    for (const PreflightIssue &i : runPreflight(true))
        out.append(i.toJson().toVariantMap());
    return out;
}

void AppController::refreshSceneWarnings()
{
    m_sceneWarnings.clear();
    for (const PreflightIssue &i : runPreflight(false)) {
        QString &w = m_sceneWarnings[i.sceneId];
        QString text;
        switch (i.kind) {
        case PreflightIssue::Kind::MissingFile: text = tr("Missing file: %1"); break;
        case PreflightIssue::Kind::MissingDevice: text = tr("Missing device: %1"); break;
        case PreflightIssue::Kind::MissingScene: text = tr("Missing scene: %1"); break;
        case PreflightIssue::Kind::SceneCycle: text = tr("Scene loops back into itself: %1"); break;
        case PreflightIssue::Kind::HistoryMemory: text = tr("%1"); break;
        case PreflightIssue::Kind::ResidentMemory: text = tr("%1"); break;
        case PreflightIssue::Kind::MissingPostScene: text = tr("%1"); break;
        case PreflightIssue::Kind::PostWithoutInput: text = tr("%1"); break;
        }
        w += (w.isEmpty() ? QString() : QStringLiteral("\n")) + text.arg(i.detail.isEmpty() ? i.source : i.detail);
    }
    m_show->model()->refresh();
    emit scenesEdited();
}

QString AppController::addScene(const QString &name)
{
    Scene *scene = m_show->addScene(name, m_show->indexOf(m_show->editedSceneId()) + 1);
    return scene->id();
}

QString AppController::duplicateScene(const QString &id)
{
    Scene *scene = m_show->duplicateScene(id);
    return scene ? scene->id() : QString();
}

bool AppController::removeScene(const QString &id)
{
    if (m_transitionCtrl->isRunning())
        return false;
    return m_show->removeScene(id);
}

void AppController::enterScene(const QString &id) { m_show->enterScene(id); }

void AppController::enterSceneRelative(int delta)
{
    const int n = int(m_show->scenes().size());
    const int i = ((m_show->indexOf(m_show->editedSceneId()) + delta) % n + n) % n;
    m_show->enterScene(m_show->scenes().at(i)->id());
}
void AppController::exitScene() { m_show->exitScene(); }

bool AppController::sceneWouldCycle(const QString &targetId) const
{
    return m_show->wouldCreateSceneCycle(m_show->editedSceneId(), targetId);
}

QVariantList AppController::sceneChoices() const
{
    QVariantList out;
    for (const Scene *scene : m_show->scenes()) {
        out.append(QVariantMap{{QStringLiteral("id"), scene->id()},
                               {QStringLiteral("name"), scene->name()},
                               {QStringLiteral("available"), !sceneWouldCycle(scene->id())}});
    }
    return out;
}

QVariantMap AppController::sceneInfo(const QString &id) const
{
    const Scene *scene = m_show->scene(id);
    if (!scene)
        return {};
    QVariantMap info{{"id", scene->id()}, {"name", scene->name()}, {"color", scene->color()},
                     {"notes", scene->notes()}, {"endAction", Scene::endActionName(scene->endAction())},
                     {"autoAdvanceMs", scene->autoAdvanceMs()},
                     {"advanceOnMediaEnd", scene->advanceOnMediaEnd()},
                     {"keepResident", scene->keepResident()},
                     {"excludeFromPost", scene->excludeFromPost()},
                     {"post", id == m_show->postSceneId()},
                     {"hotkey", sceneHotkey(id)}, {"warning", m_sceneWarnings.value(id)},
                     {"live", id == m_show->liveSceneId()},
                     {"thumbnail", scene->thumbnail().isEmpty()
                                       ? QString()
                                       : QStringLiteral("image://scenethumb/%1?%2").arg(id).arg(scene->thumbnailRev())}};
    if (scene->incoming())
        info["transition"] = QVariantMap{{"mode", scene->incoming()->mode}, {"durationMs", scene->incoming()->durationMs}};
    else
        info["transition"] = QVariant();
    return info;
}

void AppController::setSceneProps(const QString &id, const QVariantMap &props)
{
    Scene *scene = m_show->scene(id);
    if (!scene)
        return;
    SceneMeta m = scene->meta();
    if (props.contains("name"))
        m.name = props.value("name").toString().trimmed();
    if (props.contains("color"))
        m.color = props.value("color").toString();
    if (props.contains("notes"))
        m.notes = props.value("notes").toString();
    if (props.contains("endAction"))
        m.endAction = int(Scene::endActionFromName(props.value("endAction").toString()));
    if (props.contains("autoAdvanceMs"))
        m.autoAdvanceMs = qMax(0, props.value("autoAdvanceMs").toInt());
    if (props.contains("advanceOnMediaEnd"))
        m.advanceOnMediaEnd = props.value("advanceOnMediaEnd").toBool();
    if (props.contains("keepResident"))
        m.keepResident = props.value("keepResident").toBool();
    if (props.contains("excludeFromPost"))
        m.excludeFromPost = props.value("excludeFromPost").toBool();
    if (props.contains("transition")) {
        const QVariantMap t = props.value("transition").toMap();
        if (t.isEmpty())
            m.incoming.reset();
        else
            m.incoming = TransitionSpec{t.value("mode").toInt(), qMax(0, t.value("durationMs").toInt())};
    }
    m_show->setSceneMeta(id, m);
    if (props.contains("hotkey"))
        setSceneHotkey(id, props.value("hotkey").toString());
    mcpBumpRevision();
}

void AppController::setPostSceneId(const QString &id)
{
    m_show->setPostSceneId(id);
    mcpBumpRevision();
}

void AppController::swapDeckState()
{
    m_deckController->swapDeckAudio();
    std::swap(m_deckBase[0], m_deckBase[1]);
    std::swap(m_deckOverlays[0], m_deckOverlays[1]);
    std::swap(m_deckBaseParams[0], m_deckBaseParams[1]);
    std::swap(m_deckOverlayParams[0], m_deckOverlayParams[1]);
    std::swap(m_deckUi[0], m_deckUi[1]);
}

void AppController::onTakeCommitted()
{
    swapDeckState();
    m_show->swapLiveStaging();
    m_liveBlack = false;
    m_livePlayingPrev = false;
    m_deckController->parkDeck(Deck::Staging);
    m_deckController->syncMasterAudioInputs();
    applyLiveEndAction();
    applyTransition(m_show->defaultTransition().mode, m_show->defaultTransition().durationMs);
    emit decksChanged();
}

void AppController::applyTransition(int mode, int durationMs)
{
    m_applyingTransition = true;
    m_transitionCtrl->setTransitionModeIndex(mode);
    m_transitionCtrl->setTransitionDuration(durationMs / 1000.0);
    m_applyingTransition = false;
}

void AppController::applyLiveEndAction()
{
    const Scene *live = m_show->liveScene();
    if (live && live->endAction() == Scene::EndAction::Loop)
        m_compositor->setRepeatLive(true);
}

QString AppController::thumbnailDir() const
{
    const QString base = m_sessionPath.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        : QFileInfo(m_sessionPath).absolutePath();
    return QDir(base).filePath(QStringLiteral("scenethumbs"));
}

void AppController::scheduleThumbnail(Deck deck)
{
    const QString sceneId = deck == Deck::Live ? m_show->liveSceneId() : m_show->stagingSceneId();
    if (sceneId.isEmpty() || m_shuttingDown)
        return;
    // A staged scene grabs as soon as its source has a frame; a Live scene settles for ~500 ms first.
    auto attempt = std::make_shared<std::function<void(int)>>();
    *attempt = [this, deck, sceneId, attempt](int tries) {
        const QString current = deck == Deck::Live ? m_show->liveSceneId() : m_show->stagingSceneId();
        if (current != sceneId || m_shuttingDown)
            return;
        const MediaSource *src = deck == Deck::Live ? m_compositor->sourceLive() : m_compositor->sourceStaging();
        if (src && src->isReady()) {
            captureThumbnail(deck, sceneId);
            return;
        }
        if (tries > 0)
            QTimer::singleShot(250, this, [attempt, tries] { (*attempt)(tries - 1); });
    };
    QTimer::singleShot(deck == Deck::Live ? 500 : 250, this, [attempt] { (*attempt)(20); });
}

void AppController::captureThumbnail(Deck deck, const QString &sceneId)
{
    Scene *scene = m_show->scene(sceneId);
    if (!scene)
        return;
    QImage frame = m_compositor->deckProgramFrame(deck);
    if (frame.isNull())
        frame = FrameCaptureHelper::frameFromSource(deck == Deck::Live ? m_compositor->sourceLive()
                                                                       : m_compositor->sourceStaging());
    const QString path = SceneThumbnails::save(frame, thumbnailDir(), sceneId);
    if (!path.isEmpty())
        scene->setThumbnail(path);
}

void AppController::blackLive()
{
    m_liveBlack = true;
    m_compositor->clearDeckLive();
    m_deckController->setActiveNode(Deck::Live, 0);
    m_deckController->stopDeckAudio(Deck::Live);
    m_deckBase[0].clear();
    m_deckOverlays[0].clear();
    m_deckUi[0] = DeckUi{};
    emit decksChanged();
}

void AppController::onLiveEnded()
{
    const Scene *live = m_show->liveScene();
    if (!live || m_transitionCtrl->isRunning())
        return;
    if (live->endAction() == Scene::EndAction::Black) {
        blackLive();
    } else if (live->endAction() == Scene::EndAction::AutoAdvance) {
        if (const Scene *next = m_show->nextScene(live->id()))
            stageAndTake(next->id());
    }
}

void AppController::cut()
{
    if (m_pushTimer->isActive()) {
        m_pushTimer->stop();
        pushDecks();
    }
    m_transitionCtrl->cutTransition();
}

void AppController::take()
{
    if (m_pushTimer->isActive()) {
        m_pushTimer->stop();
        pushDecks();
    }
    const TransitionSpec spec = m_show->resolveTransition(m_show->stagingScene());
    applyTransition(spec.mode, spec.durationMs);
    m_transitionCtrl->autoTransition();
}

void AppController::clearGraph()
{
    emit confirmRequested(QStringLiteral("clearAll"), tr("Clear All"),
                          tr("Remove all nodes from the scene being edited? This cannot be undone."));
}

void AppController::onTimerTick()
{
    if (m_shuttingDown)
        return;

    if (const quint64 fallbacks = VideoDecoder::hardwareFallbackCount(); fallbacks != m_seenHwFallbacks) {
        m_seenHwFallbacks = fallbacks;
        emit statusMessage(tr("Hardware decoding failed for a clip, playing it in software: %1")
                               .arg(VideoDecoder::lastHardwareFailure()), 10000);
    }

    for (const Deck deck : {Deck::Live, Deck::Staging}) {
        const double dur = isLive(deck) ? m_compositor->getDurationLive() : m_compositor->getDurationStaging();
        const double t = isLive(deck) ? m_compositor->getCurrentTimeLive() : m_compositor->getCurrentTimeStaging();
        if (dur > 0) {
            if (MainWindowUtils::isBackwardJump(t, m_deckController->lastTime(deck))) {
                const NodeId id = m_deckController->activeNode(deck);
                if (id)
                    m_deckController->updateDeckAudio(deck, id, t, true);
            }
            m_deckController->setLastTime(deck, t);
        }
    }

    {
        const bool playing = m_compositor->isPlayingLive();
        const double dur = m_compositor->getDurationLive();
        if (m_livePlayingPrev && !playing && dur > 0 && !m_liveBlack) {
            const NodeId node = m_deckController->activeNode(Deck::Live);
            const double trimEnd = node ? m_deckController->graphOf(Deck::Live)->clipSettings(node).endTime : 0.0;
            if (m_compositor->getCurrentTimeLive() >= (trimEnd > 0 ? trimEnd : dur) - 0.25)
                m_show->notifyLiveMediaEnded();
        }
        m_livePlayingPrev = playing;
    }

    m_deckController->refreshShaderAudioForActiveDecks();
    m_outputHub->setActiveDeckNodes(m_deckController->activeNode(Deck::Live), m_deckController->activeNode(Deck::Staging));
    emit deckClockChanged();
    if (m_outputHub->isRecording())
        emit recordingProgress(m_outputHub->longestActiveRecordingMs());
}

// ── Graph -> compositor ───────────────────────────────────────────────────────

void AppController::markDirty()
{
    if (m_dirty)
        return;
    m_dirty = true;
    emit sessionDirtyChanged();
}

void AppController::attachScene(Scene *scene)
{
    ClipGraph *graph = scene->graph();
    scene->runtime()->setBpmClock(&m_bpmClock);
    scene->runtime()->setControlSource([osc = QPointer<OscServer>(m_oscServer)](const QString &address) {
        return osc ? osc->controlValue(address) : 0.0;
    });
    connect(graph, &ClipGraph::changed, this, [this, scene]() { onSceneGraphChanged(scene); });
    // Expression-driven values: push them into the running sources and the deck audio, without
    // the session-edit work of onSceneGraphChanged.
    connect(graph, &ClipGraph::paramsDriven, this, [this, scene]() {
        if (m_shuttingDown)
            return;
        const bool active = m_show->activeSceneIds(false).contains(scene->id());
        if (active || m_show->residentSceneIds().contains(scene->id()))
            m_pushTimer->start();
        if (!active)
            return;
        for (const Deck deck : {Deck::Live, Deck::Staging})
            if (const NodeId node = m_deckController->activeNode(deck))
                m_deckController->applyAudioControllerToDeck(deck, node, false);
    });
    connect(graph, &ClipGraph::graphReset, this, [this, scene]() {
        if (m_previewRuntime == scene->runtime())
            clearNodePreview();
        m_pushTimer->start();
    });
    connect(graph, &ClipGraph::nodeRemoved, this, [this, scene](NodeId id) {
        if (id == m_previewNodeId && m_previewRuntime == scene->runtime())
            clearNodePreview();
    });
    connect(graph, &ClipGraph::nodeChanged, this, [this, scene](NodeId id) { onNodeChanged(scene, id); });
    connect(scene->runtime(), &GraphRuntime::thumbnailChanged, this, [this](quint64 id) {
        if (id == GraphRuntime::kProbeThumbId)
            emit previewFrameChanged();
        else
            emit nodeThumbnailChanged(id);
    });
    connect(scene->runtime(), &GraphRuntime::scriptStatusChanged, this, &AppController::scriptStatusChanged);
}

void AppController::onSceneGraphChanged(Scene *scene)
{
    if (m_shuttingDown)
        return;
    m_show->updateRuntimeActivity();
    if (m_show->residentSceneIds().contains(scene->id()))
        m_pushTimer->start();
    if (!m_show->activeSceneIds(false).contains(scene->id()))
        return;
    m_pushTimer->start();
    if (m_deckController->activeNode(Deck::Live))
        m_deckController->applyAudioControllerToDeck(Deck::Live, m_deckController->activeNode(Deck::Live), false);
    if (m_deckController->activeNode(Deck::Staging))
        m_deckController->applyAudioControllerToDeck(Deck::Staging, m_deckController->activeNode(Deck::Staging), false);
    m_deckController->refreshShaderAudioForActiveDecks();
    m_deckController->refreshTextDataForActiveDecks();
    m_deckController->syncMasterAudioInputs();
    m_deckController->refreshAudioEffects();
}

void AppController::onNodeChanged(Scene *scene, NodeId id)
{
    if (m_shuttingDown || !id)
        return;
    const bool isLiveNode = scene == m_show->liveScene() && id == m_deckController->activeNode(Deck::Live);
    const bool isStagingNode = scene == m_show->stagingScene() && id == m_deckController->activeNode(Deck::Staging);
    if (!isLiveNode && !isStagingNode)
        return;
    const bool repeat = scene->graph()->clipRepeat(id);
    const ClipSettings s = scene->graph()->clipSettings(id);
    if (isLiveNode) {
        m_compositor->setRepeatLive(repeat);
        m_compositor->setTrimPointsLive(s.startTime, s.endTime);
        m_deckController->applyClipSpeed(Deck::Live);
        applyLiveEndAction();
    }
    if (isStagingNode) {
        m_compositor->setRepeatStaging(repeat);
        m_compositor->setTrimPointsStaging(s.startTime, s.endTime);
        m_deckController->applyClipSpeed(Deck::Staging);
    }
}

void AppController::pushDecks()
{
    if (m_shuttingDown || m_pushing)
        return;
    if (m_transitionCtrl->isRunning()) {
        m_pushDeferred = true;
        return;
    }
    m_pushDeferred = false;
    m_pushing = true;

    Compositor *out = m_compositor.get();

    using Layer = ClipGraph::ResolvedLayer;
    using Stream = ClipGraph::ResolvedStream;

    int sceneKeyDepth = 0;
    // What a Scene input node receives, as keys: the scene it is bound to on a post-processed deck,
    // else the Live scene's.
    struct InputKey { QString base, params; };
    std::optional<InputKey> sceneInputKey;
    // Structural key only; param values are appended to `pk` so a param-only edit can reuse the sources.
    std::function<QString(const ClipGraph *, const Layer &, QString &)> layerKey =
        [&](const ClipGraph *g, const Layer &l, QString &pk) -> QString {
        pk += ProcessEffects::sourceEffectsParamsKey(l.sourceEffects) + QLatin1Char('|');
        auto effectsKey = [&]() {
            QString k = ProcessEffects::sourceEffectsKey(l.sourceEffects);
            for (const SourceEffectRef &ref : l.sourceEffects) {
                for (const auto &aux : ref.aux) {
                    k += QLatin1Char('<');
                    if (aux && !aux->stream.layers.isEmpty())
                        k += layerKey(g, aux->stream.layers.first(), pk);
                    k += QLatin1Char('>');
                }
            }
            return k;
        };
        if (l.composite) {
            QString k = QStringLiteral("L%1:%2x%3{")
                .arg(l.layerNodeId).arg(l.composite->canvasWidth).arg(l.composite->canvasHeight);
            for (const Layer &sl : l.composite->layers) {
                k += layerKey(g, sl, pk)
                   + QStringLiteral("@%1,%2,%3,%4,%5;")
                       .arg(sl.baseX).arg(sl.baseY).arg(sl.baseW).arg(sl.baseH)
                       .arg(sl.visible ? 1 : 0);
            }
            return k + QStringLiteral("}") + effectsKey();
        }
        if (!g->hasNode(l.inputNodeId))
            return QStringLiteral("%1:?").arg(l.inputNodeId);
        const SourceDescriptor d = g->sourceDescriptor(l.inputNodeId);
        pk += QString::fromUtf8(QJsonDocument(g->sourceParams(l.inputNodeId)).toJson(QJsonDocument::Compact))
              + QLatin1Char('|');
        const ClipSettings cs = g->clipSettings(l.inputNodeId);
        QString nested;
        if (d.kind == SourceDescriptor::Kind::Scene && sceneKeyDepth < SourceFactory::kMaxSceneDepth) {
            if (const Scene *target = m_show->scene(d.sceneId)) {
                const ClipGraph *tg = target->graph();
                if (const NodeId producer = tg->outputSingleProducer()) {
                    const Stream ts = tg->evaluateVideoInput(producer);
                    if (!ts.layers.isEmpty()) {
                        ++sceneKeyDepth;
                        nested = layerKey(tg, ts.layers.first(), pk);
                        --sceneKeyDepth;
                    }
                }
            }
        }
        if (d.kind == SourceDescriptor::Kind::SceneInput && sceneInputKey) {
            nested = sceneInputKey->base;
            pk += sceneInputKey->params + QLatin1Char('|');
        }
        return QStringLiteral("%1:%2:%3:%4:%5:%6:%7:%8")
            .arg(l.inputNodeId).arg(int(d.kind)).arg(d.path)
            .arg(cs.startTime).arg(cs.endTime).arg(d.captureId)
            .arg(effectsKey())
            .arg(qHash(d.contentKey()))
            + (nested.isEmpty() ? QString() : QStringLiteral("<") + nested + QStringLiteral(">"));
    };
    auto keysOf = [&](const ClipGraph *g, const Stream &s, QString &base, QStringList &ov,
                      QString &baseP, QStringList &ovP) {
        base.clear(); ov.clear(); baseP.clear(); ovP.clear();
        if (s.layers.isEmpty()) return;
        base = layerKey(g, s.layers.first(), baseP);
        for (int i = 1; i < s.layers.size(); ++i) {
            QString p;
            ov << layerKey(g, s.layers[i], p);
            ovP << p;
        }
    };
    auto sameStream = [](const QString &b1, const QStringList &o1, const QString &b2, const QStringList &o2) {
        return b1 == b2 && o1 == o2;
    };
    auto isPermutation = [](QStringList a, QStringList b) {
        a.sort(); b.sort(); return a == b;
    };

    Scene *scenes[2] = {m_show->liveScene(), m_show->stagingScene()};
    ClipGraph *graphs[2] = {nullptr, nullptr};
    Stream streams[2];
    QString dBase[2];
    QStringList dOv[2];
    QString dBaseP[2];
    QStringList dOvP[2];
    const Scene *postScene = m_show->postScene();
    for (int i = 0; i < 2; ++i) {
        const Deck deck = static_cast<Deck>(i);
        if (i == 1 && scenes[0] && scenes[0] != postScene && !dBase[0].isEmpty())
            sceneInputKey = InputKey{dBase[0], dBaseP[0]};
        graphs[i] = scenes[i] ? scenes[i]->graph() : nullptr;
        m_deckController->setDeckGraph(deck, graphs[i], scenes[i] ? scenes[i]->runtime() : nullptr);
        if (!graphs[i] || (i == 0 && m_liveBlack))
            continue;
        if (const NodeId producer = graphs[i]->outputSingleProducer())
            streams[i] = graphs[i]->evaluateVideoInput(producer);
        keysOf(graphs[i], streams[i], dBase[i], dOv[i], dBaseP[i], dOvP[i]);
    }

    // A deck whose scene is post-processed plays the post scene's graph, with its Scene input node
    // bound to the chain the deck would otherwise play. Only the first layer of either stream is used,
    // as with Scene sources.
    struct PostWrap {
        bool on = false;
        QString base, baseP;
        Stream inner;
        QString innerBase, innerBaseP;
        QStringList innerOv, innerOvP;
    };
    PostWrap wraps[2];
    ClipGraph *postGraph = postScene ? postScene->graph() : nullptr;
    Stream postStream;
    if (postGraph) {
        if (const NodeId producer = postGraph->outputSingleProducer())
            postStream = postGraph->evaluateVideoInput(producer);
    }
    for (int i = 0; i < 2; ++i) {
        if (postStream.layers.isEmpty() || !scenes[i] || streams[i].layers.isEmpty()
            || !m_show->postAppliesTo(scenes[i]->id()))
            continue;
        sceneInputKey = InputKey{dBase[i], dBaseP[i]};
        QString pp;
        const QString pk = layerKey(postGraph, postStream.layers.first(), pp);
        PostWrap &w = wraps[i];
        w.on = true;
        w.base = QStringLiteral("post:%1|%2|%3").arg(postScene->id(), pk, dBase[i]);
        w.baseP = pp + QLatin1Char('|') + dBaseP[i];
        w.inner = streams[i];
        w.innerBase = dBase[i]; w.innerBaseP = dBaseP[i];
        w.innerOv = dOv[i]; w.innerOvP = dOvP[i];
    }
    sceneInputKey.reset();

    // What a layer tree needs from the outside world: devices and streams are never preloaded, and a
    // video source must not be primed because that would consume its first decoded frame.
    struct TreeTraits { bool device = false; bool video = false; };
    std::function<void(const ClipGraph *, const Layer &, int, TreeTraits &)> scanLayer =
        [&](const ClipGraph *g, const Layer &l, int depth, TreeTraits &t) {
        for (const SourceEffectRef &ref : l.sourceEffects) {
            for (const auto &aux : ref.aux) {
                if (aux && !aux->stream.layers.isEmpty())
                    scanLayer(g, aux->stream.layers.first(), depth, t);
            }
        }
        if (l.composite) {
            for (const Layer &sl : l.composite->layers)
                scanLayer(g, sl, depth, t);
            return;
        }
        if (!g->hasNode(l.inputNodeId))
            return;
        const SourceDescriptor d = g->sourceDescriptor(l.inputNodeId);
        using Kind = SourceDescriptor::Kind;
        switch (d.kind) {
        case Kind::Camera: case Kind::Screen: case Kind::Window: case Kind::Ndi: case Kind::WebRtc:
            t.device = true;
            break;
        case Kind::SceneInput:
            t.device = true;
            break;
        case Kind::VideoFile:
            t.video = true;
            break;
        case Kind::Scene:
            if (depth < SourceFactory::kMaxSceneDepth) {
                if (const Scene *target = m_show->scene(d.sceneId)) {
                    const ClipGraph *tg = target->graph();
                    if (const NodeId producer = tg->outputSingleProducer()) {
                        const Stream ts = tg->evaluateVideoInput(producer);
                        if (!ts.layers.isEmpty())
                            scanLayer(tg, ts.layers.first(), depth + 1, t);
                    }
                }
            }
            break;
        default:
            break;
        }
    };

    // Pushes changed effect params into a preloaded stream; false means it has to be rebuilt.
    auto updatePreloadParams = [&](Preload &p, const Stream &stream, ClipGraph *graph,
                                   const QString &baseP, const QStringList &ovP) {
        if (p.composite || !p.source || p.chain.size() != size_t(stream.layers.size() - 1))
            return false;
        if (!SourceFactory::updateLayerParams(p.source.get(), stream.layers.first(), graph))
            return false;
        for (int i = 1; i < stream.layers.size(); ++i) {
            if (!SourceFactory::updateLayerParams(p.chain[i - 1].source.get(), stream.layers[i], graph))
                return false;
        }
        p.baseParams = baseP;
        p.overlayParams = ovP;
        return true;
    };

    // The preload for `scene` if it matches what the deck wants, removed from the pool.
    auto takePreload = [&](const Scene *scene, const Stream &stream, const QString &dBase,
                           const QStringList &dOv, const QString &dBaseP,
                           const QStringList &dOvP) -> std::optional<Preload> {
        auto it = m_preloads.find(scene->id());
        if (it == m_preloads.end())
            return std::nullopt;
        Preload &p = it->second;
        bool match = p.scene == scene && p.source && sameStream(dBase, dOv, p.base, p.overlays);
        if (match && (dBaseP != p.baseParams || dOvP != p.overlayParams))
            match = updatePreloadParams(p, stream, scene->graph(), dBaseP, dOvP);
        if (!match)
            return std::nullopt;
        std::optional<Preload> taken(std::move(p));
        m_preloads.erase(it);
        return taken;
    };

    auto clearDeck = [&](Deck deck) {
        if (isLive(deck)) out->clearDeckLive();
        else              out->clearDeckStaging();
        m_deckController->setActiveNode(deck, 0);
    };

    auto pushDeck = [&](Deck deck, const Stream &stream, const QString &dBase, const QStringList &dOv,
                        const QString &dBaseP, const QStringList &dOvP, const PostWrap *post) {
        const int di = static_cast<int>(deck);
        ClipGraph *graph = graphs[di];
        GraphRuntime *runtime = scenes[di] ? scenes[di]->runtime() : nullptr;
        const bool startPlayback = isLive(deck);
        QString &curBase = m_deckBase[di];
        QStringList &curOv = m_deckOverlays[di];
        QString &curBaseP = m_deckBaseParams[di];
        QStringList &curOvP = m_deckOverlayParams[di];
        DeckUi &ui = m_deckUi[di];

        if (stream.layers.isEmpty()) {
            clearDeck(deck);
            m_deckController->stopDeckAudio(deck);
            ui = DeckUi{};
            curBase.clear(); curOv.clear();
            curBaseP.clear(); curOvP.clear();
            return;
        }
        const Layer base = stream.layers.first();

        auto applyBaseFor = [&](const Layer &b, bool composite) {
            const float cx = composite ? 0.f : b.cropX, cy = composite ? 0.f : b.cropY;
            const float cw = composite ? 1.f : b.cropW, ch = composite ? 1.f : b.cropH;
            const bool fh = composite ? false : b.flipH, fv = composite ? false : b.flipV;
            if (isLive(deck)) {
                out->setBaseLive(b.baseX, b.baseY, b.baseW, b.baseH);
                out->setCropLive(cx, cy, cw, ch);
                out->setFlipLive(fh, fv);
                out->setCanvasSizeLive(stream.canvasWidth, stream.canvasHeight);
            } else {
                out->setBaseStaging(b.baseX, b.baseY, b.baseW, b.baseH);
                out->setCropStaging(cx, cy, cw, ch);
                out->setFlipStaging(fh, fv);
                out->setCanvasSizeStaging(stream.canvasWidth, stream.canvasHeight);
            }
        };

        if (post) {
            const Layer innerLayer = post->inner.layers.first();
            const NodeId primaryId = innerLayer.composite
                ? (innerLayer.composite->layers.isEmpty() ? 0 : innerLayer.composite->layers.first().inputNodeId)
                : innerLayer.inputNodeId;
            if (primaryId && graph->hasNode(primaryId)) {
                const auto st = DeckController::deckUiState(graph->sourceDescriptor(primaryId),
                                                            graph->sourceName(primaryId));
                ui.name = st.name; ui.hasTransport = st.hasTransport;
            } else {
                ui = DeckUi{};
            }
            if (sameStream(dBase, dOv, curBase, curOv)) {
                if (dBaseP == curBaseP && dOvP == curOvP) {
                    applyBaseFor(base, true);
                    return;
                }
                bool updated;
                {
                    SourceFactory::SceneInputScope scope({}, [&](MediaSource *content) {
                        return SourceFactory::updateLayerParams(content, innerLayer, graph);
                    });
                    updated = SourceFactory::updateLayerParams(
                        isLive(deck) ? out->sourceLive() : out->sourceStaging(), base, postGraph);
                }
                if (updated) {
                    curBaseP = dBaseP; curOvP = dOvP;
                    out->refreshDeckFrame(deck);
                    applyBaseFor(base, true);
                    return;
                }
            }
            std::unique_ptr<MediaSource> src;
            {
                std::optional<Preload> pre = takePreload(scenes[di], post->inner, post->innerBase, post->innerOv,
                                                         post->innerBaseP, post->innerOvP);
                std::unique_ptr<MediaSource> innerSource = pre ? std::move(pre->source) : nullptr;
                SourceFactory::SceneInputScope scope([&]() -> std::unique_ptr<MediaSource> {
                    if (innerSource)
                        return std::move(innerSource);
                    return SourceFactory::buildLayerSource(innerLayer, graph, runtime);
                }, {});
                src = SourceFactory::buildLayerSource(base, postGraph, postScene->runtime());
            }
            if (!src) {
                clearDeck(deck);
                curBase.clear(); curOv.clear();
                curBaseP.clear(); curOvP.clear();
                return;
            }
            m_deckController->assignCompositeToDeck(std::move(src), primaryId, deck, startPlayback);
            applyBaseFor(base, true);
            if (isLive(deck)) out->setNodeChainLive({});
            else       out->setNodeChainStaging({});
            curBase = dBase; curOv = dOv;
            curBaseP = dBaseP; curOvP = dOvP;
            return;
        }

        if (base.composite) {
            const NodeId primaryId = base.composite->layers.isEmpty()
                ? 0 : base.composite->layers.first().inputNodeId;
            if (primaryId && graph->hasNode(primaryId)) {
                const SourceDescriptor pd = graph->sourceDescriptor(primaryId);
                const auto st = DeckController::deckUiState(pd, graph->sourceName(primaryId));
                ui.name = st.name; ui.hasTransport = st.hasTransport;
            } else {
                ui = DeckUi{};
            }
            if (sameStream(dBase, dOv, curBase, curOv) && dBaseP == curBaseP && dOvP == curOvP) {
                applyBaseFor(base, true);
            } else {
                std::unique_ptr<MediaSource> src;
                if (auto pre = takePreload(scenes[di], stream, dBase, dOv, dBaseP, dOvP))
                    src = std::move(pre->source);
                else
                    src = SourceFactory::buildLayerSource(base, graph, runtime);
                if (!src) {
                    clearDeck(deck);
                    curBase.clear(); curOv.clear();
                    return;
                }
                m_deckController->assignCompositeToDeck(std::move(src), primaryId, deck, startPlayback);
                applyBaseFor(base, true);
                if (isLive(deck)) out->setNodeChainLive({});
                else       out->setNodeChainStaging({});
                curBase = dBase; curOv = dOv;
                curBaseP = dBaseP; curOvP = dOvP;
            }
            return;
        }

        if (!graph->hasNode(base.inputNodeId))
            return;
        const SourceDescriptor desc = graph->sourceDescriptor(base.inputNodeId);
        const QString name = graph->sourceName(base.inputNodeId);
        const auto st = DeckController::deckUiState(desc, name);
        ui.name = st.name; ui.hasTransport = st.hasTransport;

        auto applyOverlayPlacements = [&]() {
            for (int i = 1; i < stream.layers.size(); ++i) {
                const Layer &l = stream.layers[i];
                out->setChainPlacement(deck, i - 1, l.cropX, l.cropY, l.cropW, l.cropH,
                                       l.flipH, l.flipV, l.baseX, l.baseY, l.baseW, l.baseH, l.visible);
            }
        };

        // Same structure, different param values: push them into the live decorators. If any
        // decorator cannot take them, fall through to a full rebuild.
        bool forceRebuild = false;
        const bool sameStructure = sameStream(dBase, dOv, curBase, curOv);
        if (sameStructure && (dBaseP != curBaseP || dOvP != curOvP)) {
            bool ok = SourceFactory::updateLayerParams(
                isLive(deck) ? out->sourceLive() : out->sourceStaging(), base, graph);
            const auto &chain = isLive(deck) ? out->chainSourcesLive() : out->chainSourcesStaging();
            ok = ok && chain.size() == size_t(stream.layers.size() - 1);
            for (int i = 1; ok && i < stream.layers.size(); ++i)
                ok = SourceFactory::updateLayerParams(chain[i - 1].source.get(), stream.layers[i], graph);
            if (ok) {
                curBaseP = dBaseP; curOvP = dOvP;
                out->refreshDeckFrame(deck);
            } else {
                forceRebuild = true;
            }
        }

        std::vector<int> perm(dOv.size(), 0);
        bool permutable = false;
        if (!sameStructure && dBase == curBase && !curBase.isEmpty() && isPermutation(dOv, curOv)) {
            QVector<bool> used(curOv.size(), false);
            permutable = dBaseP == curBaseP;
            for (int i = 0; i < dOv.size(); ++i)
                for (int j = 0; j < curOv.size(); ++j)
                    if (!used[j] && curOv[j] == dOv[i]) {
                        perm[i] = j; used[j] = true;
                        permutable = permutable && curOvP.value(j) == dOvP.value(i);
                        break;
                    }
        }

        if (sameStructure && !forceRebuild) {
            applyBaseFor(base, false);
            applyOverlayPlacements();
        } else if (permutable) {
            out->reorderChain(deck, perm);
            applyBaseFor(base, false);
            applyOverlayPlacements();
            curOv = dOv;
            curOvP = dOvP;
        } else {
            std::optional<Preload> pre = takePreload(scenes[di], stream, dBase, dOv, dBaseP, dOvP);
            m_deckController->assignNodeToDeck(base.inputNodeId, deck, base.sourceEffects, startPlayback,
                                               pre ? std::move(pre->source) : nullptr);
            applyBaseFor(base, false);
            std::vector<Compositor::NodeChainSource> chain;
            if (pre) {
                chain = std::move(pre->chain);
            } else {
                Stream overlay;
                overlay.canvasWidth = stream.canvasWidth;
                overlay.canvasHeight = stream.canvasHeight;
                for (int i = 1; i < stream.layers.size(); ++i)
                    overlay.layers.push_back(stream.layers[i]);
                chain = SourceFactory::buildStream(overlay, graph, runtime);
            }
            if (isLive(deck)) out->setNodeChainLive(std::move(chain));
            else       out->setNodeChainStaging(std::move(chain));
            m_obsIntegration->onClipTriggered(desc);
            curBase = dBase; curOv = dOv;
            curBaseP = dBaseP; curOvP = dOvP;
        }
    };

    for (const Deck deck : {Deck::Live, Deck::Staging}) {
        const int di = static_cast<int>(deck);
        const PostWrap &w = wraps[di];
        if (w.on)
            pushDeck(deck, postStream, w.base, {}, w.baseP, {}, &w);
        else
            pushDeck(deck, streams[di], dBase[di], dOv[di], dBaseP[di], dOvP[di], nullptr);
    }

    // Keep a built source ready for every resident scene that is not on a deck. Structural changes
    // rebuild it, param-only changes update it in place.
    std::unordered_set<QString> preloadWanted;
    for (Scene *sc : m_show->scenes()) {
        if (!sc->keepResident() || sc == scenes[0] || sc == scenes[1])
            continue;
        ClipGraph *g = sc->graph();
        Stream st;
        if (const NodeId producer = g->outputSingleProducer())
            st = g->evaluateVideoInput(producer);
        if (st.layers.isEmpty())
            continue;
        QString base, baseP;
        QStringList ov, ovP;
        keysOf(g, st, base, ov, baseP, ovP);
        TreeTraits all;
        TreeTraits baseTraits;
        scanLayer(g, st.layers.first(), 0, baseTraits);
        all = baseTraits;
        std::vector<bool> primeOverlay;
        for (int i = 1; i < st.layers.size(); ++i) {
            TreeTraits t;
            scanLayer(g, st.layers[i], 0, t);
            all.device = all.device || t.device;
            primeOverlay.push_back(!t.video);
        }
        if (all.device)
            continue;
        preloadWanted.insert(sc->id());

        auto it = m_preloads.find(sc->id());
        if (it != m_preloads.end() && it->second.scene == sc
            && sameStream(base, ov, it->second.base, it->second.overlays)) {
            Preload &p = it->second;
            if ((baseP == p.baseParams && ovP == p.overlayParams)
                || updatePreloadParams(p, st, g, baseP, ovP))
                continue;
        }

        Preload p;
        p.scene = sc;
        p.base = base; p.overlays = ov;
        p.baseParams = baseP; p.overlayParams = ovP;
        const Layer baseLayer = st.layers.first();
        if (baseLayer.composite) {
            p.composite = true;
            p.source = SourceFactory::buildLayerSource(baseLayer, g, sc->runtime());
        } else if (g->hasNode(baseLayer.inputNodeId)) {
            p.source = DeckController::buildNodeSource(g, sc->runtime(), baseLayer.inputNodeId,
                                                       baseLayer.sourceEffects);
            Stream overlay;
            overlay.canvasWidth = st.canvasWidth;
            overlay.canvasHeight = st.canvasHeight;
            for (int i = 1; i < st.layers.size(); ++i)
                overlay.layers.push_back(st.layers[i]);
            p.chain = SourceFactory::buildStream(overlay, g, sc->runtime());
        }
        if (p.source && !baseTraits.video)
            out->primeSource(p.source.get());
        for (size_t i = 0; i < p.chain.size(); ++i) {
            if (p.chain[i].source && primeOverlay[i])
                out->primeSource(p.chain[i].source.get());
        }
        m_preloads[sc->id()] = std::move(p);
    }
    for (auto it = m_preloads.begin(); it != m_preloads.end();) {
        if (preloadWanted.count(it->first))
            ++it;
        else
            it = m_preloads.erase(it);
    }

    applyLiveEndAction();

    m_outputHub->setActiveDeckNodes(m_deckController->activeNode(Deck::Live), m_deckController->activeNode(Deck::Staging));
    m_pushing = false;
    emit decksChanged();
}

const MediaSource *AppController::preloadedSource(const QString &sceneId) const
{
    const auto it = m_preloads.find(sceneId);
    return it == m_preloads.end() ? nullptr : it->second.source.get();
}

// ── Sources / media ───────────────────────────────────────────────────────────

NodeId AppController::addSourceFromDescriptor(const SourceDescriptor &desc, const QImage &thumb)
{
    const NodeId id = graphRuntime()->addSourceNode(desc, thumb, std::exchange(m_pendingSourcePos, QPointF(qQNaN(), qQNaN())));
    if (id && (desc.kind == SourceDescriptor::Kind::VideoFile || desc.kind == SourceDescriptor::Kind::Image)
        && !desc.path.isEmpty() && QFileInfo(desc.path).isFile()) {
        m_clipManager.addFiles({desc.path});
    }
    if (id)
        graphController()->select({QVariant::fromValue<quint64>(id)});
    mcpBumpRevision();
    return id;
}

void AppController::importFiles(const QStringList &paths, qreal x, qreal y)
{
    if (paths.isEmpty())
        return;
    QPointF at = qIsNaN(x) || qIsNaN(y) ? m_pendingSourcePos : QPointF(x, y);
    m_pendingSourcePos = QPointF(qQNaN(), qQNaN());
    m_clipManager.addFiles(paths);
    QVariantList added;
    for (const QString &path : paths) {
        if (!ClipManager::isMediaPath(path))
            continue;
        if (const NodeId id = graphRuntime()->addClipNode(path, {}, at))
            added.append(QVariant::fromValue<quint64>(id));
        at += QPointF(30, 30);
    }
    if (!added.isEmpty())
        graphController()->select(added);
    mcpBumpRevision();
}

void AppController::addToLibrary(const QStringList &paths)
{
    if (!paths.isEmpty())
        m_clipManager.addFiles(paths);
}

void AppController::importFolder(const QString &path)
{
    if (path.isEmpty())
        return;
    m_clipManager.addFolder(path);
}

void AppController::requestAddFiles(qreal x, qreal y)
{
    m_pendingSourcePos = QPointF(x, y);
    emit filePickRequested(QStringLiteral("addFiles"), tr("Add Media Files"), QStringLiteral("openMany"),
                           {tr("Media Files (%1)").arg(MediaFormats::globPattern(true, true, true))}, QString());
}

void AppController::requestAddFolder()
{
    emit filePickRequested(QStringLiteral("addFolder"), tr("Add Media Folder"), QStringLiteral("folder"),
                           {}, QString());
}

quint64 AppController::addVideoUrl(const QString &url, const QString &displayName)
{
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty())
        return 0;
    QString name = displayName.trimmed();
    if (name.isEmpty()) {
        name = QUrl(trimmed).fileName();
        if (name.isEmpty())
            name = tr("Network Video");
    }
    if (!hasStream(MediaProbe::probe(trimmed), StreamInfo::Type::Video)) {
        emit errorOccurred(tr("Could not open or play the video from URL:\n%1\n\n"
                              "Please check the URL and ensure the video stream is accessible and valid.")
                               .arg(trimmed));
        return 0;
    }
    const NodeId id = graphRuntime()->addClipNode(trimmed, ThumbHelper::makeIconThumb(ThumbHelper::Names::Link),
                                             std::exchange(m_pendingSourcePos, QPointF(qQNaN(), qQNaN())));
    if (id)
        renameNode(id, name);
    mcpBumpRevision();
    return id;
}

quint64 AppController::addSourceFromMap(const QVariantMap &descriptor, const QPointF &pos)
{
    mcpBumpRevision();
    return clipGraph()->addNode(ClipGraph::NodeType::Input, pos, {{"source", descriptor}});
}

void AppController::removeNode(quint64 nodeId)
{
    if (!clipGraph()->hasNode(nodeId))
        return;
    clipGraph()->removeNode(nodeId);
    if (m_deckController->activeNode(Deck::Live) == nodeId) m_deckController->setActiveNode(Deck::Live, 0);
    if (m_deckController->activeNode(Deck::Staging) == nodeId) m_deckController->setActiveNode(Deck::Staging, 0);
    m_pushTimer->stop();
    pushDecks();
    mcpBumpRevision();
}

void AppController::renameNode(quint64 nodeId, const QString &name)
{
    const ClipGraph::Node *n = clipGraph()->node(nodeId);
    if (!n)
        return;
    if (n->type == ClipGraph::NodeType::Input) {
        SourceDescriptor desc = clipGraph()->sourceDescriptor(nodeId);
        desc.displayName = name;
        graphController()->setSourceDescriptor(nodeId, desc);
    } else {
        graphController()->setParams(nodeId, {{"name", name.trimmed()}});
    }
    mcpBumpRevision();
}

void AppController::linkNodeObsScene(quint64 nodeId, const QString &sceneName)
{
    SourceDescriptor desc = clipGraph()->sourceDescriptor(nodeId);
    desc.obsSceneName = sceneName;
    graphController()->setSourceDescriptor(nodeId, desc);
}

int AppController::nodeThumbnailRevision(quint64 nodeId) const { return graphRuntime()->thumbnailRevision(nodeId); }

void AppController::previewNode(quint64 nodeId)
{
    if (m_shuttingDown || !m_show->editedScene())
        return;
    if (nodeId == m_previewNodeId && m_previewRuntime == graphRuntime()) {
        clearNodePreview();
        return;
    }
    const ClipGraph::Node *n = clipGraph()->node(nodeId);
    using NT = ClipGraph::NodeType;
    if (!n || (n->type != NT::Input && n->type != NT::Process && n->type != NT::Layer))
        return;
    clearNodePreview();
    m_previewRuntime = graphRuntime();
    m_previewNodeId = nodeId;
    m_previewRuntime->setProbeNode(nodeId);
    emit previewNodeChanged();
    emit previewFrameChanged();
}

void AppController::clearNodePreview()
{
    if (m_previewNodeId == 0)
        return;
    if (m_previewRuntime)
        m_previewRuntime->setProbeNode(0);
    m_previewRuntime = nullptr;
    m_previewNodeId = 0;
    emit previewNodeChanged();
    emit previewFrameChanged();
}

QString AppController::previewNodeName() const
{
    if (!m_previewRuntime || !m_previewNodeId)
        return {};
    const ClipGraph *g = m_previewRuntime->graph();
    const ClipGraph::Node *n = g->node(m_previewNodeId);
    if (!n)
        return {};
    QString name = n->type == ClipGraph::NodeType::Input ? g->sourceName(m_previewNodeId)
                                                         : n->params.value(QStringLiteral("name")).toString();
    if (name.isEmpty())
        name = n->title.isEmpty() ? tr("Node %1").arg(m_previewNodeId) : n->title;
    return name;
}

QString AppController::previewImageUrl() const
{
    if (!m_previewRuntime)
        return {};
    const int rev = m_previewRuntime->thumbnailRevision(GraphRuntime::kProbeThumbId);
    if (rev == 0)
        return {};
    return QStringLiteral("image://nodethumb/%1?v=%2").arg(GraphRuntime::kProbeThumbId).arg(rev);
}

void AppController::setVisibleNodeIds(const QVariantList &ids)
{
    if (m_shuttingDown || !m_show->editedScene())
        return;
    GraphRuntime *rt = graphRuntime();
    if (m_thumbRuntime && m_thumbRuntime != rt)
        m_thumbRuntime->setVisibleNodes({});
    m_thumbRuntime = rt;
    QVector<NodeId> list;
    for (const QVariant &v : ids)
        list.append(v.toULongLong());
    rt->setVisibleNodes(list);
}

void AppController::startOscLearn() { m_oscServer->startLearn(); }

void AppController::cancelOscLearn() { m_oscServer->cancelLearn(); }

QVariantList AppController::oscControls() const { return m_oscServer->recentControls(); }

double AppController::modulatorValue(quint64 nodeId) const { return graphRuntime()->modulatorValue(nodeId); }
QVariant AppController::expressionInput(quint64 nodeId, const QString &name) const { return graphRuntime()->expressionInput(nodeId, name); }

QVariantMap AppController::expressionInputRange(quint64 nodeId, const QString &name) const { return graphRuntime()->expressionInputRange(nodeId, name); }

QVariantMap AppController::analyzerBands(quint64 nodeId) const { return graphRuntime()->analyzerBands(nodeId); }

bool AppController::runScript(quint64 nodeId) { return graphRuntime()->runScript(nodeId); }

QString AppController::scriptError(quint64 nodeId) const { return graphRuntime()->scriptError(nodeId); }

QStringList AppController::scriptLog(quint64 nodeId) const { return graphRuntime()->scriptLog(nodeId); }

QString AppController::expressionError(quint64 nodeId, const QString &name) const
{
    return graphRuntime()->expressionError(nodeId, name);
}

ScriptBinding AppController::scriptBindingFor(NodeId dataNodeId) const
{
    return graphRuntime()->scriptBindingFor(dataNodeId);
}

bool AppController::mcpUpdateSource(NodeId id, const SourceDescriptor &desc, const QImage &thumb)
{
    if (!clipGraph()->setSourceDescriptor(id, desc))
        return false;
    if (!thumb.isNull())
        graphRuntime()->setThumbnail(id, thumb);
    pushDecks();
    mcpBumpRevision();
    return true;
}

bool AppController::mcpRenameClip(NodeId id, const QString &name)
{
    if (!clipGraph()->hasNode(id))
        return false;
    renameNode(id, name);
    return true;
}

bool AppController::mcpRemoveClip(NodeId id)
{
    if (!clipGraph()->hasNode(id))
        return false;
    removeNode(id);
    return true;
}

// ── Session ───────────────────────────────────────────────────────────────────

QJsonObject AppController::currentSessionJson(const QString &sessionFilePath) const
{
    return m_sessionManager->buildJson(
        faderValue(), m_hotkeyManager->hotkeysJson(),
        sessionFilePath.isEmpty() ? SessionManager::autosavePath() : sessionFilePath);
}

void AppController::performAutosave()
{
    m_sessionManager->saveAutosave(currentSessionJson());
}

void AppController::setSessionPath(const QString &path)
{
    if (m_sessionPath == path)
        return;
    m_sessionPath = path;
    emit sessionPathChanged();
}

void AppController::addRecent(const QString &path)
{
    QSettings s;
    QStringList list = s.value(QStringLiteral("session/recent")).toStringList();
    list.removeAll(path);
    list.prepend(path);
    while (list.size() > kMaxRecentSessions)
        list.removeLast();
    s.setValue(QStringLiteral("session/recent"), list);
    emit recentSessionsChanged();
}

void AppController::clearRecentSessions()
{
    QSettings().remove(QStringLiteral("session/recent"));
    emit recentSessionsChanged();
}

bool AppController::loadSessionFile(const QString &path)
{
    m_deckController->setActiveNode(Deck::Live, 0);
    m_deckController->setActiveNode(Deck::Staging, 0);
    m_deckController->stopDeckAudio(Deck::Live);
    m_deckController->stopDeckAudio(Deck::Staging);
    for (int i = 0; i < 2; ++i) {
        m_deckBase[i].clear();
        m_deckOverlays[i].clear();
    }
    m_liveBlack = false;
    if (!m_sessionManager->loadFromFile(path))
        return false;
    VenueProfile venueFile;
    if (VenueProfile::loadFile(QFileInfo(path).absoluteDir().filePath(QString::fromUtf8(VenueProfile::kFileName)), venueFile))
        applyVenue(venueFile, false);
    return true;
}

void AppController::onSessionLoaded()
{
    m_hotkeyManager->restoreHotkeys(m_sessionManager->restoredHotkeys());
    m_transitionCtrl->setFaderValue(m_sessionManager->restoredTransitionProgress());
    applyTransition(m_show->defaultTransition().mode, m_show->defaultTransition().durationMs);
    m_pushTimer->start();

    m_dirty = false;
    emit sessionDirtyChanged();
    emit sessionLoaded();
}

void AppController::doNewSession()
{
    m_show->reset();
    m_deckController->setActiveNode(Deck::Live, 0);
    m_deckController->setActiveNode(Deck::Staging, 0);
    m_deckController->stopDeckAudio(Deck::Live);
    m_deckController->stopDeckAudio(Deck::Staging);
    m_compositor->clearDeckLive();
    m_compositor->clearDeckStaging();
    for (int i = 0; i < 2; ++i) {
        m_deckBase[i].clear();
        m_deckOverlays[i].clear();
        m_deckUi[i] = DeckUi{};
    }
    m_liveBlack = false;
    setSessionPath(QString());
    m_dirty = false;
    emit sessionDirtyChanged();
    emit decksChanged();
}

void AppController::newSession()
{
    if (m_dirty)
        emit confirmRequested(QStringLiteral("newSession"), tr("New Session"),
                              tr("Discard unsaved changes and start a new session?"));
    else
        doNewSession();
}

void AppController::doOpenSession(const QString &path)
{
    if (loadSessionFile(path)) {
        setSessionPath(path);
        addRecent(path);
    }
    m_dirty = false;
    emit sessionDirtyChanged();
}

void AppController::openSession(const QString &path)
{
    if (path.isEmpty())
        return;
    if (m_dirty)
        emit confirmRequested(QStringLiteral("openSession:") + path, tr("Open Session"),
                              tr("Discard unsaved changes and open this session?"));
    else
        doOpenSession(path);
}

void AppController::saveSession()
{
    if (m_sessionPath.isEmpty())
        requestSaveSessionAs();
    else
        saveSessionAs(m_sessionPath);
}

void AppController::saveSessionAs(const QString &pathIn)
{
    const QString path = MainWindowUtils::ensureExtension(pathIn, QString::fromUtf8(SessionManager::kSessionExtension));
    if (!m_sessionManager->writeSessionFile(currentSessionJson(path), path)) {
        emit errorOccurred(tr("Cannot write to file:\n%1").arg(path));
        return;
    }
    setSessionPath(path);
    addRecent(path);
    m_dirty = false;
    emit sessionDirtyChanged();
}

void AppController::requestOpenSession()
{
    emit filePickRequested(QStringLiteral("openSession"), tr("Open Session"), QStringLiteral("open"),
                           {sessionFilter()}, QString());
}

void AppController::requestSaveSessionAs()
{
    emit filePickRequested(QStringLiteral("saveSession"), tr("Save Session"), QStringLiteral("save"),
                           {sessionFilter()}, m_sessionPath);
}

void AppController::requestExportProject()
{
    emit filePickRequested(QStringLiteral("exportProject"), tr("Export Project"), QStringLiteral("save"),
                           {projectFilter()}, QString());
}

void AppController::requestImportProject()
{
    emit filePickRequested(QStringLiteral("importProject"), tr("Import Project"), QStringLiteral("open"),
                           {projectFilter()}, QString());
}

void AppController::exportProject(const QString &packagePathIn)
{
    const QString path = MainWindowUtils::ensureExtension(packagePathIn, QString::fromUtf8(ProjectPackager::kExtension));
    QVector<const ClipGraph *> graphs;
    for (const Scene *scene : m_show->scenes())
        graphs.append(scene->graph());
    const ProjectPackager::Report report = ProjectPackager::exportPackage(currentSessionJson(), graphs, path, m_venue->toJson());
    if (!report.success) {
        emit errorOccurred(report.error.isEmpty() ? tr("Export failed.") : report.error);
        return;
    }
    QString message = tr("Exported %1 asset(s) to:\n%2").arg(report.assetCount).arg(path);
    if (!report.warnings.isEmpty())
        message += tr("\n\nNotes:\n%1").arg(report.warnings.join('\n'));
    emit infoMessage(tr("Export Project"), message);
}

void AppController::importProject(const QString &packagePath, const QString &extractDir)
{
    const ProjectPackager::ImportResult result = ProjectPackager::importPackage(packagePath, extractDir, true);
    if (!result.success) {
        emit errorOccurred(result.error.isEmpty() ? tr("Import failed.") : result.error);
        return;
    }
    doOpenSession(result.sessionPath);
    if (!result.warnings.isEmpty())
        emit infoMessage(tr("Import Project"), tr("Project imported with notes:\n%1").arg(result.warnings.join('\n')));
}

void AppController::recoverFrom(const QString &sessionFile)
{
    if (!sessionFile.isEmpty() && QFile::exists(sessionFile))
        loadSessionFile(sessionFile);
}

bool AppController::mcpSaveSession(const QString &path)
{
    const QString out = MainWindowUtils::ensureExtension(path, QString::fromUtf8(SessionManager::kSessionExtension));
    return m_sessionManager->writeSessionFile(currentSessionJson(out), out);
}

bool AppController::mcpLoadSession(const QString &path)
{
    loadSessionFile(path);
    return true;
}

// ── Dialog answers ────────────────────────────────────────────────────────────

void AppController::requestConfirm(const QString &title, const QString &text, std::function<void(bool)> answer)
{
    const QString id = QStringLiteral("callback:") + QString::number(++m_nextConfirmId);
    m_confirmCallbacks.insert(id, std::move(answer));
    emit confirmRequested(id, title, text);
}

void AppController::confirmAnswered(const QString &id, bool accepted)
{
    if (const auto callback = m_confirmCallbacks.take(id)) {
        callback(accepted);
        return;
    }
    if (!accepted)
        return;
    if (id == QLatin1String("clearAll")) {
        m_show->editedScene()->clearGraph();
        emit decksChanged();
    } else if (id == QLatin1String("newSession")) {
        doNewSession();
    } else if (id.startsWith(QLatin1String("openSession:"))) {
        doOpenSession(id.mid(int(strlen("openSession:"))));
    }
}

void AppController::filePicked(const QString &id, const QStringList &paths)
{
    if (paths.isEmpty()) {
        cancelPendingSourcePos();
        return;
    }
    const QString first = paths.first();
    if (id == QLatin1String("openSession")) {
        openSession(first);
    } else if (id == QLatin1String("saveSession")) {
        saveSessionAs(first);
    } else if (id == QLatin1String("exportProject")) {
        exportProject(first);
    } else if (id == QLatin1String("importProject")) {
        const QFileInfo info(first);
        emit filePickRequested(QStringLiteral("importExtract:") + first, tr("Extract Project To"),
                               QStringLiteral("folder"), {},
                               info.absolutePath() + QDir::separator() + info.completeBaseName());
    } else if (id.startsWith(QLatin1String("importExtract:"))) {
        importProject(id.mid(int(strlen("importExtract:"))), first);
    } else if (id == QLatin1String("addFiles")) {
        importFiles(paths);
    } else if (id == QLatin1String("addFolder")) {
        importFolder(first);
    } else if (id == QLatin1String("outputDir")) {
        setOutputDir(first);
        const QString follow = m_pendingAfterOutputDir;
        m_pendingAfterOutputDir.clear();
        if (follow == QLatin1String("startRecording"))
            startRecording();
        else if (follow == QLatin1String("recordingSettings"))
            openRecordingSettings();
    }
}

void AppController::refreshOutputsList()
{
    emit outputsChanged();
}

// ── Outputs / recording ───────────────────────────────────────────────────────

void AppController::showOutputWindow()
{
    QQuickWindow *window = nullptr;
    for (const auto &w : m_outputHub->mirrorOutputs()) {
        if (w) { window = w; break; }
    }
    if (!window)
        window = m_outputHub->addMirrorOutput(tr("CutWire Prism - Program Output"));
    if (!window)
        return;
    window->setFlag(Qt::WindowStaysOnTopHint, m_stayOnTop);
    window->show();
    window->raise();
    window->requestActivate();
    pushDecks();
    emit outputsChanged();
}

void AppController::hideOutputWindow()
{
    for (const auto &w : m_outputHub->mirrorOutputs()) {
        if (w)
            w->hide();
    }
    emit outputsChanged();
}

void AppController::addPreviewOutput()
{
    if (QQuickWindow *w = m_outputHub->addMirrorOutput(tr("CutWire Prism - Preview Output"))) {
        w->raise();
        w->requestActivate();
    }
    emit outputsChanged();
}

bool AppController::setOutputEnabled(const QString &id, bool on)
{
    if (id == QLatin1String("window")) {
        if (on) showOutputWindow(); else hideOutputWindow();
        return true;
    }
    if (id == QLatin1String("ndi")) {
        const bool ok = m_outputHub->setNdiOutputEnabled(on);
        if (!ok && on)
            emit errorOccurred(m_outputHub->ndiAvailable()
                                   ? tr("Could not start NDI program output.")
                                   : tr("NDI is not available. Install the NDI SDK and rebuild CutWire Prism."));
        emit outputsChanged();
        return ok;
    }
    if (id == QLatin1String("virtualCamera")) {
        const bool ok = m_outputHub->setVirtualCameraEnabled(on);
        if (!ok && on) {
            const QString dev = m_outputHub->virtualCameraDevicePath();
#ifdef Q_OS_LINUX
            emit errorOccurred(tr("Could not start virtual camera output on %1.\n\n"
                                  "Ensure v4l2loopback is loaded:\n  sudo modprobe v4l2loopback\n\n"
                                  "You may need to specify a device path in settings if the "
                                  "loopback device is not at the default location.")
                                   .arg(dev.isEmpty() ? tr("(unknown device)") : dev));
#else
            emit errorOccurred(tr("Could not start virtual camera output (%1).\n\n"
                                  "Another application may already be using the virtual camera, "
                                  "or softcam.dll may be missing next to prism.exe.")
                                   .arg(dev.isEmpty() ? QStringLiteral("DirectShow Softcam") : dev));
#endif
        }
        emit outputsChanged();
        return ok;
    }
    return false;
}

bool AppController::ensureOutputDir(const QString &followUpId)
{
    if (RecordingOptions::hasChosenOutputDir())
        return true;
    m_pendingAfterOutputDir = followUpId;
    emit filePickRequested(QStringLiteral("outputDir"), tr("Choose a folder to save recordings and captures"),
                           QStringLiteral("folder"), {},
                           QStandardPaths::writableLocation(QStandardPaths::MoviesLocation));
    return false;
}

bool AppController::startRecording()
{
    if (!ensureOutputDir(QStringLiteral("startRecording")))
        return false;
    m_outputHub->setOutputDir(RecordingOptions::loadSaved().effectiveOutputDir());
    return m_outputHub->startProgramRecording();
}

void AppController::stopRecording()
{
    m_outputHub->stopAllRecording();
}

void AppController::dropMarker(const QString &label)
{
    if (m_outputHub->isRecording() && !label.isEmpty())
        m_outputHub->addRecordingMarker(label);
}

bool AppController::mcpStartRecording(const QString &dir, QString *error)
{
    QString outDir = dir;
    if (outDir.isEmpty()) {
        if (!RecordingOptions::hasChosenOutputDir()) {
            if (error)
                *error = tr("No save location. Pass dir or set it in the recording panel.");
            return false;
        }
        outDir = RecordingOptions::loadSaved().effectiveOutputDir();
    } else {
        RecordingOptions::saveOutputDir(outDir);
    }
    m_outputHub->setOutputDir(outDir);
    if (!m_outputHub->startProgramRecording()) {
        if (error)
            *error = tr("Could not start program recording");
        return false;
    }
    mcpBumpRevision();
    return true;
}

QVariantList AppController::captureLayers() const
{
    QVariantList list;
    const auto layers = FrameCaptureHelper::enumerateLayers(m_compositor.get(), m_deckController);
    for (int i = 0; i < layers.size(); ++i)
        list.append(QVariantMap{{"label", layers[i].label}, {"index", i}});
    return list;
}

QVariantMap AppController::captureFrame(int layerIndex, bool savePng, bool addAsElement, bool holdAsStill)
{
    const auto layers = FrameCaptureHelper::enumerateLayers(m_compositor.get(), m_deckController);
    if (layerIndex < 0 || layerIndex >= layers.size())
        return {{"ok", false}, {"error", tr("No layers are available to capture.")}};

    const auto layer = layers.at(layerIndex);
    const QImage frame = FrameCaptureHelper::captureLayer(m_compositor.get(), layer);
    if (frame.isNull())
        return {{"ok", false}, {"error", tr("Could not capture a frame from \"%1\".").arg(layer.label)}};

    QString savedPath;
    if (savePng || addAsElement) {
        if (!ensureOutputDir(QString()))
            return {{"ok", false}, {"error", tr("No save location set.")}};
        savedPath = FrameCaptureHelper::savePng(
            frame, layer.label, RecordingOptions::loadSaved().effectiveOutputDir());
        if (savedPath.isEmpty() && !holdAsStill)
            return {{"ok", false}, {"error", tr("Captured the frame but could not save it to disk.")}};
    }

    bool held = false;
    if (holdAsStill && layer.kind != FrameCaptureHelper::LayerKind::Program) {
        const int chainIndex = layer.kind == FrameCaptureHelper::LayerKind::DeckChain ? layer.chainIndex : -1;
        m_compositor->holdLayerAsStill(layer.deck, chainIndex, frame);
        held = true;
    }

    if (addAsElement && !savedPath.isEmpty()) {
        SourceDescriptor desc;
        desc.kind = SourceDescriptor::Kind::Image;
        desc.path = savedPath;
        desc.displayName = tr("Capture %1").arg(QFileInfo(savedPath).completeBaseName());
        addSourceFromDescriptor(desc, frame.scaled(110, 65, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    return {{"ok", true}, {"path", savedPath}, {"held", held}, {"error", QString()}};
}

// ── App dialogs (shown by AppDialogs.qml) ─────────────────────────────────────

void AppController::setHotkeysSuspended(bool suspended) { m_hotkeyManager->setSuspended(suspended); }
void AppController::openHotkeyEditor() { emit appDialogRequested(QStringLiteral("hotkeys")); }
void AppController::openPreflight() { emit appDialogRequested(QStringLiteral("preflight")); }

void AppController::openRecordingSettings()
{
    if (!ensureOutputDir(QStringLiteral("recordingSettings")))
        return;
    emit appDialogRequested(QStringLiteral("recording"));
}

void AppController::openRemoteServerDialog() { emit appDialogRequested(QStringLiteral("remote")); }

void AppController::openOscSettings() { emit appDialogRequested(QStringLiteral("osc")); }

void AppController::openAgentAccess() { emit appDialogRequested(QStringLiteral("agent")); }

void AppController::connectObs() { emit appDialogRequested(QStringLiteral("obs")); }

void AppController::cancelPendingSourcePos()
{
    m_pendingSourcePos = QPointF(qQNaN(), qQNaN());
}

void AppController::requestAddSource(const QString &kind, qreal x, qreal y)
{
    m_pendingSourcePos = QPointF(x, y);
    if (kind == QLatin1String("scene")) {
        SourceDescriptor desc;
        desc.kind = SourceDescriptor::Kind::Scene;
        desc.displayName = tr("Scene");
        addSourceFromDescriptor(desc, {});
        return;
    }
    if (kind == QLatin1String("sceneInput")) {
        SourceDescriptor desc;
        desc.kind = SourceDescriptor::Kind::SceneInput;
        desc.displayName = tr("Scene input");
        addSourceFromDescriptor(desc, {});
        return;
    }
    if (kind.startsWith(QLatin1String("generator:"))) {
        const ShaderGeneratorSpec *spec = Generators::bySlug(kind.mid(10));
        if (!spec) {
            m_pendingSourcePos = QPointF(qQNaN(), qQNaN());
            return;
        }
        SourceDescriptor desc;
        desc.kind = SourceDescriptor::Kind::Shader;
        desc.preset = spec->slug;
        desc.displayName = spec->name;
        addSourceFromDescriptor(desc, {});
        return;
    }
    static const QStringList editorKinds = {QStringLiteral("shader"), QStringLiteral("svgTemplate"),
                                            QStringLiteral("text"), QStringLiteral("shape")};
    if (editorKinds.contains(kind))
        emit sourceEditorRequested(kind);
    else
        emit appDialogRequested(QStringLiteral("addSource:") + kind);
}

QVariantMap AppController::describeSessionFile(const QString &path) const
{
    QVariantMap out{{QStringLiteral("exists"), QFile::exists(path)},
                    {QStringLiteral("name"), QFileInfo(path).fileName()},
                    {QStringLiteral("savedAt"), QString()}};
    QFile file(path);
    QDateTime when;
    if (file.open(QIODevice::ReadOnly)) {
        const QString savedAt = QJsonDocument::fromJson(file.readAll()).object()
                                    .value(QStringLiteral("savedAt")).toString();
        when = QDateTime::fromString(savedAt, Qt::ISODate);
    }
    if (!when.isValid())
        when = QFileInfo(path).lastModified();
    out[QStringLiteral("savedAt")] = when.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss"));
    return out;
}

void AppController::applyOscSettings()
{
    if (!m_oscServer->applySettings())
        emit statusMessage(tr("OSC: could not listen on UDP port %1").arg(m_oscServer->port()), 8000);
}

void AppController::switchObsScene(const QString &scene) { m_obsIntegration->switchProgramScene(scene); }
void AppController::refreshObsScenes() { m_obsIntegration->refreshScenes(); }

// ── MCP inspect / capture ─────────────────────────────────────────────────────

QJsonObject AppController::mcpInspect(bool includeClips, bool detail, int sinceRevision, bool includeGraph) const
{
    using namespace prism::mcp;
    if (sinceRevision >= 0 && sinceRevision == m_mcpEditRevision)
        return ok({{QStringLiteral("unchanged"), true}, {QStringLiteral("revision"), m_mcpEditRevision}});

    auto deckJson = [this](Deck deck) {
        const NodeId id = m_deckController->activeNode(deck);
        return QJsonObject{
            {QStringLiteral("clip"), id ? QString::number(id) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("name"), id ? m_deckController->graphOf(deck)->sourceName(id) : QString()},
            {QStringLiteral("playing"), isLive(deck) ? isPlayingLive() : isPlayingStaging()},
            {QStringLiteral("time"), isLive(deck) ? deckTimeLive() : deckTimeStaging()},
            {QStringLiteral("duration"), isLive(deck) ? deckDurationLive() : deckDurationStaging()},
        };
    };

    QJsonArray transitionModes;
    for (const QString &name : m_transitionCtrl->transitionModeNames())
        transitionModes.append(name);

    QJsonArray scenesJson;
    for (const Scene *scene : m_show->scenes()) {
        scenesJson.append(QJsonObject{
            {QStringLiteral("id"), scene->id()},
            {QStringLiteral("name"), scene->name()},
            {QStringLiteral("live"), scene->id() == m_show->liveSceneId()},
            {QStringLiteral("staging"), scene->id() == m_show->stagingSceneId()},
            {QStringLiteral("endAction"), Scene::endActionName(scene->endAction())},
        });
    }

    auto *hub = m_outputHub;
    QJsonObject body{
        {QStringLiteral("revision"), m_mcpEditRevision},
        {QStringLiteral("fader"), faderValue()},
        {QStringLiteral("panic"), mcpPanicMode()},
        {QStringLiteral("decks"), QJsonObject{{QStringLiteral("live"), deckJson(Deck::Live)},
                                               {QStringLiteral("staging"), deckJson(Deck::Staging)}}},
        {QStringLiteral("scenes"), scenesJson},
        {QStringLiteral("editedScene"), m_show->editedSceneId()},
        {QStringLiteral("transition"), QJsonObject{
            {QStringLiteral("index"), m_transitionCtrl->currentModeIndex()},
            {QStringLiteral("duration"), m_transitionCtrl->currentDurationSecs()},
            {QStringLiteral("modes"), transitionModes},
        }},
        {QStringLiteral("program"), QJsonObject{{QStringLiteral("w"), Compositor::programWidth()},
                                                 {QStringLiteral("h"), Compositor::programHeight()}}},
        {QStringLiteral("recording"), QJsonObject{
            {QStringLiteral("active"), hub->isRecording()},
            {QStringLiteral("elapsed"), hub->longestActiveRecordingMs() / 1000.0},
            {QStringLiteral("dir"), hub->outputDir()},
        }},
        {QStringLiteral("ndi"), QJsonObject{{QStringLiteral("available"), hub->ndiAvailable()},
                                             {QStringLiteral("enabled"), hub->ndiOutputEnabled()},
                                             {QStringLiteral("name"), hub->ndiStreamName()}}},
        {QStringLiteral("virtualCamera"), QJsonObject{{QStringLiteral("available"), hub->virtualCameraAvailable()},
                                                       {QStringLiteral("enabled"), hub->virtualCameraEnabled()}}},
    };

    const QVector<NodeId> inputs = clipGraph()->nodeIdsOfType(ClipGraph::NodeType::Input);
    if (includeClips) {
        QJsonArray clips;
        for (NodeId id : inputs) {
            const SourceDescriptor d = clipGraph()->sourceDescriptor(id);
            QJsonObject row{
                {QStringLiteral("id"), QString::number(id)},
                {QStringLiteral("name"), clipGraph()->sourceName(id)},
                {QStringLiteral("kind"), mcpKindName(d.kind)},
                {QStringLiteral("onLive"), id == activeNodeLive()},
                {QStringLiteral("onStaging"), id == activeNodeStaging()},
            };
            if (detail) {
                if (!d.path.isEmpty())
                    row.insert(QStringLiteral("path"), d.path);
                if (!d.textTemplate.isEmpty())
                    row.insert(QStringLiteral("text"), d.textTemplate);
                if (!d.svgTemplateId.isEmpty())
                    row.insert(QStringLiteral("template"), d.svgTemplateId);
                if (!d.sceneId.isEmpty())
                    row.insert(QStringLiteral("scene"), d.sceneId);
                if (!d.shaderCode.isEmpty())
                    row.insert(QStringLiteral("shader"), true);
                row.insert(QStringLiteral("live"), d.isLiveSource());
                row.insert(QStringLiteral("seekable"), d.isSeekable());
            }
            clips.append(row);
        }
        body.insert(QStringLiteral("clips"), clips);
    } else {
        body.insert(QStringLiteral("clips"), int(inputs.size()));
    }

    if (includeGraph)
        body.insert(QStringLiteral("graph"),
                    clipGraph()->snapshot([this](NodeId id) { return modulatorValue(id); }));

    return ok(body);
}

QJsonObject AppController::mcpCaptureFrame(bool full)
{
    using namespace prism::mcp;
    QImage frame = m_compositor->captureProgramFrame();
    if (frame.isNull())
        frame = m_compositor->programFrame();
    if (frame.isNull())
        return textResult(err("capture_failed", QStringLiteral("No program frame yet")), true);

    const QJsonObject meta = ok({
        {QStringLiteral("w"), frame.width()},
        {QStringLiteral("h"), frame.height()},
        {QStringLiteral("full"), full},
    });

    if (full) {
        QString baseDir = m_outputHub->outputDir();
        if (baseDir.isEmpty())
            baseDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
        const QString path = FrameCaptureHelper::savePng(frame, QStringLiteral("mcp"), baseDir);
        if (path.isEmpty())
            return textResult(err("capture_failed", QStringLiteral("Could not write PNG")), true);
        QJsonObject withPath = meta;
        withPath.insert(QStringLiteral("path"), path);
        return textResult(withPath);
    }

    QImage jpegFrame = frame;
    const int longEdge = qMax(jpegFrame.width(), jpegFrame.height());
    if (longEdge > 1280) {
        const double scale = 1280.0 / double(longEdge);
        jpegFrame = jpegFrame.scaled(qRound(jpegFrame.width() * scale), qRound(jpegFrame.height() * scale),
                                     Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    if (!jpegFrame.save(&buffer, "JPEG", 80))
        return textResult(err("capture_failed", QStringLiteral("Could not encode JPEG")), true);

    QJsonArray content;
    content.append(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("text")},
        {QStringLiteral("text"), QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact))},
    });
    content.append(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("image")},
        {QStringLiteral("mimeType"), QStringLiteral("image/jpeg")},
        {QStringLiteral("data"), QString::fromLatin1(jpeg.toBase64())},
    });
    return {{QStringLiteral("content"), content}, {QStringLiteral("isError"), false}};
}
