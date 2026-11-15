#include "app/compose/ComposeRenderer.h"

#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QVector2D>
#include <QVector4D>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace {

constexpr int kModeFlat = 1;
constexpr int kModeCoverTexture = 2;
constexpr int kModeShadow = 3;
constexpr int kModeScreen = 4;
constexpr int kModeSprite = 5;
constexpr int kModeRipple = 6;

const char *kVertexShader = R"(#version 120
attribute vec2 aPos;
uniform vec2 uCanvas;
void main() {
    gl_Position = vec4(aPos.x / uCanvas.x * 2.0 - 1.0, aPos.y / uCanvas.y * 2.0 - 1.0, 0.0, 1.0);
}
)";

// Pixel space is top-down: gl_FragCoord.y is the row counted from the top of the FBO, whose row 0
// is the top of the picture.
const char *kFragmentShader = R"(#version 120
uniform vec2 uCanvas;
uniform int uMode;
uniform sampler2D uTex;
uniform vec4 uRect;
uniform float uRadius;
uniform vec4 uColorA;
uniform vec4 uColorB;
uniform vec4 uUv;
uniform vec4 uQuad;
uniform vec4 uParams;

float sdRound(vec2 p, vec2 c, vec2 hs, float r) {
    vec2 q = abs(p - c) - hs + vec2(r);
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float rectCoverage(vec2 p) {
    vec2 hs = uRect.zw * 0.5;
    return clamp(0.5 - sdRound(p, uRect.xy + hs, hs, uRadius), 0.0, 1.0);
}

void main() {
    vec2 p = gl_FragCoord.xy;
    if (uMode == 1) {
        vec2 d = vec2(cos(uParams.x), sin(uParams.x));
        float t = clamp(dot(p / uCanvas - 0.5, d) / (abs(d.x) + abs(d.y)) + 0.5, 0.0, 1.0);
        gl_FragColor = vec4(mix(uColorA, uColorB, t).rgb, 1.0);
    } else if (uMode == 2) {
        vec2 uv = uUv.xy + (p - uQuad.xy) / uQuad.zw * (uUv.zw - uUv.xy);
        vec3 c = texture2D(uTex, uv, uParams.x).rgb;
        gl_FragColor = vec4(mix(c, uColorA.rgb, uColorA.a), 1.0);
    } else if (uMode == 3) {
        vec2 hs = uRect.zw * 0.5;
        vec2 c = uRect.xy + hs + vec2(0.0, uParams.y);
        float d = sdRound(p, c, hs, uRadius);
        float a = uParams.x * (1.0 - smoothstep(-uParams.z * 0.5, uParams.z, d));
        gl_FragColor = vec4(0.0, 0.0, 0.0, a);
    } else if (uMode == 4) {
        vec2 hs = uRect.zw * 0.5;
        float d = sdRound(p, uRect.xy + hs, hs, uRadius);
        float cov = clamp(0.5 - d, 0.0, 1.0);
        vec2 uv = uUv.xy + (p - uRect.xy) / uRect.zw * (uUv.zw - uUv.xy);
        vec3 c = texture2D(uTex, uv).rgb;
        float inner = uParams.x > 0.0 ? clamp(0.5 - (d + uParams.x), 0.0, 1.0) : 1.0;
        gl_FragColor = vec4(mix(uColorA.rgb, c, inner), cov);
    } else if (uMode == 5) {
        vec2 uv = (p - uQuad.xy) / uQuad.zw;
        vec4 c = texture2D(uTex, uv);
        gl_FragColor = vec4(c.rgb, c.a * uParams.x * rectCoverage(p));
    } else {
        float dist = length(p - uParams.xy);
        float th = uParams.w;
        float a = th > 0.0 ? 1.0 - clamp(abs(dist - uParams.z) - th * 0.5 + 0.5, 0.0, 1.0)
                           : clamp(uParams.z - dist + 0.5, 0.0, 1.0);
        gl_FragColor = vec4(uColorA.rgb, uColorA.a * a * rectCoverage(p));
    }
}
)";

QRectF fitRect(const QRectF &bounds, double aspect)
{
    if (aspect <= 0 || bounds.isEmpty())
        return bounds;
    const double w = std::min(bounds.width(), bounds.height() * aspect);
    const double h = w / aspect;
    return QRectF(bounds.x() + (bounds.width() - w) / 2.0, bounds.y() + (bounds.height() - h) / 2.0, w, h);
}

