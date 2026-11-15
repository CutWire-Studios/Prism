#pragma once

#include "app/compose/ComposePlan.h"
#include "app/compose/FrameSource.h"
#include "app/compose/KeystrokeOverlay.h"

#include <QHash>
#include <QImage>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>
#include <QOffscreenSurface>

#include <map>
#include <memory>
#include <optional>

/// Draws one output frame of a Compose graph: background, the camera-transformed screen inside
/// its padded rounded rect with shadow, the re-rendered cursor and click ripples, then any extra
/// video layers. A frame depends only on the take, the plan and the output time, never on the
/// wall clock or on what was rendered before. Owns its GL context and renders into an FBO.
class ComposeRenderer {
public:
    ComposeRenderer();
    ~ComposeRenderer();

    ComposeRenderer(const ComposeRenderer &) = delete;
    ComposeRenderer &operator=(const ComposeRenderer &) = delete;

    /// A surface for a renderer that will live on another thread: QOffscreenSurface must be
    /// created on the GUI thread. Same format the GUI's shared context uses.
    static std::unique_ptr<QOffscreenSurface> createSurface();
    /// Renders with this surface instead of making one, without sharing the GUI's context. The
    /// context itself is created on whichever thread first calls isValid() or renders.
    void useSurface(QOffscreenSurface *surface);

    /// Creates the GL context on first use.
    bool isValid();
    bool sharesWithGui() const { return m_sharesWithGui; }

    void setTake(std::shared_ptr<const ComposeTake> take);
    void setPlan(const ComposePlan &plan);
    const ComposePlan &plan() const { return m_plan; }
    qint64 outputDurationNs() const { return m_plan.timeMap.outputDurationNs(); }

    /// Renders into the FBO at `targetSize`; false if there is no take, no screen stream, or no GL.
    bool renderFrame(qint64 outputTimeNs, QSize targetSize);
    /// The last rendered frame, RGBA8888 top row first.
    QImage image();
    /// Starts reading the last frame into one of two pixel buffers without waiting for it, so the
    /// other slot's frame can be collected meanwhile.
    bool beginReadback(int slot);
    /// The frame begun in `slot`, same layout as image().
    QImage finishReadback(int slot);
    /// The FBO's colour texture (row 0 is the top of the picture), valid after renderFrame().
    GLuint texture() const;
    QSize textureSize() const;

private:
    struct Texture {
        GLuint id = 0;
        QSize size;
        qint64 key = 0;
    };
    struct Sprite {
        Texture tex;
        QPoint hot;
    };
    struct Camera {
        double cx = 0.5;
        double cy = 0.5;
        double scale = 1.0;
    };

    class ContextScope;

    bool makeCurrent();
    void doneCurrent();
    bool initGl();
    void ensureFbo(QSize size);
    void resetState();
    void upload(Texture &tex, const QImage &image, bool mipmaps);
    void destroyTexture(Texture &tex);
    void rebuildCamera();

    FrameSource *sourceFor(const QString &streamId, const TakeStream **stream);
    const Sprite *spriteFor(const CursorStyle &style, qint64 srcNs);

    void drawQuad(const QRectF &rect);
    void draw(int mode, const QRectF &quad);
    void setRect(const char *name, const QRectF &r);
    void setColor(const char *name, const QColor &c, double alpha = -1);

    void drawBackground(const FrameStyle &frame, const Texture &screen, QSize canvas);
    void drawScreenLayer(qint64 srcNs, QSize canvas);
    void drawCursor(const CursorStyle &style, qint64 srcNs, const QRectF &content, double radius,
                    const Camera &cam, QSize canvas);
    void drawExtraLayer(const ComposePlan::Layer &layer, qint64 srcNs, QSize canvas);
    void drawKeystrokes(qint64 srcNs, QSize canvas);

    QPointF smoothedPosition(qint64 tNs, double smoothingMs) const;
    double idleSeconds(qint64 tNs) const;

    std::unique_ptr<QOffscreenSurface> m_surface;
    QOffscreenSurface *m_externalSurface = nullptr;
    std::unique_ptr<QOpenGLContext> m_ctx;
    bool m_contextFailed = false;
    bool m_sharesWithGui = false;
    bool m_glReady = false;
    int m_ctxDepth = 0;
    QOpenGLContext *m_prevContext = nullptr;
    QSurface *m_prevSurface = nullptr;
    QOpenGLExtraFunctions m_gl;
    std::unique_ptr<QOpenGLShaderProgram> m_program;
    std::unique_ptr<QOpenGLFramebufferObject> m_fbo;

    std::shared_ptr<const ComposeTake> m_take;
    ComposePlan m_plan;
    std::unique_ptr<SpringCamera> m_camera;

    FrameSource m_screenSource;
    QString m_screenPath;
    std::map<QString, std::unique_ptr<FrameSource>> m_sources;
    Texture m_screenTex;
    QHash<QString, Texture> m_layerTex;
    QHash<QString, Sprite> m_sprites;
    Texture m_overlayTex;
    QList<KeystrokeSpan> m_keySpans;
    double m_zoom = 1.0;
    GLuint m_pbo[2] = {0, 0};
    qint64 m_pboBytes[2] = {0, 0};
    QSize m_pboSize[2];
    Texture m_bgImage;
    QString m_bgImagePath;
};
