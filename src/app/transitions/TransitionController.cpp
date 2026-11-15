#include "app/transitions/TransitionController.h"
#include <QEasingCurve>
#include <QTimer>
#include <algorithm>

TransitionController::TransitionController(Compositor *compositor, QObject *parent)
    : QObject(parent)
    , m_compositor(compositor)
{
}

TransitionController::~TransitionController() {
    shutdown();
}

void TransitionController::shutdown() {
    m_waitingForOut = false;
    stopAnimation();
    emitRunningIfChanged();
}

void TransitionController::abortForRetarget() {
    m_waitingForOut = false;
    stopAnimation();
    m_progress = 0;
    m_progressF = 0.f;
    m_incomingStarted = false;
    m_compositor->setCrossfade(0.f);
    emit crossfadeChanged(0.f);
    emit faderValueChanged(0);
    emitRunningIfChanged();
}

void TransitionController::stopAnimation() {
    m_animating = false;
    QObject::disconnect(m_tickConnection);
}

float TransitionController::easedProgress(double elapsedMs, double durationMs) {
    if (durationMs <= 0.0 || elapsedMs >= durationMs)
        return 1.f;
    if (elapsedMs <= 0.0)
        return 0.f;
    return float(QEasingCurve(QEasingCurve::InOutQuad).valueForProgress(elapsedMs / durationMs));
}

void TransitionController::emitRunningIfChanged() {
    const bool running = isRunning();
    if (running == m_lastRunning)
        return;
    m_lastRunning = running;
    emit runningChanged(running);
}

bool TransitionController::stagingEmpty() const {
    return !m_compositor->sourceStaging();
}

void TransitionController::applyProgress(float value) {
    value = std::clamp(value, 0.f, 1.f);
    if (value == m_progressF)
        return;
    if (m_progressF <= 0.f && !m_incomingStarted) {
        m_incomingStarted = true;
        emit takeStarted();
    }
    m_progressF = value;
    const int previous = m_progress;
    m_progress = value >= 1.f ? 100 : std::min(99, qRound(value * 100.f));
    const bool cancelled = value <= 0.f && m_incomingStarted;
    if (value <= 0.f)
        m_incomingStarted = false;
    m_compositor->setCrossfade(value);
    emit crossfadeChanged(value);
    if (m_progress != previous)
        emit faderValueChanged(m_progress);
    if (value >= 1.f)
        commitTake();
    else if (cancelled)
        emit takeCancelled();
}

void TransitionController::onFrameTick() {
    if (!m_animating)
        return;
    const double durationMs = m_durationSecs * 1000.0;
    const double elapsed = double(m_sweepClock.nsecsElapsed()) / 1e6;
    if (elapsed >= durationMs) {
        stopAnimation();
        applyProgress(1.f);
        emitRunningIfChanged();
        return;
    }
    applyProgress(m_sweepStart + (1.f - m_sweepStart) * easedProgress(elapsed, durationMs));
}

void TransitionController::commitTake() {
    m_compositor->swapDeckContents();
    m_compositor->setCrossfade(0.f);
    m_progress = 0;
    m_progressF = 0.f;
    m_incomingStarted = false;
    emit takeCommitted();
    emit crossfadeChanged(0.f);
    emit faderValueChanged(0);
}

void TransitionController::setFaderValue(int value) {
    stopAnimation();
    applyProgress(std::clamp(value, 0, 100) / 100.f);
    emitRunningIfChanged();
}

const QStringList &TransitionController::modeIds() {
    static const QStringList ids = [] {
        QStringList out{QStringLiteral("crossfade"), QString::fromLatin1(Compositor::kCutTransition)};
        for (const TransitionInfo &t : TransitionCatalog::all())
            if (t.id != out.first())
                out.append(t.id);
        return out;
    }();
    return ids;
}

QString TransitionController::modeId(int index) {
    const QStringList &ids = modeIds();
    return index >= 0 && index < ids.size() ? ids.at(index) : ids.first();
}

int TransitionController::modeIndex(const QString &id) {
    return std::max(0, int(modeIds().indexOf(id)));
}

void TransitionController::setTransitionModeIndex(int index) {
    if (index < 0 || index >= modeIds().size() || index == m_modeIndex)
        return;
    m_modeIndex = index;
    m_compositor->setTransitionId(modeId(index));
    emit modeChanged(index);
}

void TransitionController::setTransitionDuration(double secs) {
    secs = std::max(0.0, secs);
    if (qFuzzyCompare(secs + 1.0, m_durationSecs + 1.0))
        return;
    m_durationSecs = secs;
    emit durationChanged(secs);
}

QStringList TransitionController::transitionModeNames() const {
    QStringList names{tr("Crossfade"), tr("Cut")};
    for (const TransitionInfo &t : TransitionCatalog::all())
        if (t.id != modeIds().first())
            names.append(t.name);
    return names;
}

void TransitionController::startAfterOut(std::function<void()> transition) {
    const double outSecs = m_progress == 0 ? m_compositor->requestDeckOut(Deck::Live) : 0.0;
    if (outSecs <= 0.0) {
        transition();
        return;
    }
    m_waitingForOut = true;
    emitRunningIfChanged();
    QTimer::singleShot(qRound(outSecs * 1000.0), this, [this, transition = std::move(transition)]() {
        if (!m_waitingForOut)
            return;
        m_waitingForOut = false;
        transition();
        emitRunningIfChanged();
    });
}

void TransitionController::autoTransition() {
    if (m_waitingForOut || m_animating || stagingEmpty())
        return;
    if (modeId(m_modeIndex) == QLatin1String(Compositor::kCutTransition)) {
        cutTransition();
        return;
    }
    startAfterOut([this]() { runAutoTransition(); });
}

void TransitionController::runAutoTransition() {
    m_sweepStart = m_progressF;
    m_sweepClock.start();
    m_animating = true;
    m_tickConnection = connect(m_compositor, &Compositor::frameTick, this, &TransitionController::onFrameTick,
                               Qt::DirectConnection);
    emitRunningIfChanged();
}

void TransitionController::cutTransition() {
    if (m_waitingForOut || stagingEmpty())
        return;
    startAfterOut([this]() {
        stopAnimation();
        applyProgress(1.f);
        emitRunningIfChanged();
    });
}
