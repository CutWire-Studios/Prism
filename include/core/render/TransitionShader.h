#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <qopengl.h>

class QOpenGLShaderProgram;

/// One shader transition from resources/transitions (ported from drift-addons transitions-core).
struct TransitionInfo {
    QString id;
    QString name;
    QString category;
};

namespace TransitionCatalog {
/// Every bundled shader transition, in display order.
const QList<TransitionInfo> &all();
/// Position of @p id in all(), or -1.
int indexOf(const QString &id);
}

/// Renders catalog transitions between two textures into the bound framebuffer. Shared by the deck
/// compositor and the slideshow source. Programs are compiled per id on first use and belong to the
/// GL context that was current then, so call render() and releaseGL() with that same context current.
class TransitionShader {
public:
    TransitionShader() = default;
    TransitionShader(const TransitionShader &) = delete;
    TransitionShader &operator=(const TransitionShader &) = delete;

    /// Fills the current viewport with transition @p id at @p progress (0 = from, 1 = to).
    /// @p flipInput: the input textures store the image's top row at v == 1 (GL-upright FBOs).
    /// The output always has the image's top row at framebuffer row 0. Returns false when @p id
    /// is unknown or its shader failed to build.
    bool render(const QString &id, GLuint from, GLuint to, float progress, int width, int height,
                bool flipInput);
    void releaseGL();

private:
    QOpenGLShaderProgram *program(const QString &id);

    QHash<QString, QOpenGLShaderProgram *> m_programs; // nullptr caches a failed build
    GLuint m_vbo = 0;
};