QImage arrowSprite()
{
    QImage img(28, 36, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path.moveTo(2, 2);
    path.lineTo(2, 25);
    path.lineTo(8, 19.5);
    path.lineTo(12.5, 30);
    path.lineTo(17, 28);
    path.lineTo(12.5, 18);
    path.lineTo(20.5, 18);
    path.closeSubpath();
    p.setPen(QPen(QColor(20, 20, 20), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::white);
    p.drawPath(path);
    p.end();
    return img.convertToFormat(QImage::Format_RGBA8888);
}

QImage dotSprite()
{
    QImage img(28, 28, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(20, 20, 20, 200), 2.0));
    p.setBrush(QColor(255, 255, 255, 230));
    p.drawEllipse(QRectF(4, 4, 20, 20));
    p.end();
    return img.convertToFormat(QImage::Format_RGBA8888);
}

}

class ComposeRenderer::ContextScope {
public:
    explicit ContextScope(ComposeRenderer *r) : m_r(r), m_ok(r->makeCurrent()) {}
    ~ContextScope() { if (m_ok) m_r->doneCurrent(); }
    bool ok() const { return m_ok; }

private:
    ComposeRenderer *m_r;
    bool m_ok;
};

ComposeRenderer::ComposeRenderer() = default;

ComposeRenderer::~ComposeRenderer()
{
    if (!m_ctx)
        return;
    if (makeCurrent()) {
        destroyTexture(m_screenTex);
        destroyTexture(m_bgImage);
        destroyTexture(m_overlayTex);
        m_gl.glDeleteBuffers(2, m_pbo);
        for (Texture &t : m_layerTex)
            destroyTexture(t);
        for (Sprite &s : m_sprites)
            destroyTexture(s.tex);
        m_fbo.reset();
        m_program.reset();
        doneCurrent();
    }
}

std::unique_ptr<QOffscreenSurface> ComposeRenderer::createSurface()
{
    QOpenGLContext *shared = QOpenGLContext::globalShareContext();
    if (shared && !shared->isValid())
        shared = nullptr;
    auto surface = std::make_unique<QOffscreenSurface>();
    surface->setFormat(shared ? shared->format() : QSurfaceFormat::defaultFormat());
    surface->create();
    return surface;
}

void ComposeRenderer::useSurface(QOffscreenSurface *surface)
{
    m_externalSurface = surface;
}

bool ComposeRenderer::isValid()
{
    if (m_ctx)
        return true;
    if (m_contextFailed)
        return false;

    QOpenGLContext *shared = m_externalSurface ? nullptr : QOpenGLContext::globalShareContext();
    if (shared && !shared->isValid())
        shared = nullptr;

    std::unique_ptr<QOffscreenSurface> surface;
    if (!m_externalSurface)
        surface = createSurface();
    QOffscreenSurface *active = m_externalSurface ? m_externalSurface : surface.get();
    const QSurfaceFormat format = active->format();
    if (!active->isValid()) {
        m_contextFailed = true;
        return false;
    }
    auto ctx = std::make_unique<QOpenGLContext>();
    if (shared)
        ctx->setShareContext(shared);
    ctx->setFormat(format);
    if (!ctx->create() || (m_externalSurface && !ctx->isValid())) {
        m_contextFailed = true;
        return false;
    }
    m_sharesWithGui = shared && QOpenGLContext::areSharing(ctx.get(), shared);
    m_surface = std::move(surface);
    m_ctx = std::move(ctx);
    return true;
}

bool ComposeRenderer::makeCurrent()
{
    if (!isValid())
        return false;
    if (m_ctxDepth > 0) {
        ++m_ctxDepth;
        return true;
    }
    QOpenGLContext *prev = QOpenGLContext::currentContext();
    m_prevContext = prev != m_ctx.get() ? prev : nullptr;
    m_prevSurface = m_prevContext ? m_prevContext->surface() : nullptr;
    if (!m_ctx->makeCurrent(m_externalSurface ? m_externalSurface : m_surface.get()))
        return false;
    ++m_ctxDepth;
    if (!m_glReady && !initGl()) {
        doneCurrent();
        m_contextFailed = true;
        return false;
    }
    return true;
}

void ComposeRenderer::doneCurrent()
{
    if (m_ctxDepth <= 0 || --m_ctxDepth > 0)
        return;
    if (m_prevContext && m_prevSurface)
        m_prevContext->makeCurrent(m_prevSurface);
    else
        m_ctx->doneCurrent();
    m_prevContext = nullptr;
    m_prevSurface = nullptr;
}

