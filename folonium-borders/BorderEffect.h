// A thin accent outline around every decorated, non-monocle window.
// SPDX-License-Identifier: MIT
#pragma once

#include <effect/effect.h>

#include <QColor>

namespace KWin
{
class EffectWindow;
class Region;
class RenderTarget;
class RenderViewport;
class WindowPaintData;
}

class BorderEffect : public KWin::Effect
{
    Q_OBJECT

public:
    BorderEffect();
    ~BorderEffect() override;

    static bool supported();
    static bool enabledByDefault() { return false; }

    void reconfigure(ReconfigureFlags flags) override;
    bool isActive() const override;
    int requestedEffectChainPosition() const override;
    bool drawWindow(const KWin::RenderTarget &renderTarget,
                    const KWin::RenderViewport &viewport,
                    KWin::EffectWindow *window,
                    int mask,
                    const KWin::Region &deviceRegion,
                    KWin::WindowPaintData &data) override;

private:
    bool shouldPaint(KWin::EffectWindow *window) const;
    void fillRect(const KWin::RenderTarget &renderTarget,
                  const KWin::RenderViewport &viewport,
                  const KWin::RectF &rect,
                  const KWin::Region &deviceRegion);
    void reloadColor();

    QColor m_color;
    int m_width = 2;
};
