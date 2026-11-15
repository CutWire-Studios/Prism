#pragma once

#include <QtGlobal>

/// The single time base for recording: every frame, cursor event, key event and audio buffer is
/// stamped with it. It never steps backwards and keeps counting through system sleep where the
/// platform allows.
namespace prism::MonoClock {

/// Nanoseconds from an arbitrary but fixed origin (CLOCK_MONOTONIC, mach_continuous_time or the
/// performance counter).
qint64 nowNs();

}