bool ComposeRenderer::initGl()
{
    m_gl.initializeOpenGLFunctions();
    auto program = std::make_unique<QOpenGLShaderProgram>();
    if (!program->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader)
        || !program->addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShader)
        || !program->link()) {
        qWarning("ComposeRenderer: shader failed: %s", qPrintable(program->log()));
        return false;
    }
    m_program = std::move(program);
    m_glReady = true;
    return true;
}

void ComposeRenderer::ensureFbo(QSize size)
{
    if (m_fbo && m_fbo->size() == size)
        return;
    m_fbo = std::make_unique<QOpenGLFramebufferObject>(size, QOpenGLFramebufferObject::NoAttachment,
                                                       GL_TEXTURE_2D, GL_RGBA8);
}

void ComposeRenderer::resetState()
{
    m_gl.glUseProgram(0);
    m_gl.glActiveTexture(GL_TEXTURE0);
    m_gl.glBindBuffer(GL_ARRAY_BUFFER, 0);
    m_gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    m_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    m_gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    m_gl.glDisable(GL_DEPTH_TEST);
    m_gl.glDisable(GL_SCISSOR_TEST);
    m_gl.glDisable(GL_CULL_FACE);
    m_gl.glDisable(GL_STENCIL_TEST);
    m_gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

void ComposeRenderer::upload(Texture &tex, const QImage &image, bool mipmaps)
{
    if (!tex.id)
        m_gl.glGenTextures(1, &tex.id);
    m_gl.glBindTexture(GL_TEXTURE_2D, tex.id);
    m_gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    m_gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    m_gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    m_gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    m_gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width(), image.height(), 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, image.constBits());
    if (mipmaps)
        m_gl.glGenerateMipmap(GL_TEXTURE_2D);
    m_gl.glBindTexture(GL_TEXTURE_2D, 0);
    tex.size = image.size();
    tex.key = image.cacheKey();
}

void ComposeRenderer::destroyTexture(Texture &tex)
{
    if (tex.id)
        m_gl.glDeleteTextures(1, &tex.id);
    tex = {};
}

void ComposeRenderer::setTake(std::shared_ptr<const ComposeTake> take)
{
    m_take = std::move(take);
    m_screenSource.close();
    m_screenPath.clear();
    m_sources.clear();
    if (m_ctx) {
        ContextScope scope(this);
        if (scope.ok()) {
            destroyTexture(m_screenTex);
            for (Texture &t : m_layerTex)
                destroyTexture(t);
        }
    }
    m_layerTex.clear();
    m_keySpans.clear();
    if (m_plan.keystrokes && m_take)
        m_keySpans = KeystrokeOverlay::buildSpans(m_take->keys, *m_plan.keystrokes);
    rebuildCamera();
}

void ComposeRenderer::setPlan(const ComposePlan &plan)
{
    m_plan = plan;
    m_keySpans.clear();
    if (m_plan.keystrokes && m_take)
        m_keySpans = KeystrokeOverlay::buildSpans(m_take->keys, *m_plan.keystrokes);
    rebuildCamera();
}

void ComposeRenderer::rebuildCamera()
{
    m_camera.reset();
    if (!m_take || !m_plan.hasCamera)
        return;
    m_camera = std::make_unique<SpringCamera>(m_plan.regions, m_plan.springUsesCursor ? m_take->cursor : CursorTrack(),
                                              m_plan.spring);
}

FrameSource *ComposeRenderer::sourceFor(const QString &streamId, const TakeStream **stream)
{
    const TakeStream *s = m_take ? m_take->manifest.stream(streamId) : nullptr;
    if (stream)
        *stream = s;
    if (!s)
        return nullptr;
    auto &slot = m_sources[streamId];
    if (!slot) {
        slot = std::make_unique<FrameSource>();
        if (!slot->open(m_take->streamPath(*s), s->fps)) {
            slot.reset();
            return nullptr;
        }
    }
    return slot.get();
}

QPointF ComposeRenderer::smoothedPosition(qint64 tNs, double smoothingMs) const
{
    const CursorTrack &track = m_take->cursor;
    if (smoothingMs <= 0)
        return track.positionAt(tNs);
    constexpr int kTaps = 8;
    QPointF sum;
    double weights = 0;
    for (int i = 0; i < kTaps; ++i) {
        const double w = kTaps - i;
        sum += w * track.positionAt(tNs - qint64(smoothingMs * 1e6 * i / (kTaps - 1)));
        weights += w;
    }
    return sum / weights;
}

