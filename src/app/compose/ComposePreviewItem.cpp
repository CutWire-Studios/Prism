#include "app/compose/ComposePreviewItem.h"

#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSGTexture>

#include <algorithm>
#include <cmath>

ComposePreviewItem::ComposePreviewItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

void ComposePreviewItem::setController(ComposeGraphController *controller)
{
    if (m_controller == controller)
        return;
    if (m_controller)
        disconnect(m_controller, nullptr, this, nullptr);
    m_controller = controller;
    if (m_controller) {
        connect(m_controller, &ComposeGraphController::timeChanged, this, &ComposePreviewItem::scheduleRender);
        connect(m_controller, &ComposeGraphController::planChanged, this, &ComposePreviewItem::scheduleRender);
        connect(m_controller, &ComposeGraphController::openChanged, this, &ComposePreviewItem::scheduleRender);
    }
    scheduleRender();
    emit controllerChanged();
}

void ComposePreviewItem::setProxyHeight(int height)
{
    height = std::clamp(height, 90, 2160);
    if (m_proxyHeight == height)
        return;
    m_proxyHeight = height;
    scheduleRender();
    emit proxyHeightChanged();
}

void ComposePreviewItem::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemVisibleHasChanged || change == ItemSceneChange)
        scheduleRender();
}

void ComposePreviewItem::scheduleRender()
{
    if (m_renderQueued)
        return;
    m_renderQueued = true;
    QMetaObject::invokeMethod(this, &ComposePreviewItem::render, Qt::QueuedConnection);
}

void ComposePreviewItem::render()
{
    m_renderQueued = false;
    if (!m_controller || !m_controller->isOpen() || !window() || !isVisible()) {
        m_texture = 0;
        m_image = {};
        update();
        return;
    }
    const double aspect = m_controller->outputAspect();
    const ExportSettings &e = m_controller->plan().exportSettings;
    const int h = std::max(2, std::min(m_proxyHeight, e.height) & ~1);
    const QSize size(std::max(2, int(std::lround(h * aspect)) & ~1), h);
    if (!m_controller->renderPreview(size)) {
        m_texture = 0;
        m_image = {};
        update();
        return;
    }
    ComposeRenderer *r = m_controller->renderer();
    m_native = window()->rendererInterface()->graphicsApi() == QSGRendererInterface::OpenGL && r->sharesWithGui();
    m_size = size;
    if (m_native) {
        m_texture = r->texture();
        m_image = {};
    } else {
        m_texture = 0;
        m_image = r->image();
    }
    update();
}

QSGNode *ComposePreviewItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGSimpleTextureNode *>(oldNode);
    const auto reset = [&]() -> QSGNode * {
        delete node;
        m_boundTexture = 0;
        m_boundSize = {};
        m_boundImageKey = 0;
        return nullptr;
    };
    if (!window() || m_size.isEmpty() || (m_native ? !m_texture : m_image.isNull()))
        return reset();

    if (!node)
        node = new QSGSimpleTextureNode();
    const bool needNewWrapper = !node->texture()
        || (m_native ? (m_boundTexture != m_texture || m_boundSize != m_size) : (m_boundImageKey != m_image.cacheKey()));
    if (needNewWrapper) {
        QSGTexture *texture = m_native
            ? QNativeInterface::QSGOpenGLTexture::fromNative(m_texture, window(), m_size, QQuickWindow::TextureIsOpaque)
            : window()->createTextureFromImage(m_image.convertToFormat(QImage::Format_ARGB32_Premultiplied));
        if (!texture)
            return reset();
        node->setTexture(texture);
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
        m_boundTexture = m_native ? m_texture : 0;
        m_boundSize = m_size;
        m_boundImageKey = m_native ? 0 : m_image.cacheKey();
    }

    const QRectF bounds = boundingRect();
    const double scale = std::min(bounds.width() / m_size.width(), bounds.height() / m_size.height());
    const double w = m_size.width() * scale;
    const double hgt = m_size.height() * scale;
    node->setRect(QRectF(bounds.x() + (bounds.width() - w) / 2.0, bounds.y() + (bounds.height() - hgt) / 2.0, w, hgt));
    return node;
}
