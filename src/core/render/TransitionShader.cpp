#include "core/render/TransitionShader.h"

#include <QDebug>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>

namespace {

constexpr const char *kVertexShader = R"(#version 120
attribute vec2 a_position;
varying vec2 v_texCoord;
void main() {
    v_texCoord = a_position * 0.5 + 0.5;
    gl_Position = vec4(a_position, 0.0, 1.0);
}
)";

QString readResource(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "TransitionShader: cannot open" << path;
        return {};
    }
    return QString::fromUtf8(f.readAll());
}

} // namespace

const QList<TransitionInfo> &TransitionCatalog::all() {
    static const QList<TransitionInfo> list = [] {
        QList<TransitionInfo> out;
        const QJsonArray arr = QJsonDocument::fromJson(
            readResource(QStringLiteral(":/transitions/catalog.json")).toUtf8()).array();
        for (const QJsonValue &v : arr) {
            const QJsonObject o = v.toObject();
            out.append({o.value(QStringLiteral("id")).toString(), o.value(QStringLiteral("name")).toString(),
                        o.value(QStringLiteral("category")).toString()});
        }
        return out;
    }();
    return list;
}

int TransitionCatalog::indexOf(const QString &id) {
    const QList<TransitionInfo> &list = all();
    for (int i = 0; i < list.size(); ++i)
        if (list[i].id == id)
            return i;
    return -1;
}

QOpenGLShaderProgram *TransitionShader::program(const QString &id) {
    const auto it = m_programs.constFind(id);
    if (it != m_programs.constEnd())
        return it.value();

    QOpenGLShaderProgram *prog = nullptr;
    if (TransitionCatalog::indexOf(id) >= 0) {
        static const QString preamble = readResource(QStringLiteral(":/transitions/preamble.glsl"));
        const QString body = readResource(QStringLiteral(":/transitions/%1.glsl").arg(id));
        prog = new QOpenGLShaderProgram();
        prog->bindAttributeLocation("a_position", 0);
        if (body.isEmpty()
            || !prog->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader)
            || !prog->addShaderFromSourceCode(QOpenGLShader::Fragment, preamble + body)
            || !prog->link()) {
            qWarning() << "TransitionShader: failed to build" << id << prog->log();
            delete prog;
            prog = nullptr;
        }
    }
    m_programs.insert(id, prog);
    return prog;
}

bool TransitionShader::render(const QString &id, GLuint from, GLuint to, float progress, int width,
                              int height, bool flipInput) {
    QOpenGLShaderProgram *prog = program(id);
    if (!prog)
        return false;

    QOpenGLFunctions *f = QOpenGLContext::currentContext()->functions();
    if (!m_vbo) {
        static const float quad[] = {-1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f};
        f->glGenBuffers(1, &m_vbo);
        f->glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
        f->glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    } else {
        f->glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    }

    prog->bind();
    prog->setUniformValue("u_progress", progress);
    prog->setUniformValue("u_resolution", float(width), float(height));
    prog->setUniformValue("u_flipInput", flipInput ? 1.f : 0.f);
    prog->setUniformValue("u_fromTexture", 0);
    prog->setUniformValue("u_toTexture", 1);

    // Upstream shaders assume clamp-to-edge when sampling outside [0,1].
    const GLuint textures[] = {from, to};
    for (int unit = 1; unit >= 0; --unit) {
        f->glActiveTexture(GL_TEXTURE0 + unit);
        f->glBindTexture(GL_TEXTURE_2D, textures[unit]);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    f->glEnableVertexAttribArray(0);
    f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    f->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    f->glDisableVertexAttribArray(0);

    f->glActiveTexture(GL_TEXTURE1);
    f->glBindTexture(GL_TEXTURE_2D, 0);
    f->glActiveTexture(GL_TEXTURE0);
    f->glBindTexture(GL_TEXTURE_2D, 0);
    f->glBindBuffer(GL_ARRAY_BUFFER, 0);
    prog->release();
    return true;
}

void TransitionShader::releaseGL() {
    qDeleteAll(m_programs);
    m_programs.clear();
    if (m_vbo) {
        QOpenGLContext::currentContext()->functions()->glDeleteBuffers(1, &m_vbo);
        m_vbo = 0;
    }
}
