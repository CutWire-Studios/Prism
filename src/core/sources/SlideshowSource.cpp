#include "core/sources/SlideshowSource.h"
#include "core/media/StillImage.h"
#include "core/sources/ImageSource.h"
#include <QDir>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QImageReader>
#include <QSurfaceFormat>
#include <QDebug>

// Cap the slideshow working resolution. Native camera images (e.g. 6720×4480)
// offer no visual benefit on screen but make every transition frame do a huge
// GPU→CPU readback + pixel conversion, which stalls the UI. Clamp the longest
// side; all downstream buffers/textures/readbacks scale with this size.
static constexpr int kMaxSlideDimension = 1920;

static QSize cappedSlideSize(QSize s) {
    if (s.isEmpty()) return s;
    const int longest = qMax(s.width(), s.height());
    if (longest <= kMaxSlideDimension) return s;
    return s.scaled(kMaxSlideDimension, kMaxSlideDimension, Qt::KeepAspectRatio);
}

// ── Load helpers ──────────────────────────────────────────────────────────────

SlideshowSource::~SlideshowSource() {
    destroyGL();
}

void SlideshowSource::setTransition(const QString &id) {
    if (m_transition == id) return;
    m_transition = id;
    if (m_transitioning && id.isEmpty())
        m_transitioning = false;
}

bool SlideshowSource::loadFolder(const QString &folderPath, int intervalMs) {
    m_name = QFileInfo(folderPath).fileName();

    QDir dir(folderPath);
    dir.setFilter(QDir::Files | QDir::NoDotAndDotDot);
    dir.setSorting(QDir::Name | QDir::IgnoreCase);

    QStringList files;
    for (const QString &f : dir.entryList()) {
        if (ImageSource::isStaticImageFile(f))
            files << dir.absoluteFilePath(f);
    }

    return loadFiles(files, intervalMs);
}

bool SlideshowSource::loadFiles(const QStringList &filePaths, int intervalMs) {
    destroyGL();

    m_intervalMs = intervalMs;
    m_paths.clear();
    m_currentSlide = QImage();
    m_fromSlide = QImage();
    m_toSlide = QImage();
    m_current  = 0;
    m_frameSize = {};
    m_elapsed.invalidate();
    m_transitioning = false;

    for (const QString &path : filePaths) {
        QImageReader reader(path);
        if (!reader.canRead()) continue;

        if (m_frameSize.isEmpty()) {
            m_frameSize = cappedSlideSize(reader.size());
            m_currentSlide = loadSlideImage(path);
            if (m_currentSlide.isNull()) {
                m_frameSize = {};
                continue;
            }
        }

        m_paths.append(path);
    }

    return !m_paths.isEmpty();
}

QImage SlideshowSource::loadSlideImage(const QString &path) const {
    // Decode bounded to the capped size — JPEG/etc. decoders scale during
    // decode, so we never allocate the full native-resolution image.
    QImage img = StillImage::decode(path, m_frameSize.width(), m_frameSize.height());
    if (img.isNull()) return {};
    if (!m_frameSize.isEmpty() && img.size() != m_frameSize)
        img = img.scaled(m_frameSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    if (img.format() != QImage::Format_RGB888)
        img = img.convertToFormat(QImage::Format_RGB888);
    return img;
}

// ── Offscreen GL ──────────────────────────────────────────────────────────────

bool SlideshowSource::initGL() {
    if (m_frameSize.isEmpty()) return false;

    QSurfaceFormat fmt;
    fmt.setProfile(QSurfaceFormat::CompatibilityProfile);

    m_surface = new QOffscreenSurface();
    m_surface->setFormat(fmt);
    m_surface->create();
    if (!m_surface->isValid()) {
        qWarning() << "SlideshowSource: failed to create offscreen surface";
        delete m_surface; m_surface = nullptr;
        return false;
    }

    m_context = new QOpenGLContext();
    m_context->setFormat(fmt);
    // Share with the global context so the FBO texture is usable by VideoWidget.
    if (QOpenGLContext *share = QOpenGLContext::globalShareContext())
        m_context->setShareContext(share);
    if (!m_context->create()) {
        qWarning() << "SlideshowSource: failed to create GL context";
        delete m_surface; m_surface = nullptr;
        delete m_context; m_context = nullptr;
        return false;
    }

    m_context->makeCurrent(m_surface);

    m_fbo = new QOpenGLFramebufferObject(m_frameSize);
    if (!m_fbo->isValid()) {
        qWarning() << "SlideshowSource: failed to create FBO";
        delete m_fbo;     m_fbo     = nullptr;
        m_context->doneCurrent();
        delete m_context; m_context = nullptr;
        delete m_surface; m_surface = nullptr;
        return false;
    }

    auto *f = m_context->functions();
    f->glGenTextures(1, &m_texFrom);
    f->glGenTextures(1, &m_texTo);

    m_glInitialized = true;

    m_context->doneCurrent();
    return true;
}

void SlideshowSource::destroyGL() {
    if (!m_glInitialized) return;
    m_context->makeCurrent(m_surface);
    auto *f = m_context->functions();
    m_shader.releaseGL();
    if (m_texFrom) {
        f->glDeleteTextures(1, &m_texFrom);
        m_texFrom = 0;
    }
    if (m_texTo) {
        f->glDeleteTextures(1, &m_texTo);
        m_texTo = 0;
    }
    delete m_fbo;     m_fbo     = nullptr;
    m_context->doneCurrent();
    delete m_context; m_context = nullptr;
    delete m_surface; m_surface = nullptr;
    m_glInitialized = false;
}

void SlideshowSource::uploadSlideTexture(unsigned int tex, const QImage &img) {
    if (img.isNull()) return;

    QImage upload = img;
    if (upload.format() != QImage::Format_RGB888 || !upload.isDetached())
        upload = img.convertToFormat(QImage::Format_RGB888);

    auto *f = m_context->functions();
    f->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    f->glBindTexture(GL_TEXTURE_2D, tex);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, upload.width(), upload.height(), 0,
                    GL_RGB, GL_UNSIGNED_BYTE, upload.constBits());
    f->glBindTexture(GL_TEXTURE_2D, 0);
}

