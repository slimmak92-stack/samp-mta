#pragma once
// The logo is assets/logo.png, embedded in the exe as the LOGO_PNG resource (launcher.rc) and drawn with GDI+.
// If the resource is missing the launcher falls back to a drawn mark (accent tile with an "S") so nothing breaks.
// assets/make_icon.py turns the same picture into assets/launcher.ico for the .exe file icon.
#include <shlwapi.h>

#include <memory>

#include "theme.hpp"

namespace logo {

using gfx::Painter;

inline std::unique_ptr<Gdiplus::Bitmap>& Picture()
{
    static std::unique_ptr<Gdiplus::Bitmap> bmp;
    return bmp;
}

// Call after GdiplusStartup. False if the resource is absent or does not decode (the fallback mark is used then).
inline bool Load(HINSTANCE inst)
{
    HRSRC res = FindResourceW(inst, L"LOGO_PNG", RT_RCDATA);
    if (!res) return false;
    HGLOBAL mem = LoadResource(inst, res);
    const void* data = mem ? LockResource(mem) : nullptr;
    const DWORD size = SizeofResource(inst, res);
    if (!data || !size) return false;
    IStream* stream = SHCreateMemStream(static_cast<const BYTE*>(data), size);
    if (!stream) return false;
    std::unique_ptr<Gdiplus::Bitmap> decoded(Gdiplus::Bitmap::FromStream(stream));
    bool ok = false;
    if (decoded && decoded->GetLastStatus() == Gdiplus::Ok) {
        // A bitmap decoded from a stream needs that stream for its whole life; a copy does not.
        std::unique_ptr<Gdiplus::Bitmap> copy(decoded->Clone(0, 0, static_cast<INT>(decoded->GetWidth()), static_cast<INT>(decoded->GetHeight()),
                                                              PixelFormat32bppARGB));
        if (copy && copy->GetLastStatus() == Gdiplus::Ok) {
            Picture() = std::move(copy);
            ok = true;
        }
    }
    decoded.reset();
    stream->Release();
    return ok;
}

// Must run before GdiplusShutdown.
inline void Unload() { Picture().reset(); }

// Picture-less fallback first; DrawBadge below picks the picture when there is one.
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

// The logo picture as a rounded square, or the drawn mark when no picture was loaded.
inline void DrawBadge(Painter& p, const gfx::RectF& r, float radius)
{
    if (Picture()) p.ImageRound(Picture().get(), r, radius);
    else DrawMark(p, r.X + r.Width / 2.0f, r.Y + r.Height / 2.0f, r.Width);
}

// A wide strip cut out of the middle of the picture (it holds the lettering), faded by `alpha`. Nothing without a picture.
inline void DrawBanner(Painter& p, const gfx::RectF& r, float radius, float alpha)
{
    if (!Picture()) return;
    const float w = static_cast<float>(Picture()->GetWidth()), h = static_cast<float>(Picture()->GetHeight());
    const float stripH = std::min(h, w * r.Height / r.Width);
    p.ImageRound(Picture().get(), r, radius, gfx::RectF(0.0f, (h - stripH) * 0.5f, w, stripH), alpha);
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
        if (Picture()) p.ImageRound(Picture().get(), gfx::Rc(0.0f, 0.0f, static_cast<float>(px), static_cast<float>(px)), static_cast<float>(px) * 0.2f);
        else DrawMark(p, px / 2.0f, px / 2.0f, static_cast<float>(px) - 1.0f);
    }
    HICON icon = nullptr;
    return bmp.GetHICON(&icon) == Gdiplus::Ok ? icon : nullptr;
}

} // namespace logo