double ComposeRenderer::idleSeconds(qint64 tNs) const
{
    const auto &samples = m_take->cursor.samples();
    const auto it = std::upper_bound(samples.begin(), samples.end(), tNs,
                                     [](qint64 t, const CursorTrack::Sample &s) { return t < s.tNs; });
    if (it == samples.begin())
        return double(tNs - m_take->cursor.startNs()) * 1e-9;
    qsizetype i = (it - samples.begin()) - 1;
    for (int steps = 0; i > 0 && steps < 4096; ++steps, --i) {
        const auto &a = samples.at(i);
        const auto &b = samples.at(i - 1);
        if (std::abs(a.x - b.x) > 1e-6 || std::abs(a.y - b.y) > 1e-6)
            break;
    }
    return double(tNs - samples.at(i).tNs) * 1e-9;
}

const ComposeRenderer::Sprite *ComposeRenderer::spriteFor(const CursorStyle &style, qint64 srcNs)
{
    QString key = style.shape;
    CursorTrack::Shape shape;
    if (style.shape == QLatin1String("recorded")) {
        shape = m_take->cursor.shapeAt(srcNs);
        key = QStringLiteral("rec:") + shape.hash;
    }
    auto it = m_sprites.find(key);
    if (it != m_sprites.end())
        return &it.value();

    Sprite sprite;
    QImage image;
    if (style.shape == QLatin1String("recorded") && !shape.hash.isEmpty()) {
        image = QImage(QDir(m_take->dir).filePath(QStringLiteral("cursor_shapes/%1.png").arg(shape.hash)));
        if (!image.isNull()) {
            image = image.convertToFormat(QImage::Format_RGBA8888);
            sprite.hot = QPoint(shape.hotX, shape.hotY);
        }
    }
    if (image.isNull()) {
        if (style.shape == QLatin1String("dot")) {
            image = dotSprite();
            sprite.hot = QPoint(14, 14);
        } else {
            image = arrowSprite();
            sprite.hot = QPoint(2, 2);
        }
    }
    upload(sprite.tex, image, false);
    return &m_sprites.insert(key, sprite).value();
}

void ComposeRenderer::setRect(const char *name, const QRectF &r)
{
    m_program->setUniformValue(name, QVector4D(float(r.x()), float(r.y()), float(r.width()), float(r.height())));
}

void ComposeRenderer::setColor(const char *name, const QColor &c, double alpha)
{
    m_program->setUniformValue(name, QVector4D(float(c.redF()), float(c.greenF()), float(c.blueF()),
                                               float(alpha >= 0 ? alpha : c.alphaF())));
}

void ComposeRenderer::drawQuad(const QRectF &r)
{
    const float x0 = float(r.left()), y0 = float(r.top()), x1 = float(r.right()), y1 = float(r.bottom());
    const float verts[8] = {x0, y0, x1, y0, x0, y1, x1, y1};
    const int loc = m_program->attributeLocation("aPos");
    m_program->enableAttributeArray(loc);
    m_program->setAttributeArray(loc, GL_FLOAT, verts, 2);
    m_gl.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    m_program->disableAttributeArray(loc);
}

void ComposeRenderer::draw(int mode, const QRectF &quad)
{
    m_program->setUniformValue("uMode", mode);
    m_program->setUniformValue("uQuad", QVector4D(float(quad.x()), float(quad.y()), float(quad.width()), float(quad.height())));
    drawQuad(quad);
}

