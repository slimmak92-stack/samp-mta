#pragma once
// Original logo: a rounded tile in the accent gradient with a white "S" built from two arcs, plus a two-tone
// wordmark. Drawn with GDI+ so it stays sharp at any size and also makes the window / taskbar icon at run time.
// (assets/make_icon.py draws the same shapes into assets/launcher.ico for the .exe file icon.)
#include "theme.hpp"

namespace logo {

using gfx::Painter;

// Tile + S centred on (cx, cy), `size` = tile edge in pixels.
inline void DrawMark(Painter& p, float cx, float cy, float size)
{
    const float x = cx - size / 2.0f, y = cy - size / 2.0f;
    p.RoundGradient(gfx::Rc(x, y, size, size), size * 0.28f, theme::kAccent, theme::kAccent2, 45.0f);
    const float r = size * 0.15f, w = size * 0.12f;
    gfx::Stroke k(gfx::Rgb(255, 255, 255), w);
    // Top bowl runs counter-clockwise from the upper right, the bottom bowl clockwise to the lower left. They meet at (cx, cy).
    p.G().DrawArc(&k.pen, cx - r, cy - 2.0f * r, 2.0f * r, 2.0f * r, 335.0f, -245.0f);
    p.G().DrawArc(&k.pen, cx - r, cy, 2.0f * r, 2.0f * r, 270.0f, 245.0f);
}

// Mark + two-tone wordmark; (x, cy) is the left edge and vertical centre. Returns the right edge.
inline float DrawWordmark(Painter& p, float x, float cy, float markSize)
{
    DrawMark(p, x + markSize / 2.0f, cy, markSize);
    const float fs = markSize * 0.7f;
    const float tx = x + markSize + 8.0f, ty = cy - fs * 0.62f;
    const float wa = p.Measure(theme::kBrandA, fs, true);
    p.Text(theme::kBrandA, tx, ty, fs, theme::kText, true);
    p.GradientText(theme::kBrandB, tx + wa, ty, fs, theme::kAccent, theme::kAccent2);
    return tx + wa + p.Measure(theme::kBrandB, fs, true);
}

// Caller owns the returned icon (DestroyIcon). nullptr on failure.
inline HICON MakeIcon(int px, const Gdiplus::FontFamily& family)
{
    Gdiplus::Bitmap bmp(px, px, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g(&bmp);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        Painter p(g, family);
        DrawMark(p, px / 2.0f, px / 2.0f, static_cast<float>(px) - 1.0f);
    }
    HICON icon = nullptr;
    return bmp.GetHICON(&icon) == Gdiplus::Ok ? icon : nullptr;
}

} // namespace logo
