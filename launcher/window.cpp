#include "app.hpp"
#include "logo.hpp"

#include <commctrl.h>
#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace app {
namespace {

// Windows 11 corner preference (DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWCP_ROUND = 2). Ignored on Windows 10.
constexpr DWORD kDwmCornerPreference = 33;
constexpr int kDwmRound = 2;
constexpr DWORD kDwmBorderColor = 34;
constexpr int kResizeBorder = 6;        // logical px at 100% DPI
constexpr int kMinW = 960, kMinH = 540; // logical px at 100% DPI, same 16:9 as the canvas
constexpr float kCaptionHeight = 84.0f; // canvas px of the draggable header

struct EditSpec { HWND* H; const RectF* Pill; float RightReserve; };

float DpiScale(HWND h)
{
    const UINT dpi = h ? GetDpiForWindow(h) : GetDpiForSystem();
    return dpi ? static_cast<float>(dpi) / 96.0f : 1.0f;
}

void UpdateCanvas()
{
    RECT rc{};
    GetClientRect(g.Hwnd, &rc);
    g.ClientW = std::max<int>(1, rc.right - rc.left);
    g.ClientH = std::max<int>(1, rc.bottom - rc.top);
    g.Scale = std::min(static_cast<float>(g.ClientW) / kW, static_cast<float>(g.ClientH) / kH);
    g.OffX = (static_cast<float>(g.ClientW) - kW * g.Scale) / 2.0f;
    g.OffY = (static_cast<float>(g.ClientH) - kH * g.Scale) / 2.0f;
}

float ToLogicalX(int px) { return (static_cast<float>(px) - g.OffX) / g.Scale; }
float ToLogicalY(int py) { return (static_cast<float>(py) - g.OffY) / g.Scale; }

void Paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, g.ClientW, g.ClientH);
    HGDIOBJ old = SelectObject(mem, bmp);
    {
        Gdiplus::Graphics gr(mem);
        Painter p(gr, g.Fonts.Family());
        gr.TranslateTransform(g.OffX, g.OffY);
        gr.ScaleTransform(g.Scale, g.Scale);
        PaintScene(p);
    }
    BitBlt(hdc, 0, 0, g.ClientW, g.ClientH, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK EditSubclass(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR)
{
    if (msg == WM_CHAR && wp == VK_RETURN) return 0; // suppress the beep
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        PostMessageW(GetParent(h), WM_EDIT_ENTER, static_cast<WPARAM>(id), 0);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, EditSubclass, id);
    return DefSubclassProc(h, msg, wp, lp);
}

HWND MakeEdit(HWND parent, int id, DWORD style, const wchar_t* cue)
{
    HWND h = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | style, 0, 0, 10, 10, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(h, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue));
    SendMessageW(h, EM_SETLIMITTEXT, 120, 0);
    SetWindowSubclass(h, EditSubclass, static_cast<UINT_PTR>(id), 0);
    return h;
}

// Aspect-locked live resize, so dragging a border never leaves bars around the canvas.
void LockAspect(WPARAM edge, RECT* r)
{
    const float aspect = static_cast<float>(kW) / static_cast<float>(kH);
    const int w = r->right - r->left, h = r->bottom - r->top;
    switch (edge) {
    case WMSZ_LEFT:
    case WMSZ_RIGHT: r->bottom = r->top + static_cast<int>(static_cast<float>(w) / aspect); break;
    case WMSZ_TOP:
    case WMSZ_BOTTOM: r->right = r->left + static_cast<int>(static_cast<float>(h) * aspect); break;
    case WMSZ_TOPLEFT:
    case WMSZ_TOPRIGHT: r->top = r->bottom - static_cast<int>(static_cast<float>(w) / aspect); break;
    default: r->bottom = r->top + static_cast<int>(static_cast<float>(w) / aspect); break; // bottom corners
    }
}