void ComposeRenderer::drawBackground(const FrameStyle &frame, const Texture &screen, QSize canvas)
{
    const QRectF all(QPointF(0, 0), QSizeF(canvas));
    const auto coverUv = [&](QSize texSize) {
        const double ta = double(texSize.width()) / std::max(1, texSize.height());
        const double ca = double(canvas.width()) / canvas.height();
        double u0 = 0, v0 = 0, u1 = 1, v1 = 1;
        if (ta > ca) {
            const double w = ca / ta;
            u0 = (1 - w) / 2;
            u1 = u0 + w;
        } else {
            const double h = ta / ca;
            v0 = (1 - h) / 2;
            v1 = v0 + h;
        }
        return QVector4D(float(u0), float(v0), float(u1), float(v1));
    };

    if (frame.background == QLatin1String("image") && !frame.imagePath.isEmpty()) {
        if (m_bgImagePath != frame.imagePath) {
            m_bgImagePath = frame.imagePath;
            const QImage img(frame.imagePath);
            destroyTexture(m_bgImage);
            if (!img.isNull())
                upload(m_bgImage, img.convertToFormat(QImage::Format_RGBA8888), true);
        }
        if (m_bgImage.id) {
            m_gl.glBindTexture(GL_TEXTURE_2D, m_bgImage.id);
            m_program->setUniformValue("uUv", coverUv(m_bgImage.size));
            m_program->setUniformValue("uParams", QVector4D(0, 0, 0, 0));
            setColor("uColorA", Qt::black, 0.0);
            draw(kModeCoverTexture, all);
            return;
        }
    } else if (frame.background == QLatin1String("blur") && screen.id) {
        m_gl.glBindTexture(GL_TEXTURE_2D, screen.id);
        m_program->setUniformValue("uUv", coverUv(screen.size));
        m_program->setUniformValue("uParams", QVector4D(5.0f, 0, 0, 0));
        setColor("uColorA", Qt::black, 0.35);
        draw(kModeCoverTexture, all);
        return;
    }
    const bool gradient = frame.background == QLatin1String("gradient");
    setColor("uColorA", frame.color);
    setColor("uColorB", gradient ? frame.color2 : frame.color);
    m_program->setUniformValue("uParams", QVector4D(float(frame.gradientAngle * std::numbers::pi / 180.0), 0, 0, 0));
    draw(kModeFlat, all);
}

void ComposeRenderer::drawCursor(const CursorStyle &style, qint64 srcNs, const QRectF &content, double radius,
                                 const Camera &cam, QSize canvas)
{
    const double viewW = 1.0 / cam.scale;
    const double u0 = cam.cx - viewW / 2;
    const double v0 = cam.cy - viewW / 2;
    const auto toPx = [&](QPointF n) {
        return QPointF(content.x() + (n.x() - u0) / viewW * content.width(),
                       content.y() + (n.y() - v0) / viewW * content.height());
    };
    const double unit = double(canvas.height()) / 1080.0;

    setRect("uRect", content);
    m_program->setUniformValue("uRadius", float(radius));

    if (style.rippleStyle != QLatin1String("none") && style.rippleDurationMs > 0) {
        const qint64 dur = qint64(style.rippleDurationMs * 1e6);
        for (const CursorEvent &click : m_take->cursor.clicksBetween(srcNs - dur, srcNs + 1)) {
            const double p = std::clamp(double(srcNs - click.tNs) / double(dur), 0.0, 1.0);
            const QPointF c = toPx(QPointF(click.x, click.y));
            const double base = 26.0 * unit * style.size;
            const double alpha = std::pow(1.0 - p, 1.5) * 0.8;
            setColor("uColorA", style.rippleColor, alpha);
            m_program->setUniformValue("uParams", QVector4D(float(c.x()), float(c.y()), float(base * (0.4 + 1.6 * p)),
                                                            style.rippleStyle == QLatin1String("ring")
                                                                ? float(std::max(1.5, 3.0 * unit)) : 0.0f));
            const double extent = base * 2.2 + 4;
            draw(kModeRipple, QRectF(c.x() - extent, c.y() - extent, extent * 2, extent * 2));
        }
    }

    double opacity = 1.0;
    if (style.idleFade) {
        const double over = idleSeconds(srcNs) - style.idleSeconds;
        opacity = over <= 0 ? 1.0 : std::max(0.0, 1.0 - over / 0.5);
    }
    if (opacity <= 0.0)
        return;
    const Sprite *sprite = spriteFor(style, srcNs);
    if (!sprite || !sprite->tex.id)
        return;
    const TakeStream *screen = m_take->screen();
    const double k = content.width() / std::max(1, screen ? screen->w : sprite->tex.size.width()) * cam.scale
                     * style.size;
    const QPointF hot = toPx(smoothedPosition(srcNs, style.smoothingMs));
    const QRectF quad(hot.x() - sprite->hot.x() * k, hot.y() - sprite->hot.y() * k,
                      sprite->tex.size.width() * k, sprite->tex.size.height() * k);
    m_gl.glBindTexture(GL_TEXTURE_2D, sprite->tex.id);
    m_program->setUniformValue("uParams", QVector4D(float(opacity), 0, 0, 0));
    draw(kModeSprite, quad);
}

