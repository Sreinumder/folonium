// A thin accent outline around every decorated, non-monocle window.
// SPDX-License-Identifier: MIT
#include "BorderEffect.h"

#include <core/rendertarget.h>
#include <core/renderviewport.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>
#include <opengl/glplatform.h>
#include <opengl/glshader.h>
#include <opengl/glshadermanager.h>
#include <opengl/glvertexbuffer.h>
#include <window.h>

#include <KConfigGroup>
#include <KSharedConfig>
#include <QMatrix4x4>
#include <QVector2D>

#include <epoxy/gl.h>

#include <algorithm>

namespace
{
QMatrix4x4 logicalProjection(const KWin::RenderViewport &viewport)
{
    QMatrix4x4 matrix = viewport.projectionMatrix();
    matrix.scale(viewport.scale());
    return matrix;
}

void setOutputColorspace(KWin::GLShader *shader, const KWin::RenderTarget &renderTarget)
{
    shader->setColorspaceUniforms(KWin::ColorDescription::sRGB,
                                  renderTarget.colorDescription(),
                                  KWin::RenderingIntent::Perceptual);
}
}

BorderEffect::BorderEffect()
{
    reloadColor();
}

BorderEffect::~BorderEffect() = default;

bool BorderEffect::supported()
{
    return KWin::effects->isOpenGLCompositing();
}

void BorderEffect::reconfigure(ReconfigureFlags)
{
    const KConfigGroup group(KSharedConfig::openConfig(QStringLiteral("kwinrc")),
                             QStringLiteral("Effect-folonium_borders"));
    m_width = std::max(0, group.readEntry("BorderWidth", 2));
    reloadColor();
}

bool BorderEffect::isActive() const
{
    return KWin::effects->isOpenGLCompositing() && m_width > 0;
}

int BorderEffect::requestedEffectChainPosition() const
{
    return 96;
}

void BorderEffect::reloadColor()
{
    const KConfigGroup selection(KSharedConfig::openConfig(QStringLiteral("kdeglobals")),
                                 QStringLiteral("Colors:Selection"));
    m_color = QColor(selection.readEntry("BackgroundNormal", QStringLiteral("#3daee9")));
    if (!m_color.isValid()) {
        m_color = QColor(0x3d, 0xae, 0xe9);
    }
    m_color.setAlpha(235);
}

bool BorderEffect::shouldPaint(KWin::EffectWindow *window) const
{
    if (!window || window->isDeleted() || !window->isVisible() || window->isMinimized()) {
        return false;
    }
    if (!window->isOnCurrentDesktop() || !window->isOnCurrentActivity()) {
        return false;
    }
    if (!window->isNormalWindow() && !window->isDialog()) {
        return false;
    }
    if (window->isFullScreen() || window->isNotification() || window->isOnScreenDisplay()) {
        return false;
    }
    // The tiling script sets noBorder for monocle windows (and for the border
    // modes that want no decoration). A maximized window in monocle is also
    // typically noBorder, but skip it explicitly for safety.
    const KWin::Window *kwinWindow = window->window();
    if (!kwinWindow || kwinWindow->noBorder()) {
        return false;
    }
    if (kwinWindow->maximizeMode() == KWin::MaximizeFull) {
        return false;
    }
    return true;
}

bool BorderEffect::drawWindow(const KWin::RenderTarget &renderTarget,
                              const KWin::RenderViewport &viewport,
                              KWin::EffectWindow *window,
                              int mask,
                              const KWin::Region &deviceRegion,
                              KWin::WindowPaintData &data)
{
    const bool painted = KWin::effects->drawWindow(renderTarget, viewport, window, mask, deviceRegion, data);
    if (!painted || !shouldPaint(window)) {
        return painted;
    }

    const KWin::RectF frame = window->frameGeometry();
    const double width = m_width;
    // Draw the band on the inside edge so it never overlaps a neighbouring tile.
    fillRect(renderTarget, viewport,
             KWin::RectF(frame.x(), frame.y(), frame.width(), width), deviceRegion);
    fillRect(renderTarget, viewport,
             KWin::RectF(frame.x(), frame.y() + frame.height() - width, frame.width(), width), deviceRegion);
    fillRect(renderTarget, viewport,
             KWin::RectF(frame.x(), frame.y() + width, width, std::max(0.0, frame.height() - 2 * width)), deviceRegion);
    fillRect(renderTarget, viewport,
             KWin::RectF(frame.x() + frame.width() - width, frame.y() + width, width,
                         std::max(0.0, frame.height() - 2 * width)), deviceRegion);
    return painted;
}

void BorderEffect::fillRect(const KWin::RenderTarget &renderTarget,
                            const KWin::RenderViewport &viewport,
                            const KWin::RectF &rect,
                            const KWin::Region &deviceRegion)
{
    std::vector<QVector2D> vertices;
    for (const KWin::Rect &deviceRect : deviceRegion.rects()) {
        const KWin::RectF part = viewport.mapFromDeviceCoordinates(KWin::RectF(deviceRect)).intersected(rect);
        if (part.isEmpty()) {
            continue;
        }
        const QVector2D topLeft(part.left(), part.top());
        const QVector2D topRight(part.right(), part.top());
        const QVector2D bottomLeft(part.left(), part.bottom());
        const QVector2D bottomRight(part.right(), part.bottom());
        for (const QVector2D &vertex : {topLeft, topRight, bottomLeft, bottomLeft, topRight, bottomRight}) {
            vertices.push_back(vertex);
        }
    }
    if (vertices.empty()) {
        return;
    }

    KWin::GLShader *shader = KWin::ShaderManager::instance()->pushShader(
        KWin::ShaderTrait::UniformColor | KWin::ShaderTrait::TransformColorspace);
    setOutputColorspace(shader, renderTarget);
    shader->setUniform(KWin::GLShader::Mat4Uniform::ModelViewProjectionMatrix, logicalProjection(viewport));
    const double alpha = m_color.alphaF();
    shader->setUniform(KWin::GLShader::ColorUniform::Color,
                       QVector4D(m_color.redF() * alpha, m_color.greenF() * alpha,
                                 m_color.blueF() * alpha, alpha));
    KWin::GLVertexBuffer *buffer = KWin::GLVertexBuffer::streamingBuffer();
    buffer->reset();
    buffer->setVertices(vertices);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    buffer->render(GL_TRIANGLES);
    glDisable(GL_BLEND);
    KWin::ShaderManager::instance()->popShader();
}
