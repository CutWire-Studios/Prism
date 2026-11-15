#include "core/platform/capture/ScreenCaptureBackend.h"

void ScreenCaptureBackend::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged(state);
}