void ComposeRenderer::drawScreenLayer(qint64 srcNs, QSize canvas)
{
    const TakeStream *screen = m_take->screen();
    if (!screen)
        return;
    const QString path = m_take->streamPath(*screen);
    if (m_screenPath != path) {
        m_screenPath = path;
        if (!m_screenSource.open(path, screen->fps))
            m_screenPath.clear();
    }
    if (!m_screenSource.isOpen())
        return;
    const QImage frameImage = m_screenSource.frameAt(srcNs - screen->t0Ns);
    if (frameImage.isNull())
        return;
    if (m_screenTex.key != frameImage.cacheKey() || !m_screenTex.id)
        upload(m_screenTex, frameImage, true);

    const FrameStyle *frame = m_plan.frame ? &*m_plan.frame : nullptr;
    if (frame)
        drawBackground(*frame, m_screenTex, canvas);

    const double unit = double(canvas.height()) / 1080.0;
    const double pad = frame ? frame->padding * std::min(canvas.width(), canvas.height()) : 0.0;
    const QRectF inner(pad, pad, canvas.width() - 2 * pad, canvas.height() - 2 * pad);
    const QRectF content = fitRect(inner, double(frameImage.width()) / frameImage.height());
    const double radius = frame ? std::min(frame->cornerRadius * unit, std::min(content.width(), content.height()) / 2) : 0.0;

    Camera cam;
    if (m_camera) {
        const CameraState s = m_camera->stateAt(srcNs);
        cam.scale = std::max(1.0, s.scale);
        const double half = 0.5 / cam.scale;
        cam.cx = std::clamp(s.cx, half, 1.0 - half);
        cam.cy = std::clamp(s.cy, half, 1.0 - half);
    }
    const double half = 0.5 / cam.scale;

    setRect("uRect", content);
    m_program->setUniformValue("uRadius", float(radius));
    if (frame && frame->shadowOpacity > 0 && frame->shadowSize > 0) {
        const double blur = frame->shadowSize * unit;
        m_program->setUniformValue("uParams", QVector4D(float(frame->shadowOpacity), float(blur * 0.3), float(blur), 0));
        draw(kModeShadow, content.adjusted(-blur * 1.5, -blur * 1.5, blur * 1.5, blur * 1.5 + blur * 0.3));
    }

    m_gl.glBindTexture(GL_TEXTURE_2D, m_screenTex.id);
    m_program->setUniformValue("uUv", QVector4D(float(cam.cx - half), float(cam.cy - half), float(cam.cx + half), float(cam.cy + half)));
    setColor("uColorA", frame ? frame->borderColor : QColor(Qt::black));
    m_program->setUniformValue("uParams", QVector4D(frame ? float(frame->borderWidth * unit) : 0.0f, 0, 0, 0));
    draw(kModeScreen, content.adjusted(-1, -1, 1, 1));

    if (m_plan.cursor && !m_take->cursor.isEmpty())
        drawCursor(*m_plan.cursor, srcNs, content, radius, cam, canvas);
}

