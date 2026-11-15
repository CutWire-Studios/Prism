#pragma once

#include "app/compose/ComposeGraphController.h"

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

/// Shows the Compose renderer's output at the playhead, at proxy resolution. When Qt Quick runs
/// on OpenGL and shares a context group with the renderer, its texture is wrapped with fromNative;
/// otherwise each frame is read back and uploaded.
class ComposePreviewItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(ComposeGraphController *controller READ controller WRITE setController NOTIFY controllerChanged)
    Q_PROPERTY(int proxyHeight READ proxyHeight WRITE setProxyHeight NOTIFY proxyHeightChanged)

public:
    explicit ComposePreviewItem(QQuickItem *parent = nullptr);

    ComposeGraphController *controller() const { return m_controller; }
    void setController(ComposeGraphController *controller);
    int proxyHeight() const { return m_proxyHeight; }
    void setProxyHeight(int height);

signals:
    void controllerChanged();
    void proxyHeightChanged();

protected:
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) override;

private:
    void scheduleRender();
    void render();

    QPointer<ComposeGraphController> m_controller;
    int m_proxyHeight = 540;
    bool m_renderQueued = false;
    bool m_native = false;
    GLuint m_texture = 0;
    QSize m_size;
    QImage m_image;
    GLuint m_boundTexture = 0;
    QSize m_boundSize;
    qint64 m_boundImageKey = 0;
};
