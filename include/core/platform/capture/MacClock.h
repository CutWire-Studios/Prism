#pragma once

#include "core/time/MonoClock.h"

#include <QtGlobal>

#include <mach/mach_time.h>

/// macOS timestamps from CoreGraphics and CoreMedia count mach_absolute_time, which stops while the
/// machine sleeps; MonoClock counts mach_continuous_time, which does not. The difference between
/// the two clocks is the time spent asleep, so it is read fresh for every conversion.
namespace MacClock {

inline qint64 ticksToNs(quint64 ticks)
{
    static const mach_timebase_info_data_t timebase = [] {
        mach_timebase_info_data_t info;
        mach_timebase_info(&info);
        return info;
    }();
    return qint64(ticks / timebase.denom * timebase.numer
                  + ticks % timebase.denom * timebase.numer / timebase.denom);
}

inline qint64 absoluteNsToMono(qint64 absoluteNs)
{
    const qint64 now = prism::MonoClock::nowNs();
    const qint64 sleptNs = now - ticksToNs(mach_absolute_time());
    const qint64 mono = absoluteNs + sleptNs;
    return qAbs(now - mono) > 5'000'000'000LL ? now : mono;
}

inline qint64 absoluteTicksToMono(quint64 ticks)
{
    return absoluteNsToMono(ticksToNs(ticks));
}

}