void ComposeRenderer::drawExtraLayer(const ComposePlan::Layer &layer, qint64 srcNs, QSize canvas)
{
    const TakeStream *stream = nullptr;
    FrameSource *source = sourceFor(layer.streamId, &stream);
    if (!source)
        return;
    const QImage img = source->frameAt(srcNs - stream->t0Ns);
    if (img.isNull())
        return;
    Texture &tex = m_layerTex[layer.streamId];
    if (tex.key != img.cacheKey() || !tex.id)
        upload(tex, img, true);
    const double aspect = double(img.width()) / img.height();
    const QSizeF canvasF(canvas);
    m_gl.glBindTexture(GL_TEXTURE_2D, tex.id);
    setColor("uColorA", Qt::black);
    m_program->setUniformValue("uParams", QVector4D(0, 0, 0, 0));

    if (!layer.pip) {
        const QRectF rect = fitRect(QRectF(QPointF(0, 0), canvasF), aspect);
        setRect("uRect", rect);
        m_program->setUniformValue("uRadius", 0.0f);
        m_program->setUniformValue("uUv", QVector4D(0, 0, 1, 1));
        draw(kModeScreen, rect.adjusted(-1, -1, 1, 1));
        return;
    }

    const PipStyle &pip = *layer.pip;
    const double unit = double(canvas.height()) / 1080.0;
    const QRectF rect = PipPlacement::rectAt(pip, srcNs, m_zoom, aspect, canvasF);
    if (rect.isEmpty())
        return;
    const bool circle = pip.shape == QLatin1String("circle");
    const double radius = circle ? rect.width() / 2
                          : pip.shape == QLatin1String("rect") ? 0.0
                          : std::min(pip.cornerRadius * unit, std::min(rect.width(), rect.height()) / 2);
    double u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    if (circle) {
        if (aspect > 1) {
            u0 = (1 - 1 / aspect) / 2;
            u1 = 1 - u0;
        } else {
            v0 = (1 - aspect) / 2;
            v1 = 1 - v0;
        }
    }
    if (pip.mirror)
        std::swap(u0, u1);

    setRect("uRect", rect);
    m_program->setUniformValue("uRadius", float(radius));
    if (pip.shadowSize > 0) {
        const double blur = pip.shadowSize * unit;
        m_program->setUniformValue("uParams", QVector4D(0.45f, float(blur * 0.3), float(blur), 0));
        draw(kModeShadow, rect.adjusted(-blur * 1.5, -blur * 1.5, blur * 1.5, blur * 1.5 + blur * 0.3));
    }
    m_gl.glBindTexture(GL_TEXTURE_2D, tex.id);
    m_program->setUniformValue("uUv", QVector4D(float(u0), float(v0), float(u1), float(v1)));
    setColor("uColorA", pip.borderColor);
    m_program->setUniformValue("uParams", QVector4D(float(pip.borderWidth * unit), 0, 0, 0));
    draw(kModeScreen, rect.adjusted(-1, -1, 1, 1));
}

