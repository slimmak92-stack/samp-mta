#pragma once
#include <windows.h>
#include <objidl.h>

#include <algorithm>
using std::max; // GDI+ headers use unqualified min/max, which NOMINMAX removes
using std::min;
#include <gdiplus.h>

#include <cmath>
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

class Painter {
public:
    explicit Painter(Gdiplus::Graphics& g) : m_g(g), m_ff(L"Segoe UI")
    {
        m_g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        m_g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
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
    Gdiplus::FontFamily m_ff;
};

} // namespace gfx
