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

inline std::unique_ptr<Gdiplus::Bitmap>& BannerPicture()
{
    static std::unique_ptr<Gdiplus::Bitmap> bmp;
    return bmp;
}

inline IStream*& LogoStream()
{
    static IStream* stream = nullptr;
    return stream;
}

inline UINT& LogoFrameCount()
{
    static UINT count = 1;
    return count;
}

inline UINT& LogoFrameIndex()
{
    static UINT idx = 0;
    return idx;
}

inline IStream*& BannerStream()
{
    static IStream* stream = nullptr;
    return stream;
}

inline UINT& BannerFrameCount()
{
    static UINT count = 1;
    return count;
}

inline UINT& BannerFrameIndex()
{
    static UINT idx = 0;
    return idx;
}

namespace detail {
inline std::unique_ptr<Gdiplus::Bitmap> LoadPngResource(HINSTANCE inst, const wchar_t* name)
{
    HRSRC res = FindResourceW(inst, name, RT_RCDATA);
    if (!res) return nullptr;
    HGLOBAL mem = LoadResource(inst, res);
    const void* data = mem ? LockResource(mem) : nullptr;
    const DWORD size = SizeofResource(inst, res);
    if (!data || !size) return nullptr;
    IStream* stream = SHCreateMemStream(static_cast<const BYTE*>(data), size);
    if (!stream) return nullptr;
    std::unique_ptr<Gdiplus::Bitmap> decoded(Gdiplus::Bitmap::FromStream(stream));
    std::unique_ptr<Gdiplus::Bitmap> result;
    if (decoded && decoded->GetLastStatus() == Gdiplus::Ok) {
        // A bitmap decoded from a stream needs that stream for its whole life; a copy does not.
        std::unique_ptr<Gdiplus::Bitmap> copy(decoded->Clone(0, 0, static_cast<INT>(decoded->GetWidth()), static_cast<INT>(decoded->GetHeight()),
                                                              PixelFormat32bppARGB));
        if (copy && copy->GetLastStatus() == Gdiplus::Ok) result = std::move(copy);
    }
    decoded.reset();
    stream->Release();
    return result;
}

inline void LoadGifResource(HINSTANCE inst, const wchar_t* name, std::unique_ptr<Gdiplus::Bitmap>& outBmp,
                            IStream*& outStream, UINT& outFrames, UINT& outIdx)
{
    HRSRC res = FindResourceW(inst, name, RT_RCDATA);
    if (!res) return;
    HGLOBAL mem = LoadResource(inst, res);
    const void* data = mem ? LockResource(mem) : nullptr;
    const DWORD size = SizeofResource(inst, res);
    if (!data || !size) return;
    IStream* stream = SHCreateMemStream(static_cast<const BYTE*>(data), size);
    if (!stream) return;
    std::unique_ptr<Gdiplus::Bitmap> bmp(Gdiplus::Bitmap::FromStream(stream));
    if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
        UINT dims = bmp->GetFrameDimensionsCount();
        outFrames = 1;
        if (dims > 0) {
            std::vector<GUID> ids(dims);
            bmp->GetFrameDimensionsList(ids.data(), dims);
            UINT frames = bmp->GetFrameCount(&ids[0]);
            if (frames > 0) outFrames = frames;
        }
        outIdx = 0;
        outBmp = std::move(bmp);
        outStream = stream; // must outlive outBmp
    } else {
        stream->Release();
    }
}
} // namespace detail

// Call after GdiplusStartup. False if the logo resource is absent or does not decode (the fallback mark is used then).
inline bool Load(HINSTANCE inst)
{
    detail::LoadGifResource(inst, L"LOGO_GIF", Picture(), LogoStream(), LogoFrameCount(), LogoFrameIndex());
    if (!Picture()) Picture() = detail::LoadPngResource(inst, L"LOGO_PNG");
    detail::LoadGifResource(inst, L"BANNER_GIF", BannerPicture(), BannerStream(), BannerFrameCount(), BannerFrameIndex());
    return Picture() != nullptr;
}

// Must run before GdiplusShutdown.
inline void Unload()
{
    Picture().reset();
    if (LogoStream()) {
        LogoStream()->Release();
        LogoStream() = nullptr;
    }
    BannerPicture().reset();
    if (BannerStream()) {
        BannerStream()->Release();
        BannerStream() = nullptr;
    }
}

inline bool AdvanceBannerFrame()
{
    bool changed = false;
    if (BannerPicture() && BannerFrameCount() > 1) {
        BannerFrameIndex() = (BannerFrameIndex() + 1) % BannerFrameCount();
        BannerPicture()->SelectActiveFrame(&Gdiplus::FrameDimensionTime, BannerFrameIndex());
        changed = true;
    }
    if (Picture() && LogoFrameCount() > 1) {
        LogoFrameIndex() = (LogoFrameIndex() + 1) % LogoFrameCount();
        Picture()->SelectActiveFrame(&Gdiplus::FrameDimensionTime, LogoFrameIndex());
        changed = true;
    }
    return changed;
}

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

// A wide strip cut out of the middle of the banner picture (or logo picture if no banner is set), faded by `alpha`.
inline void DrawBanner(Painter& p, const gfx::RectF& r, float radius, float alpha)
{
    Gdiplus::Bitmap* bmp = BannerPicture() ? BannerPicture().get() : Picture().get();
    if (!bmp) return;
    const float w = static_cast<float>(bmp->GetWidth()), h = static_cast<float>(bmp->GetHeight());
    const float stripH = std::min(h, w * r.Height / r.Width);
    p.ImageRound(bmp, r, radius, gfx::RectF(0.0f, (h - stripH) * 0.5f, w, stripH), alpha);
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
