#pragma once

#include "app/compose/AutoZoom.h"

#include <QList>
#include <QVector>

struct CameraState {
    double cx = 0.5;
    double cy = 0.5;
    double scale = 1.0;
};

struct SpringParams {
    double positionResponseS = 0.6;     // period of the undamped spring; settling takes about this
    double scaleResponseS = 0.8;
    double safeZone = 0.6;              // central fraction of the view the cursor may roam without moving the camera
};

/// A critically damped spring chasing the active region's centre and scale (scale in log space),
/// pushed just far enough to keep the cursor inside the safe zone. It is integrated from t=0 in
/// fixed steps, so a given time always yields the same state however it is sampled. Sequential
/// queries cost O(step); a query before the integration point resumes from a one-second checkpoint.
class SpringCamera {
public:
    static constexpr double kStepS = 1.0 / 240.0;

    SpringCamera(QList<ZoomRegion> regions, CursorTrack cursor = {}, SpringParams params = {});

    CameraState stateAt(qint64 tNs);

private:
    struct Dof {
        double x = 0;
        double v = 0;
    };
    struct State {
        Dof cx;
        Dof cy;
        Dof logScale;
    };
    struct Target {
        double cx;
        double cy;
        double logScale;
    };

    Target targetAt(qint64 tNs) const;
    static Dof advance(Dof d, double target, double omega, double dt);
    State advance(const State &s, const Target &t, double dt) const;
    void integrateTo(qint64 step);

    QList<ZoomRegion> m_regions;
    CursorTrack m_cursor;
    SpringParams m_params;
    double m_omegaPos;
    double m_omegaScale;

    QVector<State> m_checkpoints;   // state at step k * kCheckpointEvery
    qint64 m_step = 0;
    State m_state;
};
