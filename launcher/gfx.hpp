#pragma once
#include <windows.h>
#include <objidl.h>

#include <algorithm>
using std::max; // GDI+ headers use unqualified min/max, which NOMINMAX removes
using std::min;
#include <gdiplus.h>

#include <array>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <memory>
#include <string>

namespace gfx {

using Gdiplus::Color;
using Gdiplus::PointF;
using Gdiplus::RectF;

inline Color Rgb(int r, int g, int b, int a = 255)
{
    return Color(static_cast<BYTE>(a), static_cast<BYTE>(r), static_cast<BYTE>(g), static_cast<BYTE>(b));
}
inline RectF Rc(float x, float y, float w, float h) { return RectF(x, y, w, h); }

inline void RoundPath(Gdiplus::GraphicsPath& p, const RectF& r, float rad)
{
    const float d = std::min({ rad * 2.0f, r.Width, r.Height });
    if (d <= 0.5f) {
        p.AddRectangle(r);
        return;
    }
    p.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    p.CloseFigure();
}

// Pen with round caps and joins, usable by pointer (Gdiplus::Pen itself is not copyable).
struct Stroke {
    Gdiplus::Pen pen;
    Stroke(const Color& c, float w) : pen(c, w)
    {
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
    }
};

// Picks the UI font once at start-up. Order: the name from launcher.ini ("font="), then the embedded HUD_FONT
// resource (assets/hud.ttf), then Segoe UI Variable Text (Windows 11), then Segoe UI (Windows 10). *.ttf / *.otf
// files in the fonts folder next to the launcher are also loaded privately.
class FontSet {
public:
    void Init(const std::wstring& preferred, const std::filesystem::path& fontsDir)
    {
        auto ensurePfc = [&]() {
            if (!m_pfc) m_pfc = std::make_unique<Gdiplus::PrivateFontCollection>();
        };

        std::error_code ec;
        if (!fontsDir.empty() && std::filesystem::is_directory(fontsDir, ec)) {
            ensurePfc();
            for (std::filesystem::directory_iterator it(fontsDir, ec), end; !ec && it != end; it.increment(ec)) {
                std::wstring ext = it->path().extension().wstring();
                for (auto& c : ext) c = static_cast<wchar_t>(::towlower(c));
                if (ext != L".ttf" && ext != L".otf") continue;
                m_pfc->AddFontFile(it->path().c_str());
                AddFontResourceExW(it->path().c_str(), FR_PRIVATE, nullptr); // so plain GDI edit controls can use it too
            }
        }

        // Load embedded HUD_FONT (assets/hud.ttf) from resources.
        if (HRSRC res = FindResourceW(GetModuleHandleW(nullptr), L"HUD_FONT", RT_RCDATA)) {
            if (HGLOBAL mem = LoadResource(GetModuleHandleW(nullptr), res)) {
                const void* data = LockResource(mem);
                const DWORD size = SizeofResource(GetModuleHandleW(nullptr), res);
                if (data && size) {
                    ensurePfc();
                    m_pfc->AddMemoryFont(data, static_cast<INT>(size));
                    DWORD nFonts = 0;
                    m_memFont = AddFontMemResourceEx(const_cast<void*>(data), size, nullptr, &nFonts);
                }
            }
        }

        if (m_pfc && m_pfc->GetFamilyCount() == 0) m_pfc.reset();

        if (!preferred.empty()) {
            if (m_pfc) {
                auto f = std::make_unique<Gdiplus::FontFamily>(preferred.c_str(), m_pfc.get());
                if (f->IsAvailable()) { m_family = std::move(f); m_name = preferred; return; }
            }
            auto f = std::make_unique<Gdiplus::FontFamily>(preferred.c_str());
            if (f->IsAvailable()) { m_family = std::move(f); m_name = preferred; return; }
        }

        if (m_pfc && m_pfc->GetFamilyCount() > 0) {
            INT count = m_pfc->GetFamilyCount();
            std::vector<Gdiplus::FontFamily> families(static_cast<size_t>(count));
            INT found = 0;
            if (m_pfc->GetFamilies(count, families.data(), &found) == Gdiplus::Ok && found > 0) {
                wchar_t nameBuf[LF_FACESIZE] = {};
                if (families[0].IsAvailable() && families[0].GetFamilyName(nameBuf) == Gdiplus::Ok) {
                    m_family.reset(families[0].Clone());
                    m_name = nameBuf;
                    return;
                }
            }
        }

        const std::wstring candidates[] = { L"Segoe UI Variable Text", L"Segoe UI" };
        for (const auto& name : candidates) {
            auto f = std::make_unique<Gdiplus::FontFamily>(name.c_str());
            if (f->IsAvailable()) { m_family = std::move(f); m_name = name; return; }
        }
        m_family.reset(Gdiplus::FontFamily::GenericSansSerif()->Clone());
        m_name = L"Segoe UI";
    }
    // Must run before GdiplusShutdown: GDI+ objects may not be destroyed after it.
    void Reset()
    {
        m_family.reset();
        m_pfc.reset();
        if (m_memFont) { RemoveFontMemResourceEx(m_memFont); m_memFont = nullptr; }
    }
    const Gdiplus::FontFamily& Family() const { return *m_family; }
    const std::wstring& Name() const { return m_name; } // for GDI controls
private:
    std::unique_ptr<Gdiplus::PrivateFontCollection> m_pfc; // must outlive the families made from it
    std::unique_ptr<Gdiplus::FontFamily> m_family;
    HANDLE m_memFont = nullptr;
    std::wstring m_name = L"Segoe UI";
};

class Painter {
public:
    Painter(Gdiplus::Graphics& g, const Gdiplus::FontFamily& family) : m_g(g), m_ff(family)
    {
        m_g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        m_g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit); // the back buffer is opaque, so ClearType is safe
        m_g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    }
    Gdiplus::Graphics& G() { return m_g; }

