#pragma once

#include "core/render/TransitionShader.h"
#include "core/sources/MediaSource.h"
#include <QImage>
#include <QElapsedTimer>
#include <QStringList>

class QOffscreenSurface;
class QOpenGLContext;
class QOpenGLFramebufferObject;

// MediaSource that cycles through a folder (or list) of static images.
//
// Slide file paths are stored on load; only the current slide (and from/to pair
// during a transition) are decoded at once. Images are normalised to the first
// slide's pixel size so GL textures stay the same dimensions.
// nextFrame() advances the slide when enough time has passed (intervalMs);
// VideoWidget's 33 ms frame timer drives the polling — no extra QTimer needed.

class SlideshowSource : public MediaSource {
public:
    SlideshowSource() = default;
    ~SlideshowSource() override;

    // Load all supported images from a folder, sorted by filename.
    bool loadFolder(const QString &folderPath, int intervalMs = 3000);

    // Load an explicit list of image file paths.
    bool loadFiles(const QStringList &filePaths, int intervalMs = 3000);

    void setIntervalMs(int ms) { m_intervalMs = ms; }
    int  intervalMs()    const { return m_intervalMs; }
    int  count()         const { return m_paths.size(); }
    int  currentIndex()  const { return m_current; }

    /// TransitionCatalog id; empty for a hard cut.
    void    setTransition(const QString &id);
    QString transition()       const { return m_transition; }
    void   setTransitionMs(int ms) { m_transitionMs = ms; }
    int    transitionMs()     const { return m_transitionMs; }

    Type    type()        const override { return Type::Slideshow; }
    bool    isReady()     const override {
        if (m_paths.isEmpty()) return false;
        if (m_transitioning && m_glInitialized)
            return true;
        return !m_currentSlide.isNull();
    }
    QSize   frameSize()   const override { return m_frameSize; }
    const uint8_t *frameData() const override;
    unsigned int   glTexture() const override;

    // Returns true when the slide advances (triggers a GL texture re-upload).
    bool    nextFrame()         override;

    QString displayName() const override { return m_name; }

private:
    bool initGL();
    void destroyGL();
    void uploadSlideTexture(unsigned int tex, const QImage &img);
    bool renderTransition(float progress);
    QImage loadSlideImage(const QString &path) const;

    QStringList m_paths;         // sorted image file paths
    QImage      m_currentSlide;  // Format_RGB888, decoded current frame
    QImage      m_fromSlide;     // outgoing slide during transition
    QImage      m_toSlide;       // incoming slide during transition
    QSize         m_frameSize;
    int           m_current    = 0;
    int           m_intervalMs = 3000;
    QElapsedTimer m_elapsed;
    QString       m_name;

    QString m_transition;
    int    m_transitionMs   = 800;
    int    m_prevIndex        = 0;
    QElapsedTimer m_transElapsed;
    bool   m_transitioning    = false;

    QOffscreenSurface        *m_surface = nullptr;
    QOpenGLContext           *m_context = nullptr;
    QOpenGLFramebufferObject *m_fbo     = nullptr;
    TransitionShader          m_shader;
    unsigned int m_texFrom  = 0;
    unsigned int m_texTo    = 0;
    bool m_glInitialized    = false;
};
