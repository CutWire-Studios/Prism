#include "app/compose/SpringCamera.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr qint64 kCheckpointEvery = 240;
constexpr double kTwoPi = 6.283185307179586;

}

SpringCamera::SpringCamera(QList<ZoomRegion> regions, CursorTrack cursor, SpringParams params)
    : m_regions(std::move(regions))
    , m_cursor(std::move(cursor))
    , m_params(params)
    , m_omegaPos(kTwoPi / std::max(1e-3, params.positionResponseS))
    , m_omegaScale(kTwoPi / std::max(1e-3, params.scaleResponseS))
{
    std::stable_sort(m_regions.begin(), m_regions.end(),
                     [](const ZoomRegion &a, const ZoomRegion &b) { return a.startNs < b.startNs; });
    m_state.cx.x = 0.5;
    m_state.cy.x = 0.5;
    m_checkpoints.append(m_state);
}

SpringCamera::Target SpringCamera::targetAt(qint64 tNs) const
{
    const auto hi = std::upper_bound(m_regions.begin(), m_regions.end(), tNs,
                                     [](qint64 t, const ZoomRegion &r) { return t < r.startNs; });
    if (hi == m_regions.begin() || (hi - 1)->endNs <= tNs)
        return {0.5, 0.5, 0.0};

    const ZoomRegion &r = *(hi - 1);
    const double scale = std::max(1.0, r.scale);
    const double half = 0.5 / scale;
    double cx = r.cx;
    double cy = r.cy;
    if (!m_cursor.isEmpty()) {
        const QPointF c = m_cursor.positionAt(tNs);
        const double safe = m_params.safeZone * half;
        cx = c.x() - std::clamp(c.x() - cx, -safe, safe);
        cy = c.y() - std::clamp(c.y() - cy, -safe, safe);
    }
    return {std::clamp(cx, half, 1 - half), std::clamp(cy, half, 1 - half), std::log(scale)};
}

SpringCamera::Dof SpringCamera::advance(Dof d, double target, double omega, double dt)
{
    const double e = d.x - target;
    const double decay = std::exp(-omega * dt);
    const double k = d.v + omega * e;
    return {target + (e + k * dt) * decay, (d.v - k * omega * dt) * decay};
}

SpringCamera::State SpringCamera::advance(const State &s, const Target &t, double dt) const
{
    return {advance(s.cx, t.cx, m_omegaPos, dt), advance(s.cy, t.cy, m_omegaPos, dt),
            advance(s.logScale, t.logScale, m_omegaScale, dt)};
}

void SpringCamera::integrateTo(qint64 step)
{
    if (step < m_step) {
        const qint64 k = std::min<qint64>(step / kCheckpointEvery, m_checkpoints.size() - 1);
        m_step = k * kCheckpointEvery;
        m_state = m_checkpoints[k];
    }
    while (m_step < step) {
        m_state = advance(m_state, targetAt(qint64(std::llround(double(m_step) * kStepS * 1e9))), kStepS);
        ++m_step;
        if (m_step % kCheckpointEvery == 0 && m_step / kCheckpointEvery == m_checkpoints.size())
            m_checkpoints.append(m_state);
    }
}

CameraState SpringCamera::stateAt(qint64 tNs)
{
    const double t = std::max<qint64>(0, tNs) / 1e9;
    const qint64 step = qint64(std::floor(t / kStepS));
    integrateTo(step);

    const double rest = t - double(step) * kStepS;
    const State s = advance(m_state, targetAt(qint64(std::llround(double(step) * kStepS * 1e9))), rest);

    CameraState out;
    out.scale = std::max(1.0, std::exp(s.logScale.x));
    const double half = 0.5 / out.scale;
    out.cx = std::clamp(s.cx.x, half, 1 - half);
    out.cy = std::clamp(s.cy.x, half, 1 - half);
    return out;
}