bool SlideshowSource::renderTransition(float progress) {
    auto *f = m_context->functions();
    const int w = m_frameSize.width(), h = m_frameSize.height();

    m_fbo->bind();
    f->glViewport(0, 0, w, h);
    f->glClearColor(0.f, 0.f, 0.f, 1.f);
    f->glClear(GL_COLOR_BUFFER_BIT);
    const bool ok = m_shader.render(m_transition, m_texFrom, m_texTo, progress, w, h, false);
    m_fbo->release();

    // Flush so the FBO texture is complete before VideoWidget's shared context
    // samples it. No pixel readback — the texture is consumed directly on the GPU.
    f->glFlush();
    return ok;
}

// ── MediaSource interface ─────────────────────────────────────────────────────

const uint8_t *SlideshowSource::frameData() const {
    // During a transition the live frame lives in the FBO texture (glTexture());
    // frameData() returns the CPU slide only as a fallback for non-GL consumers
    // (e.g. deck preview thumbnails), which is the outgoing slide mid-transition.
    if (m_paths.isEmpty() || m_currentSlide.isNull()) return nullptr;
    return reinterpret_cast<const uint8_t *>(m_currentSlide.constBits());
}

unsigned int SlideshowSource::glTexture() const {
    if (m_transitioning && m_glInitialized && m_fbo)
        return m_fbo->texture();
    return 0;
}

bool SlideshowSource::nextFrame() {
    if (m_paths.isEmpty()) return false;

    if (!m_elapsed.isValid()) {
        m_elapsed.start();
        return false;
    }

    if (m_paths.size() < 2) return false;

    if (m_transitioning && !m_transition.isEmpty()) {
        if (!m_glInitialized && !initGL()) {
            m_transitioning = false;
            m_fromSlide = QImage();
            m_toSlide = QImage();
            return true;
        }

        m_context->makeCurrent(m_surface);
        const float progress = qMin(1.0f,
            static_cast<float>(m_transElapsed.elapsed()) / qMax(1, m_transitionMs));
        const bool rendered = renderTransition(progress);
        m_context->doneCurrent();

        if (progress >= 1.0f || !rendered) {
            m_transitioning = false;
            m_currentSlide = std::move(m_toSlide);
            m_fromSlide = QImage();
        }
        return true;
    }

    if (m_elapsed.elapsed() >= m_intervalMs) {
        m_prevIndex = m_current;
        m_current = (m_current + 1) % m_paths.size();
        m_elapsed.restart();

        if (!m_transition.isEmpty()) {
            m_fromSlide = loadSlideImage(m_paths[m_prevIndex]);
            m_toSlide = loadSlideImage(m_paths[m_current]);
            if (m_fromSlide.isNull() || m_toSlide.isNull()) {
                if (!m_toSlide.isNull())
                    m_currentSlide = std::move(m_toSlide);
                m_fromSlide = QImage();
                return true;
            }

            if (!m_glInitialized && !initGL()) {
                m_transitioning = false;
                m_currentSlide = std::move(m_toSlide);
                m_fromSlide = QImage();
                return true;
            }

            m_context->makeCurrent(m_surface);
            uploadSlideTexture(m_texFrom, m_fromSlide);
            uploadSlideTexture(m_texTo, m_toSlide);
            m_transitioning = renderTransition(0.f);
            m_transElapsed.start();
            m_context->doneCurrent();
            if (!m_transitioning) {
                m_currentSlide = std::move(m_toSlide);
                m_fromSlide = QImage();
            }
            return true;
        }

        m_currentSlide = loadSlideImage(m_paths[m_current]);
        return true;
    }

    return false;
}