void ComposeRenderer::drawKeystrokes(qint64 srcNs, QSize canvas)
{
    const KeystrokeStyle &style = *m_plan.keystrokes;
    const QList<KeystrokeLabel> labels = KeystrokeOverlay::labelsAt(m_keySpans, style, srcNs);
    if (labels.isEmpty())
        return;
    const double unit = double(canvas.height()) / 1080.0;
    QFont font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    font.setPixelSize(std::max(8, int(std::lround(style.fontSize * unit))));
    font.setWeight(QFont::Medium);
    const QFontMetricsF metrics(font);
    const double padX = font.pixelSize() * 0.9;
    const double padY = font.pixelSize() * 0.45;
    const double gap = font.pixelSize() * 0.4;
    const double height = std::ceil(metrics.height() + padY * 2);

    QList<double> widths;
    double total = 0;
    for (const KeystrokeLabel &l : labels) {
        widths << std::ceil(metrics.horizontalAdvance(l.text) + padX * 2);
        total += widths.last() + (widths.size() > 1 ? gap : 0);
    }
    QImage img(int(std::ceil(total)), int(height), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(font);
    double x = 0;
    for (int i = 0; i < labels.size(); ++i) {
        p.setOpacity(labels[i].alpha);
        QColor bg = style.background;
        bg.setAlphaF(std::clamp(style.backgroundOpacity, 0.0, 1.0));
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        const double r = std::min(style.cornerRadius * unit, height / 2);
        p.drawRoundedRect(QRectF(x, 0, widths[i], height), r, r);
        p.setPen(Qt::white);
        p.drawText(QRectF(x, 0, widths[i], height), Qt::AlignCenter, labels[i].text);
        x += widths[i] + gap;
    }
    p.end();

    const double margin = 0.06 * canvas.height();
    double left = (canvas.width() - img.width()) / 2.0;
    if (style.position == QLatin1String("bottomLeft"))
        left = margin;
    else if (style.position == QLatin1String("bottomRight"))
        left = canvas.width() - margin - img.width();
    const double top = style.position == QLatin1String("top") ? margin : canvas.height() - margin - img.height();
    const QRectF quad(std::round(left), std::round(top), img.width(), img.height());

    upload(m_overlayTex, img.convertToFormat(QImage::Format_RGBA8888), false);
    m_gl.glBindTexture(GL_TEXTURE_2D, m_overlayTex.id);
    setRect("uRect", quad.adjusted(-1, -1, 1, 1));
    m_program->setUniformValue("uRadius", 0.0f);
    m_program->setUniformValue("uParams", QVector4D(1, 0, 0, 0));
    draw(kModeSprite, quad);
}

bool ComposeRenderer::renderFrame(qint64 outputTimeNs, QSize targetSize)
{
    if (!m_take || targetSize.isEmpty() || m_plan.layers.isEmpty())
        return false;
    ContextScope scope(this);
    if (!scope.ok())
        return false;

    ensureFbo(targetSize);
    resetState();
    m_fbo->bind();
    m_gl.glViewport(0, 0, targetSize.width(), targetSize.height());
    m_gl.glClearColor(0, 0, 0, 1);
    m_gl.glClear(GL_COLOR_BUFFER_BIT);
    m_gl.glEnable(GL_BLEND);
    m_gl.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    m_program->bind();
    m_program->setUniformValue("uCanvas", QVector2D(float(targetSize.width()), float(targetSize.height())));
    m_program->setUniformValue("uTex", 0);
    m_program->setUniformValue("uUv", QVector4D(0, 0, 1, 1));
    m_program->setUniformValue("uColorB", QVector4D(0, 0, 0, 1));
    m_program->setUniformValue("uParams", QVector4D(0, 0, 0, 0));
    m_program->setUniformValue("uRect", QVector4D(0, 0, 1, 1));
    m_program->setUniformValue("uRadius", 0.0f);
    m_program->setUniformValue("uQuad", QVector4D(0, 0, 1, 1));
    m_program->setUniformValue("uColorA", QVector4D(0, 0, 0, 1));

    const qint64 srcNs = m_plan.timeMap.outputToSource(outputTimeNs);
    m_zoom = m_camera ? std::max(1.0, m_camera->stateAt(srcNs).scale) : 1.0;
    for (const ComposePlan::Layer &layer : std::as_const(m_plan.layers)) {
        if (layer.screen)
            drawScreenLayer(srcNs, targetSize);
        else
            drawExtraLayer(layer, srcNs, targetSize);
    }
    if (m_plan.keystrokes)
        drawKeystrokes(srcNs, targetSize);

    m_program->release();
    m_gl.glBindTexture(GL_TEXTURE_2D, 0);
    m_gl.glDisable(GL_BLEND);
    m_fbo->release();
    m_gl.glFinish();
    return true;
}

QImage ComposeRenderer::image()
{
    if (!m_fbo)
        return {};
    ContextScope scope(this);
    if (!scope.ok())
        return {};
    QImage out(m_fbo->size(), QImage::Format_RGBA8888);
    m_fbo->bind();
    m_gl.glPixelStorei(GL_PACK_ALIGNMENT, 4);
    m_gl.glReadPixels(0, 0, out.width(), out.height(), GL_RGBA, GL_UNSIGNED_BYTE, out.bits());
    m_fbo->release();
    return out;
}

bool ComposeRenderer::beginReadback(int slot)
{
    if (!m_fbo || slot < 0 || slot > 1)
        return false;
    ContextScope scope(this);
    if (!scope.ok())
        return false;
    const QSize size = m_fbo->size();
    const qint64 bytes = qint64(size.width()) * size.height() * 4;
    if (!m_pbo[slot])
        m_gl.glGenBuffers(1, &m_pbo[slot]);
    m_gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pbo[slot]);
    if (m_pboBytes[slot] != bytes) {
        m_gl.glBufferData(GL_PIXEL_PACK_BUFFER, bytes, nullptr, GL_STREAM_READ);
        m_pboBytes[slot] = bytes;
    }
    m_fbo->bind();
    m_gl.glPixelStorei(GL_PACK_ALIGNMENT, 4);
    m_gl.glReadPixels(0, 0, size.width(), size.height(), GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    m_fbo->release();
    m_gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    m_pboSize[slot] = size;
    return true;
}

QImage ComposeRenderer::finishReadback(int slot)
{
    if (slot < 0 || slot > 1 || !m_pbo[slot] || m_pboSize[slot].isEmpty())
        return {};
    ContextScope scope(this);
    if (!scope.ok())
        return {};
    QImage out(m_pboSize[slot], QImage::Format_RGBA8888);
    m_gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pbo[slot]);
    const void *data = m_gl.glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, m_pboBytes[slot], GL_MAP_READ_BIT);
    if (data) {
        std::memcpy(out.bits(), data, size_t(m_pboBytes[slot]));
        m_gl.glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    } else {
        out = QImage();
    }
    m_gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    return out;
}

GLuint ComposeRenderer::texture() const
{
    return m_fbo ? m_fbo->texture() : 0;
}

QSize ComposeRenderer::textureSize() const
{
    return m_fbo ? m_fbo->size() : QSize();
}
