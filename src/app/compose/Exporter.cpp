#include "app/compose/Exporter.h"

#include "app/compose/ComposeRenderer.h"

#include <QMetaObject>
#include <QOffscreenSurface>
#include <QThread>

Exporter::Exporter(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<OfflineResult>();
}

Exporter::~Exporter()
{
    if (m_thread) {
        m_cancel = true;
        m_thread->wait();
        delete m_thread;
    }
}

bool Exporter::start(const OfflineJob &job)
{
    if (m_thread)
        return false;
    m_surface = ComposeRenderer::createSurface();
    if (!m_surface->isValid())
        return false;
    m_cancel = false;
    QPointer<Exporter> self(this);
    QOffscreenSurface *surface = m_surface.get();
    const std::atomic_bool *cancel = &m_cancel;
    m_thread = QThread::create([self, job, surface, cancel] {
        OfflineRenderer renderer;
        const OfflineResult result = renderer.run(job, surface, *cancel,
                                                  [self](double fraction) {
            if (self)
                QMetaObject::invokeMethod(self.data(), [self, fraction] {
                    if (self)
                        emit self->progress(fraction);
                }, Qt::QueuedConnection);
        });
        if (self) {
            QMetaObject::invokeMethod(self.data(), [self, result] {
                if (!self)
                    return;
                self->m_thread->wait();
                delete self->m_thread;
                self->m_thread = nullptr;
                self->m_surface.reset();
                emit self->finished(result);
            }, Qt::QueuedConnection);
        }
    });
    m_thread->start();
    return true;
}

void Exporter::cancel()
{
    m_cancel = true;
}