LRESULT HitTest(HWND hwnd, LPARAM lp)
{
    const POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    if (!IsZoomed(hwnd)) {
        RECT wr{};
        GetWindowRect(hwnd, &wr);
        const int b = static_cast<int>(static_cast<float>(kResizeBorder) * DpiScale(hwnd));
        const bool l = pt.x < wr.left + b, r = pt.x >= wr.right - b, t = pt.y < wr.top + b, bt = pt.y >= wr.bottom - b;
        if (t && l) return HTTOPLEFT;
        if (t && r) return HTTOPRIGHT;
        if (bt && l) return HTBOTTOMLEFT;
        if (bt && r) return HTBOTTOMRIGHT;
        if (l) return HTLEFT;
        if (r) return HTRIGHT;
        if (t) return HTTOP;
        if (bt) return HTBOTTOM;
    }
    POINT c = pt;
    ScreenToClient(hwnd, &c);
    const float lx = ToLogicalX(c.x), ly = ToLogicalY(c.y);
    if (ly < kCaptionHeight && !HitAt(lx, ly)) return HTCAPTION; // empty header = drag area, double-click maximizes
    return HTCLIENT;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    static bool s_moving = false;
    switch (msg) {
    case WM_CREATE: {
        g.Hwnd = hwnd;
        g.FieldBrush = CreateSolidBrush(kFieldRef);
        g.EditAddr = MakeEdit(hwnd, kIdAddr, 0, L"Enter an address [IP:Port]");
        g.EditSearch = MakeEdit(hwnd, kIdSearch, 0, L"Search server...");
        g.EditNick = MakeEdit(hwnd, kIdNick, 0, L"Nickname");
        g.EditPass = MakeEdit(hwnd, kIdPass, ES_PASSWORD, L"Password (if required)");
        SetWindowTextW(g.EditNick, ReadIni(L"nick", L"").c_str());

        // Borderless but still a normal top-level window: taskbar button, Aero Snap, Windows 11 rounded corners.
        const int corner = kDwmRound;
        DwmSetWindowAttribute(hwnd, kDwmCornerPreference, &corner, sizeof(corner));
        const COLORREF border = 0xFFFFFFFEu; // DWMWA_COLOR_NONE: hide the 1px DWM border (no white edge)
        DwmSetWindowAttribute(hwnd, kDwmBorderColor, &border, sizeof(border));

        g.IconBig = logo::MakeIcon(32, g.Fonts.Family());
        g.IconSmall = logo::MakeIcon(16, g.Fonts.Family());
        if (g.IconBig) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g.IconBig));
        if (g.IconSmall) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(g.IconSmall));

        UpdateCanvas();
        LayoutEdits();
        SetTimer(hwnd, kRefreshTimer, 30000, nullptr);
        if (logo::BannerFrameCount() > 1 || logo::LogoFrameCount() > 1) SetTimer(hwnd, 99, 100, nullptr);
        RefreshAll();
        return 0;
    }
    case WM_NCCALCSIZE:
        if (wp) return 0; // the whole window is client area
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_NCPAINT:
        return 0;
    case WM_NCHITTEST:
        return HitTest(hwnd, lp);
    case WM_NCLBUTTONDBLCLK:
        if (wp == HTCAPTION) {
            ToggleMaximize();
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        MONITORINFO mi{ sizeof(mi) };
        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            mmi->ptMaxPosition = { mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top }; // stay above the taskbar
            mmi->ptMaxSize = { mi.rcWork.right - mi.rcWork.left, mi.rcWork.bottom - mi.rcWork.top };
        }
        const float s = DpiScale(hwnd);
        mmi->ptMinTrackSize = { static_cast<LONG>(static_cast<float>(kMinW) * s), static_cast<LONG>(static_cast<float>(kMinH) * s) };
        return 0;
    }
    case WM_SIZING:
        LockAspect(wp, reinterpret_cast<RECT*>(lp));
        return TRUE;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED && g.Hwnd) {
            UpdateCanvas();
            LayoutEdits();
            Redraw();
        }
        return 0;
    case WM_DPICHANGED: {
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        SetTextColor(reinterpret_cast<HDC>(wp), kTextRef);
        SetBkColor(reinterpret_cast<HDC>(wp), kFieldRef);
        return reinterpret_cast<LRESULT>(g.FieldBrush);
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE) Redraw();
        return 0;
    case WM_EDIT_ENTER:
        if (wp == kIdAddr) OnAction(ActAddrGo, 0);
        else if (wp == kIdPass) OnAction(ActConnect, 0);
        return 0;
    case WM_ENTERSIZEMOVE:
        s_moving = true;
        return 0;
    case WM_EXITSIZEMOVE:
        s_moving = false;
        return 0;
    case WM_TIMER:
        if (wp == kRefreshTimer && !IsIconic(hwnd)) RefreshAll();
        else if (wp == 99 && !s_moving && !IsIconic(hwnd) && logo::AdvanceBannerFrame()) InvalidateRect(hwnd, nullptr, FALSE);
        else if (wp == kToastTimer) {
            KillTimer(hwnd, kToastTimer);
            Redraw();
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        Paint(hwnd);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && g.HoverAct != ActNone) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_MOUSEMOVE: {
        const Region* r = HitAt(ToLogicalX(GET_X_LPARAM(lp)), ToLogicalY(GET_Y_LPARAM(lp)));
        const int a = r ? r->Action : 0, pa = r ? r->Param : 0;
        if (a != g.HoverAct || pa != g.HoverParam) {
            g.HoverAct = a;
            g.HoverParam = pa;
            Redraw();
            TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&t);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        g.HoverAct = 0;
        g.HoverParam = 0;
        Redraw();
        return 0;
    case WM_MOUSEWHEEL:
        if (g.Cur == Page::Servers) {
            g.Scroll -= static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / 120.0f * 80.0f;
            Redraw();
        } else if (g.Cur == Page::Settings) {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            const float lx = ToLogicalX(pt.x), ly = ToLogicalY(pt.y);
            if (ly >= 466.0f) {
                const int step = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
                if (lx < 676.0f) g.MoonScroll = std::clamp(g.MoonScroll + step, 0, std::max(0, static_cast<int>(g.Inv.MoonFiles.size()) - 5));
                else g.ModScroll = std::clamp(g.ModScroll + step, 0, std::max(0, static_cast<int>(g.Inv.ModFiles.size()) - 5));
                Redraw();
            }
        }
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        return 0;
    case WM_LBUTTONUP: {
        const Region* r = HitAt(ToLogicalX(GET_X_LPARAM(lp)), ToLogicalY(GET_Y_LPARAM(lp)));
        if (r) {
            const int a = r->Action, pa = r->Param; // copy: OnAction may repaint and rebuild the regions
            OnAction(a, pa);
        }
        return 0;
    }
    case WM_LAUNCH_DONE: {
        std::unique_ptr<std::string> result(reinterpret_cast<std::string*>(lp));
        g.Launching = false;
        if (!result->empty()) SetStatus(std::wstring(result->begin(), result->end()), true);
        return 0;
    }
    case WM_QUERY_DONE: {
        std::unique_ptr<QueryMsg> m(reinterpret_cast<QueryMsg*>(lp));
        ApplyQuery(*m);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, kRefreshTimer);
        KillTimer(hwnd, 99);
        SaveSettings();
        SaveServers();
        if (g.EditFont) DeleteObject(g.EditFont);
        if (g.FieldBrush) DeleteObject(g.FieldBrush);
        if (g.IconBig) DestroyIcon(g.IconBig);
        if (g.IconSmall) DestroyIcon(g.IconSmall);
        g.Hwnd = nullptr;
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace

void ToggleMaximize()
{
    if (g.Hwnd) ShowWindow(g.Hwnd, IsZoomed(g.Hwnd) ? SW_RESTORE : SW_MAXIMIZE);
}

// Moves and scales the four edit controls to sit inside their painted pills.
void LayoutEdits()
{
    if (!g.Hwnd) return;
    const EditSpec specs[] = { { &g.EditAddr, &kAddrPill, 56.0f }, { &g.EditSearch, &kSearchPill, 46.0f },
                               { &g.EditNick, &kNickPill, 16.0f }, { &g.EditPass, &kPassPill, 16.0f } };
    HFONT font = CreateFontW(-static_cast<int>(std::lround(13.0f * g.Scale)), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, g.Fonts.Name().c_str());
    for (const auto& s : specs) {
        if (!*s.H) continue;
        const float h = 18.0f;
        const float x = g.OffX + (s.Pill->X + 16.0f) * g.Scale;
        const float y = g.OffY + (s.Pill->Y + (s.Pill->Height - h) / 2.0f) * g.Scale;
        const float w = (s.Pill->Width - 16.0f - s.RightReserve) * g.Scale;
        SetWindowPos(*s.H, nullptr, static_cast<int>(x), static_cast<int>(y), static_cast<int>(w), static_cast<int>(std::lround(h * g.Scale)),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(*s.H, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
    if (g.EditFont) DeleteObject(g.EditFont); // safe now: no control references it any more
    g.EditFont = font;
}

HWND CreateMainWindow(HINSTANCE inst)
{
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"SampCustomLauncher";
    if (!RegisterClassExW(&wc)) return nullptr;

    // The canvas at the system DPI, shrunk (aspect kept) so it always fits the work area.
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const float availW = static_cast<float>(work.right - work.left) * 0.94f, availH = static_cast<float>(work.bottom - work.top) * 0.94f;
    const float s = std::min({ DpiScale(nullptr), availW / kW, availH / kH });
    const int w = static_cast<int>(kW * s), h = static_cast<int>(kH * s);
    const int x = work.left + ((work.right - work.left) - w) / 2, y = work.top + ((work.bottom - work.top) - h) / 2;

    // No WS_CAPTION: Windows then has no title bar to draw. WS_THICKFRAME keeps edge resizing and snapping, and
    // WM_NCCALCSIZE gives the whole window to the client area.
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, kWindowTitle,
                                WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN,
                                x, y, w, h, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return nullptr;
    // Make Windows recompute the non-client area now that the window procedure and DWM settings are in place.
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT win{}, cli{};
    GetWindowRect(hwnd, &win);
    GetClientRect(hwnd, &cli);
    const int dx = (win.right - win.left) - (cli.right - cli.left), dy = (win.bottom - win.top) - (cli.bottom - cli.top);
    if (dx != 0 || dy != 0) // should never happen; if it does, launcher.log says by how much
        AppendLog(L"window: non-client area still present, window minus client = " + std::to_wstring(dx) + L"x" + std::to_wstring(dy));
    return hwnd;
}

} // namespace app
