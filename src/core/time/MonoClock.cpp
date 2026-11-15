#include "core/time/MonoClock.h"

#if defined(Q_OS_WIN)
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <mach/mach_time.h>
#else
#include <time.h>
#endif

namespace prism::MonoClock {

qint64 nowNs()
{
#if defined(Q_OS_WIN)
    static const LONGLONG freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f.QuadPart;
    }();
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    const qint64 ticks = counter.QuadPart;
    const qint64 seconds = ticks / freq;
    const qint64 rest = ticks % freq;
    return seconds * 1000000000LL + rest * 1000000000LL / freq;
#elif defined(Q_OS_MACOS)
    static const mach_timebase_info_data_t timebase = [] {
        mach_timebase_info_data_t info;
        mach_timebase_info(&info);
        return info;
    }();
    const quint64 ticks = mach_continuous_time();
    return qint64(ticks / timebase.denom * timebase.numer
                  + ticks % timebase.denom * timebase.numer / timebase.denom);
#else
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return qint64(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
#endif
}

}