    // ---- shapes ----
    void RoundFill(const RectF& r, float rad, const Color& c)
    {
        Gdiplus::SolidBrush b(c);
        Gdiplus::GraphicsPath p;
        RoundPath(p, r, rad);
        m_g.FillPath(&b, &p);
    }
    void RoundStroke(const RectF& r, float rad, const Color& c, float w = 1.0f)
    {
        Gdiplus::Pen pen(c, w);
        Gdiplus::GraphicsPath p;
        RoundPath(p, r, rad);
        m_g.DrawPath(&pen, &p);
    }
    void RoundGradient(const RectF& r, float rad, const Color& a, const Color& b, float angle)
    {
        Gdiplus::LinearGradientBrush br(r, a, b, angle, FALSE);
        Gdiplus::GraphicsPath p;
        RoundPath(p, r, rad);
        m_g.FillPath(&br, &p);
    }
    // Image scaled into r with rounded corners; `src` (pixels) crops the source when it has a size. alpha 0..255.
    void ImageRound(Gdiplus::Image* img, const RectF& r, float rad, const RectF& src = RectF(), float alpha = 255.0f)
    {
        if (!img) return;
        Gdiplus::GraphicsPath p;
        RoundPath(p, r, rad);
        const auto savedMode = m_g.GetInterpolationMode();
        m_g.SetClip(&p, Gdiplus::CombineModeReplace);
        m_g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        Gdiplus::ColorMatrix cm = { 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, alpha / 255.0f, 0, 0, 0, 0, 0, 1 };
        Gdiplus::ImageAttributes attr;
        attr.SetColorMatrix(&cm, Gdiplus::ColorMatrixFlagsDefault, Gdiplus::ColorAdjustTypeBitmap);
        attr.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        const float sx = src.Width > 0 ? src.X : 0.0f, sy = src.Width > 0 ? src.Y : 0.0f;
        const float sw = src.Width > 0 ? src.Width : static_cast<float>(img->GetWidth());
        const float sh = src.Width > 0 ? src.Height : static_cast<float>(img->GetHeight());
        m_g.DrawImage(img, r, sx, sy, sw, sh, Gdiplus::UnitPixel, &attr);
        m_g.SetInterpolationMode(savedMode);
        m_g.ResetClip();
    }
    void Circle(float cx, float cy, float rad, const Color& c)
    {
        Gdiplus::SolidBrush b(c);
        m_g.FillEllipse(&b, cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
    }
    void CircleStroke(float cx, float cy, float rad, const Color& c, float w = 1.0f)
    {
        Gdiplus::Pen pen(c, w);
        m_g.DrawEllipse(&pen, cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
    }
    void Glow(float cx, float cy, float rx, float ry, const Color& center)
    {
        Gdiplus::GraphicsPath path;
        path.AddEllipse(cx - rx, cy - ry, rx * 2.0f, ry * 2.0f);
        Gdiplus::PathGradientBrush br(&path);
        br.SetCenterColor(center);
        Color edge(0, center.GetR(), center.GetG(), center.GetB());
        INT n = 1;
        br.SetSurroundColors(&edge, &n);
        m_g.FillPath(&br, &path);
    }

    // ---- text (top-left anchored; size in pixels) ----
    void Text(const std::wstring& s, float x, float y, float size, const Color& c, bool bold = false)
    {
        Gdiplus::Font font(&m_ff, size, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
        Gdiplus::SolidBrush b(c);
        m_g.DrawString(s.c_str(), static_cast<INT>(s.size()), &font, PointF(x, y), &fmt, &b);
    }
    void TextIn(const std::wstring& s, const RectF& box, float size, const Color& c, bool bold,
                Gdiplus::StringAlignment h, Gdiplus::StringAlignment v = Gdiplus::StringAlignmentCenter)
    {
        Gdiplus::Font font(&m_ff, size, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        fmt.SetAlignment(h);
        fmt.SetLineAlignment(v);
        fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        Gdiplus::SolidBrush b(c);
        m_g.DrawString(s.c_str(), static_cast<INT>(s.size()), &font, box, &fmt, &b);
    }
    float Measure(const std::wstring& s, float size, bool bold = false)
    {
        Gdiplus::Font font(&m_ff, size, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
        RectF bounds;
        m_g.MeasureString(s.c_str(), static_cast<INT>(s.size()), &font, PointF(0.0f, 0.0f), &fmt, &bounds);
        return bounds.Width;
    }
    void GradientText(const std::wstring& s, float x, float y, float size, const Color& a, const Color& b)
    {
        const float w = std::max(Measure(s, size, true), 1.0f);
        Gdiplus::Font font(&m_ff, size, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
        Gdiplus::LinearGradientBrush br(RectF(x, y, w, size * 1.3f), a, b, Gdiplus::LinearGradientModeHorizontal);
        m_g.DrawString(s.c_str(), static_cast<INT>(s.size()), &font, PointF(x, y), &fmt, &br);
    }

    // ---- icons: centered at (cx, cy), s = overall size in pixels ----
    void IconHome(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.7f);
        const PointF roof[3] = { PointF(cx - 0.5f * s, cy - 0.02f * s), PointF(cx, cy - 0.5f * s), PointF(cx + 0.5f * s, cy - 0.02f * s) };
        m_g.DrawLines(&k.pen, roof, 3);
        const PointF body[4] = { PointF(cx - 0.36f * s, cy - 0.1f * s), PointF(cx - 0.36f * s, cy + 0.46f * s),
                                 PointF(cx + 0.36f * s, cy + 0.46f * s), PointF(cx + 0.36f * s, cy - 0.1f * s) };
        m_g.DrawLines(&k.pen, body, 4);
    }
    void IconList(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.6f);
        for (int i = 0; i < 3; ++i)
            m_g.DrawRectangle(&k.pen, cx - 0.5f * s, cy - 0.5f * s + i * 0.38f * s, s, 0.24f * s);
    }
    void IconHeart(float cx, float cy, float s, const Color& c, bool filled)
    {
        Gdiplus::GraphicsPath p;
        p.AddArc(-1.0f, -0.8f, 1.0f, 1.0f, 135.0f, 225.0f);
        p.AddArc(0.0f, -0.8f, 1.0f, 1.0f, 180.0f, 225.0f);
        p.AddLine(0.85f, 0.05f, 0.0f, 0.95f);
        p.AddLine(0.0f, 0.95f, -0.85f, 0.05f);
        p.CloseFigure();
        const float k = s * 0.5f;
        Gdiplus::Matrix m(k, 0.0f, 0.0f, k, cx, cy - 0.05f * s);
        p.Transform(&m);
        if (filled) {
            Gdiplus::SolidBrush b(c);
            m_g.FillPath(&b, &p);
        } else {
            Stroke st(c, 1.6f);
            m_g.DrawPath(&st.pen, &p);
        }
    }
    void IconClose(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.8f);
        const float d = 0.34f * s;
        m_g.DrawLine(&k.pen, cx - d, cy - d, cx + d, cy + d);
        m_g.DrawLine(&k.pen, cx - d, cy + d, cx + d, cy - d);
    }
    void IconMinimize(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.8f);
        m_g.DrawLine(&k.pen, cx - 0.34f * s, cy + 0.18f * s, cx + 0.34f * s, cy + 0.18f * s);
    }
    void IconMaximize(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.5f);
        const float d = 0.3f * s;
        m_g.DrawRectangle(&k.pen, cx - d, cy - d, d * 2.0f, d * 2.0f);
    }
    void IconRestore(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.5f);
        const float d = 0.26f * s, o = 0.12f * s;
        m_g.DrawRectangle(&k.pen, cx - d - o, cy - d + o, d * 2.0f, d * 2.0f);
        m_g.DrawLines(&k.pen, std::array<PointF, 3>{ PointF(cx - d + o, cy - d + o - 0.0f), PointF(cx - d + o, cy - d - o), PointF(cx + d + o, cy - d - o) }.data(), 3);
        m_g.DrawLines(&k.pen, std::array<PointF, 3>{ PointF(cx + d + o, cy - d - o), PointF(cx + d + o, cy + d - o), PointF(cx + d - o, cy + d - o) }.data(), 3);
    }
    void IconBack(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.8f);
        m_g.DrawLine(&k.pen, cx + 0.4f * s, cy, cx - 0.4f * s, cy);
        m_g.DrawLine(&k.pen, cx - 0.4f * s, cy, cx - 0.1f * s, cy - 0.3f * s);
        m_g.DrawLine(&k.pen, cx - 0.4f * s, cy, cx - 0.1f * s, cy + 0.3f * s);
    }
    void IconPlay(float cx, float cy, float s, const Color& c)
    {
        Gdiplus::SolidBrush b(c);
        const PointF t[3] = { PointF(cx - 0.28f * s, cy - 0.4f * s), PointF(cx - 0.28f * s, cy + 0.4f * s), PointF(cx + 0.42f * s, cy) };
        m_g.FillPolygon(&b, t, 3);
    }
    void IconGear(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.6f);
        const float r = 0.3f * s;
        m_g.DrawEllipse(&k.pen, cx - r, cy - r, r * 2.0f, r * 2.0f);
        const float r2 = 0.13f * s;
        m_g.DrawEllipse(&k.pen, cx - r2, cy - r2, r2 * 2.0f, r2 * 2.0f);
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * 0.785398f;
            m_g.DrawLine(&k.pen, cx + std::cos(a) * 0.3f * s, cy + std::sin(a) * 0.3f * s,
                         cx + std::cos(a) * 0.48f * s, cy + std::sin(a) * 0.48f * s);
        }
    }
    void IconRefresh(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.7f);
        const float r = 0.36f * s;
        m_g.DrawArc(&k.pen, cx - r, cy - r, r * 2.0f, r * 2.0f, 50.0f, 270.0f);
        const float a = 50.0f * 0.0174533f;
        const float px = cx + std::cos(a) * r, py = cy + std::sin(a) * r;
        Gdiplus::SolidBrush b(c);
        const PointF t[3] = { PointF(px + 0.02f * s, py - 0.24f * s), PointF(px + 0.24f * s, py + 0.04f * s), PointF(px - 0.16f * s, py + 0.06f * s) };
        m_g.FillPolygon(&b, t, 3);
    }
    void IconSearch(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.7f);
        const float r = 0.28f * s;
        m_g.DrawEllipse(&k.pen, cx - 0.1f * s - r, cy - 0.1f * s - r, r * 2.0f, r * 2.0f);
        m_g.DrawLine(&k.pen, cx + 0.12f * s, cy + 0.12f * s, cx + 0.4f * s, cy + 0.4f * s);
    }
    void IconFilter(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.6f);
        const PointF t[6] = { PointF(cx - 0.42f * s, cy - 0.36f * s), PointF(cx + 0.42f * s, cy - 0.36f * s), PointF(cx + 0.08f * s, cy + 0.02f * s),
                              PointF(cx + 0.08f * s, cy + 0.4f * s), PointF(cx - 0.08f * s, cy + 0.3f * s), PointF(cx - 0.08f * s, cy + 0.02f * s) };
        m_g.DrawPolygon(&k.pen, t, 6);
    }
    void IconUsers(float cx, float cy, float s, const Color& c)
    {
        Gdiplus::SolidBrush b(c);
        m_g.FillEllipse(&b, cx - 0.2f * s, cy - 0.42f * s, 0.4f * s, 0.4f * s);
        Stroke k(c, 1.8f);
        m_g.DrawArc(&k.pen, cx - 0.38f * s, cy + 0.02f * s, 0.76f * s, 0.7f * s, 180.0f, 180.0f);
    }
    void IconTrash(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.6f);
        m_g.DrawLine(&k.pen, cx - 0.42f * s, cy - 0.24f * s, cx + 0.42f * s, cy - 0.24f * s);
        const PointF lid[4] = { PointF(cx - 0.14f * s, cy - 0.24f * s), PointF(cx - 0.14f * s, cy - 0.42f * s),
                                PointF(cx + 0.14f * s, cy - 0.42f * s), PointF(cx + 0.14f * s, cy - 0.24f * s) };
        m_g.DrawLines(&k.pen, lid, 4);
        const PointF body[4] = { PointF(cx - 0.3f * s, cy - 0.24f * s), PointF(cx - 0.24f * s, cy + 0.42f * s),
                                 PointF(cx + 0.24f * s, cy + 0.42f * s), PointF(cx + 0.3f * s, cy - 0.24f * s) };
        m_g.DrawLines(&k.pen, body, 4);
    }
    void IconLock(float cx, float cy, float s, const Color& c)
    {
        Stroke k(c, 1.5f);
        m_g.DrawArc(&k.pen, cx - 0.2f * s, cy - 0.5f * s, 0.4f * s, 0.56f * s, 180.0f, 180.0f);
        RoundFill(Rc(cx - 0.3f * s, cy - 0.06f * s, 0.6f * s, 0.46f * s), 2.0f, c);
    }

private:
    Gdiplus::Graphics& m_g;
    const Gdiplus::FontFamily& m_ff;
};

} // namespace gfx
