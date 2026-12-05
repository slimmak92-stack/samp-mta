#include "app.hpp"
#include "logo.hpp"

#include <algorithm>
#include <cwctype>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace app {
namespace {

// ---------------------------------------------------------------- drawing helpers
float ChipWidth(Painter& p, const std::wstring& t) { return p.Measure(t, 11.0f) + 18.0f; }

void DrawChip(Painter& p, float x, float y, const std::wstring& t)
{
    const float w = ChipWidth(p, t);
    p.RoundFill(Rc(x, y, w, 20), 10, kChip);
    p.TextIn(t, Rc(x, y, w, 20), 11.0f, Rgb(210, 208, 220), false, Gdiplus::StringAlignmentCenter);
}

std::vector<std::wstring> TagsOf(const RuntimeServer& s)
{
    std::vector<std::wstring> t;
    if (s.Info) {
        if (!s.Info->Gamemode.empty()) t.push_back(Clip(Widen(s.Info->Gamemode), 22));
        if (!s.Info->Language.empty()) t.push_back(Clip(Widen(s.Info->Language), 16));
    }
    return t;
}

std::wstring PlayersText(const RuntimeServer& s)
{
    if (!s.Info) return L"\u2014";
    return std::to_wstring(s.Info->Players) + L"/" + std::to_wstring(s.Info->MaxPlayers);
}

void DrawPing(Painter& p, float x, float y, const RuntimeServer& s)
{
    int level = 0;
    if (s.Online && s.PingMs) {
        const auto ms = *s.PingMs; // thresholds are a UI choice, not game data
        level = ms <= 60 ? 4 : ms <= 120 ? 3 : ms <= 200 ? 2 : 1;
    }
    for (int i = 0; i < 4; ++i) {
        const float h = 4.0f + 3.0f * static_cast<float>(i);
        p.RoundFill(Rc(x + 5.0f * static_cast<float>(i), y + 13.0f - h, 3.0f, h), 1.0f, i < level ? kGreen : Rgb(255, 255, 255, 40));
    }
    const std::wstring t = (s.Online && s.PingMs) ? std::to_wstring(*s.PingMs) : L"\u2014";
    p.Text(t, x + 24.0f, y, 12.0f, kText);
}

void DrawTile(Painter& p, const RectF& r, const RuntimeServer& s)
{
    static const Gdiplus::ARGB pal[6][2] = {
        { 0xFF3DD6A3, 0xFF1A8F6B }, { 0xFFF4731F, 0xFFB5430A }, { 0xFF6C7BFF, 0xFF3A3FA8 },
        { 0xFFF48FB1, 0xFFA83F6B }, { 0xFF38B6FF, 0xFF1B6AA8 }, { 0xFFB26CFF, 0xFF5A2BA8 } };
    const std::size_t h = std::hash<std::string>{}(FormatAddress(s));
    const auto& c = pal[h % 6];
    p.RoundGradient(r, r.Width * 0.22f, Color(c[0]), Color(c[1]), 45.0f);
    wchar_t ch = L'#';
    for (wchar_t w : NameOf(s)) {
        if (std::iswalnum(w)) { ch = static_cast<wchar_t>(std::towupper(w)); break; }
    }
    p.TextIn(std::wstring(1, ch), r, r.Width * 0.46f, Rgb(255, 255, 255), true, Gdiplus::StringAlignmentCenter);
}

void DrawRoundButton(Painter& p, float cx, float cy, float r, int act, int param, bool active = false)
{
    const bool hot = Hot(act, param);
    p.Circle(cx, cy, r, active ? Rgb(255, 122, 26, 90) : (hot ? kGlassHot : kGlass));
    Reg(Rc(cx - r, cy - r, r * 2, r * 2), act, param);
}

void DrawConnectButton(Painter& p, const RectF& r, int act, int param)
{
    const bool hot = Hot(act, param);
    p.RoundGradient(r, r.Height / 2, hot ? Rgb(255, 150, 70) : kAccent, hot ? Rgb(255, 120, 150) : kAccent2, 0.0f);
    p.IconPlay(r.X + 24, r.Y + r.Height / 2, 11, kOnAccent);
    p.TextIn(L"Connect", Rc(r.X + 36, r.Y, r.Width - 40, r.Height), 13.0f, kOnAccent, true, Gdiplus::StringAlignmentNear);
    Reg(r, act, param);
}

void DrawPill(Painter& p, const RectF& r)
{
    p.RoundFill(r, r.Height / 2, kField);
    p.RoundStroke(r, r.Height / 2, Rgb(255, 255, 255, 22));
}

// ---------------------------------------------------------------- chrome
void PaintBackground(Painter& p)
{
    p.G().Clear(kBg);
    p.Glow(1120.0f, 700.0f, 620.0f, 320.0f, Rgb(255, 110, 40, 46));
    p.Glow(260.0f, 660.0f, 520.0f, 260.0f, Rgb(255, 80, 110, 22));
    p.Glow(300.0f, 20.0f, 640.0f, 170.0f, Rgb(90, 70, 160, 34));
}

void PaintSidebar(Painter& p)
{
    p.RoundFill(Rc(24, 28, 44, 260), 22, kGlass);
    p.RoundStroke(Rc(24, 28, 44, 260), 22, Rgb(255, 255, 255, 26));
    const bool homeA = g.Cur == Page::Home;
    const bool srvA = (g.Cur == Page::Servers && !g.FavsOnly) || g.Cur == Page::Detail;
    const bool favA = g.Cur == Page::Servers && g.FavsOnly;
    const bool setA = g.Cur == Page::Settings;

    DrawRoundButton(p, 46, 56, 16, ActNavHome, 0, homeA);
    p.IconHome(46, 56, 16, kText);
    DrawRoundButton(p, 46, 98, 16, ActNavServers, 0, srvA);
    p.IconList(46, 98, 15, kText);
    DrawRoundButton(p, 46, 140, 16, ActNavFavs, 0, favA);
    p.IconHeart(46, 140, 16, kText, true);
    DrawRoundButton(p, 46, 182, 16, ActSettings, 0, setA);
    p.IconGear(46, 182, 16, kText);
    DrawRoundButton(p, 46, 256, 16, ActClose, 0);
    p.IconClose(46, 256, 16, kText);

    // hover label
    const struct { float Y; int Act; const wchar_t* Label; } items[] = {
        { 56, ActNavHome, L"Home" }, { 98, ActNavServers, L"Servers" }, { 140, ActNavFavs, L"Favorites" },
        { 182, ActSettings, L"Settings" }, { 256, ActClose, L"Close" } };
    for (const auto& it : items) {
        if (!Hot(it.Act, 0)) continue;
        const float w = p.Measure(it.Label, 12.0f) + 26.0f;
        p.RoundFill(Rc(80, it.Y - 14, w, 28), 14, Rgb(32, 30, 46, 245));
        p.RoundStroke(Rc(80, it.Y - 14, w, 28), 14, Rgb(255, 255, 255, 30));
        p.TextIn(it.Label, Rc(80, it.Y - 14, w, 28), 12.0f, kText, false, Gdiplus::StringAlignmentCenter);
    }
}

void PaintTopBar(Painter& p)
{
    logo::DrawWordmark(p, 104.0f, kBarY, 28.0f);

    if (g.Cur == Page::Home) {
        float x = 250.0f;
        const std::pair<const wchar_t*, int> links[] = { { L"Home", ActNavHome }, { L"Servers", ActNavServers }, { L"Favorites", ActNavFavs } };
        for (const auto& l : links) {
            const float w = p.Measure(l.first, 14.0f, true);
            const bool active = l.second == ActNavHome;
            p.Text(l.first, x, kBarY - 9.0f, 14.0f, (active || Hot(l.second)) ? kText : kDim, true);
            Reg(Rc(x - 6, kBarY - 14, w + 12, 28), l.second);
            x += w + 36.0f;
        }
    } else {
        DrawRoundButton(p, 222, kBarY, 15, ActBack, 0);
        p.IconBack(222, kBarY, 14, kText);
        float x = 250.0f;
        const float homeW = p.Measure(L"Home", 13.0f);
        p.Text(L"Home", x, kBarY - 8.0f, 13.0f, Hot(ActNavHome) ? kText : kDim);
        Reg(Rc(x - 4, kBarY - 12, homeW + 8, 24), ActNavHome);
        x += homeW + 14.0f;
        std::wstring tail = g.Cur == Page::Servers ? (g.FavsOnly ? L"Favorites" : L"Servers")
                          : g.Cur == Page::Settings ? L"Settings"
                          : (ValidIdx(g.DetailIdx) ? Clip(NameOf(g.Servers[g.DetailIdx]), 60) : L"Server");
        p.Text(L"\u203A", x - 6.0f, kBarY - 9.0f, 14.0f, kDim);
        p.Text(tail, x + 8.0f, kBarY - 8.0f, 13.0f, kText, true);
    }

    // nickname chip (opens Settings)
    const std::wstring nick = NickText();
    const bool nickBad = !CheckNickname(nick).empty();
    const std::wstring chipText = nick.empty() ? std::wstring(L"Set nickname") : Clip(nick, 18);
    const float cw = 46.0f + p.Measure(chipText, 12.0f, true) + 10.0f;
    const RectF chip = Rc(1248.0f - cw, kBarY - 12.0f, cw, 32.0f);
    p.RoundFill(chip, 16, Hot(ActSettings, 1) ? kGlassHot : kGlass);
    p.RoundGradient(Rc(chip.X + 4, chip.Y + 4, 24, 24), 12, kAccent, kAccent2, 45.0f);
    p.TextIn(nick.empty() ? L"?" : std::wstring(1, static_cast<wchar_t>(std::towupper(nick[0]))),
             Rc(chip.X + 4, chip.Y + 4, 24, 24), 12.0f, kOnAccent, true, Gdiplus::StringAlignmentCenter);
    if (nickBad) p.Circle(chip.X + 26, chip.Y + 6.0f, 4.0f, kRed);
    p.Text(chipText, chip.X + 38.0f, chip.Y + 8.0f, 12.0f, nickBad ? kRed : kText, true);
    Reg(chip, ActSettings, 1);

    // window controls, flush in the top-right corner
    const bool zoomed = g.Hwnd && IsZoomed(g.Hwnd);
    const struct { int Act; int Glyph; } caption[] = { { ActMinimize, 0 }, { ActMaximize, zoomed ? 2 : 1 }, { ActClose, 3 } };
    for (int i = 0; i < 3; ++i) {
        const RectF r = Rc(static_cast<float>(kW - 138 + i * 46), 0.0f, 46.0f, 30.0f);
        const bool hot = Hot(caption[i].Act, 1), close = caption[i].Glyph == 3;
        if (hot) p.RoundFill(r, 0, close ? Rgb(232, 17, 35) : Rgb(255, 255, 255, 26));
        const Color ink = (hot && close) ? Rgb(255, 255, 255) : kText;
        const float cx = r.X + 23.0f, cy = 15.0f;
        if (caption[i].Glyph == 0) p.IconMinimize(cx, cy, 14, ink);
        else if (caption[i].Glyph == 1) p.IconMaximize(cx, cy, 14, ink);
        else if (caption[i].Glyph == 2) p.IconRestore(cx, cy, 14, ink);
        else p.IconClose(cx, cy, 14, ink);
        Reg(r, caption[i].Act, 1);
    }
}

void PaintToast(Painter& p)
{
    if (g.Status.empty() || GetTickCount64() >= g.StatusUntil) return;
    const float w = std::min(760.0f, p.Measure(g.Status, 13.0f) + 60.0f);
    const RectF r = Rc((static_cast<float>(kW) - w) / 2.0f, 646.0f, w, 38.0f);
    p.RoundFill(r, 19, Rgb(30, 28, 42, 245));
    p.RoundStroke(r, 19, Rgb(255, 255, 255, 34));
    p.Circle(r.X + 20.0f, r.Y + 19.0f, 4.0f, g.StatusErr ? kRed : kGreen);
    p.TextIn(g.Status, Rc(r.X + 34.0f, r.Y, r.Width - 48.0f, r.Height), 13.0f, kText, false, Gdiplus::StringAlignmentNear);
}

// ---------------------------------------------------------------- Home
void PaintHome(Painter& p)
{
    // pill buttons
    const struct { RectF R; const wchar_t* Title; const wchar_t* Sub; int Act; int Icon; bool Main; } pills[] = {
        { Rc(104, 124, 330, 62), L"Servers", L"", ActNavServers, 0, true },
        { Rc(450, 124, 270, 62), L"Add Server", L"Save a server by IP:Port", ActPillAdd, 1, false },
        { Rc(736, 124, 262, 62), L"Settings", L"Nickname and game folder", ActSettings, 2, false } };
    for (const auto& pl : pills) {
        const bool hot = Hot(pl.Act, 0);
        if (pl.Main) {
            p.RoundGradient(pl.R, 31, Rgb(255, 122, 26, 110), Rgb(255, 92, 122, 50), 0.0f);
            p.RoundStroke(pl.R, 31, Rgb(255, 255, 255, 40));
        } else {
            p.RoundFill(pl.R, 31, hot ? Rgb(255, 255, 255, 24) : kGlass);
        }
        const float cy = pl.R.Y + pl.R.Height / 2;
        p.Circle(pl.R.X + 33, cy, 20, Rgb(255, 255, 255, pl.Main ? 40 : 22));
        if (pl.Icon == 0) p.IconPlay(pl.R.X + 33, cy, 16, kText);
        else if (pl.Icon == 1) p.IconList(pl.R.X + 33, cy, 14, kText);
        else p.IconGear(pl.R.X + 33, cy, 16, kText);
        p.Text(pl.Title, pl.R.X + 64, cy - 19, 16.0f, pl.Main ? kText : Rgb(215, 214, 224));
        std::wstring sub = pl.Sub;
        if (pl.Main) sub = L"Browse " + std::to_wstring(g.Servers.size()) + L" saved server" + (g.Servers.size() == 1 ? L"" : L"s");
        p.Text(sub, pl.R.X + 64, cy + 2, 11.0f, kDim);
        Reg(pl.R, pl.Act, 0);
    }

    // welcome card
    const RectF card = Rc(1020, 116, 228, 128);
    p.RoundFill(card, 10, kGlass);
    p.RoundStroke(card, 10, Rgb(255, 255, 255, 18));
    p.Text(L"Welcome", card.X + 16, card.Y + 14, 16.0f, kText, true);
    p.Text(L"Client: SA-MP 0.3.7 DL R1", card.X + 16, card.Y + 44, 11.0f, kDim);
    p.Text(L"Saved servers: " + std::to_wstring(g.Servers.size()), card.X + 16, card.Y + 64, 11.0f, kDim);
    std::size_t favs = 0;
    for (const auto& s : g.Servers) favs += s.Favorite ? 1 : 0;
    p.Text(L"Favorites: " + std::to_wstring(favs), card.X + 16, card.Y + 84, 11.0f, kDim);

    // top servers
    p.Text(L"Top Servers", 104, 288, 16.0f, kText);
    DrawRoundButton(p, 968, 298, 14, ActRefresh, 0);
    p.IconRefresh(968, 298, 14, kText);

    const auto top = TopServers(5);
    if (top.empty()) {
        p.RoundFill(Rc(104, 326, 880, 240), 14, kGlass);
        p.TextIn(L"No servers yet. Use Add Server to save one by IP:Port.", Rc(104, 326, 880, 240), 14.0f, kDim, false, Gdiplus::StringAlignmentCenter);
    } else {
        const int fi = ValidIdx(g.FeaturedIdx) ? g.FeaturedIdx : top[0];
        const auto& f = g.Servers[fi];
        const RectF fc = Rc(104, 326, 560, 240);
        p.RoundGradient(fc, 14, Rgb(64, 38, 26, 200), Rgb(20, 18, 24, 220), 60.0f);
        p.RoundStroke(fc, 14, Rgb(255, 255, 255, 20));
        Reg(fc, ActFeature, fi);

        DrawTile(p, Rc(128, 350, 64, 64), f);
        p.Text(Clip(NameOf(f), 44), 212, 352, 22.0f, kText, true);
        std::wstring sub;
        for (const auto& t : TagsOf(f)) sub += (sub.empty() ? L"" : L" \u00B7 ") + t;
        p.Text(sub.empty() ? Widen(FormatAddress(f)) : sub, 212, 386, 12.0f, kDim);
        p.IconUsers(220, 421, 14, kDim);
        p.Text(PlayersText(f), 234, 412, 14.0f, kText);
        DrawPing(p, 128, 430, f);
        if (f.Info && f.Info->Passworded) p.IconLock(190, 437, 12, kDim);
        DrawConnectButton(p, Rc(128, 500, 112, 34), ActFeatureConnect, fi);
        p.CircleStroke(264, 517, 17, Rgb(255, 255, 255, 60));
        p.IconHeart(264, 517, 14, f.Favorite ? kAccent2 : kDim, f.Favorite);
        Reg(Rc(247, 500, 34, 34), ActRowHeart, fi);

        // right-hand list
        for (std::size_t n = 0; n < top.size(); ++n) {
            const int idx = top[n];
            const auto& s = g.Servers[idx];
            const RectF rr = Rc(684, 326.0f + 48.0f * static_cast<float>(n), 300, 44);
            const bool sel = idx == fi;
            if (sel) p.RoundGradient(rr, 8, Rgb(255, 255, 255, 34), Rgb(255, 255, 255, 10), 0.0f);
            else if (Hot(ActFeaturePick, idx)) p.RoundFill(rr, 8, kGlass);
            DrawTile(p, Rc(rr.X + 8, rr.Y + 6, 32, 32), s);
            p.TextIn(NameOf(s), Rc(rr.X + 50, rr.Y + 4, 240, 18), 12.0f, kText, false, Gdiplus::StringAlignmentNear);
            p.Text(PlayersText(s), rr.X + 50, rr.Y + 24, 11.0f, kDim);
            Reg(rr, ActFeaturePick, idx);
        }
    }

    // favorites strip
    p.Text(L"Favorites", 104, 594, 16.0f, kText);
    int shown = 0;
    for (int i = 0; i < static_cast<int>(g.Servers.size()) && shown < 4; ++i) {
        const auto& s = g.Servers[i];
        if (!s.Favorite) continue;
        const RectF c = Rc(104.0f + 264.0f * static_cast<float>(shown), 626, 250, 56);
        p.RoundFill(c, 10, Hot(ActFeature, i) ? kGlassHot : kGlass);
        DrawTile(p, Rc(c.X + 10, c.Y + 12, 32, 32), s);
        p.TextIn(NameOf(s), Rc(c.X + 52, c.Y + 8, 188, 20), 12.0f, kText, false, Gdiplus::StringAlignmentNear);
        p.Text(PlayersText(s), c.X + 52, c.Y + 30, 11.0f, kDim);
        Reg(c, ActFeature, i);
        ++shown;
    }
    if (shown == 0) p.Text(L"No favorites yet. Press the heart on a server to pin it here.", 104, 632, 12.0f, kDim);
}

// ---------------------------------------------------------------- Servers
void PaintServerRow(Painter& p, const RuntimeServer& s, int idx, const RectF& r)
{
    const bool hot = Hot(ActRowOpen, idx) || Hot(ActRowHeart, idx);
    if (hot) p.RoundGradient(r, 8, Rgb(96, 56, 34, 170), Rgb(40, 32, 34, 70), 0.0f);

    DrawTile(p, Rc(r.X + 12, r.Y + 7, 24, 24), s);
    const bool locked = s.Info && s.Info->Passworded;
    float nameX = r.X + 50.0f;
    if (locked) {
        p.IconLock(nameX + 6, r.Y + 19, 13, kDim);
        nameX += 20.0f;
    }

    // tags, right aligned before the ping column
    const auto tags = TagsOf(s);
    float tx = r.X + r.Width - 270.0f;
    for (auto it = tags.rbegin(); it != tags.rend(); ++it) {
        tx -= ChipWidth(p, *it);
        DrawChip(p, tx, r.Y + 9, *it);
        tx -= 8.0f;
    }
    const float nameW = std::max(120.0f, tx - nameX - 8.0f);
    p.TextIn(NameOf(s), Rc(nameX, r.Y + 4, nameW, 28), 13.0f, s.Queried && !s.Online ? kDim : kText, false, Gdiplus::StringAlignmentNear);

    DrawPing(p, r.X + r.Width - 252.0f, r.Y + 11, s);
    p.TextIn(PlayersText(s), Rc(r.X + r.Width - 190.0f, r.Y + 4, 124, 28), 13.0f, kDim, false, Gdiplus::StringAlignmentFar);

    const float hx = r.X + r.Width - 30.0f, hy = r.Y + 19.0f;
    if (s.Favorite) p.IconHeart(hx, hy, 15, kAccent2, true);
    else if (hot) p.IconHeart(hx, hy, 15, kDim, false);

    RectF vis;
    if (RectF::Intersect(vis, r, kViewport)) {
        Reg(vis, ActRowOpen, idx);
        RectF hv;
        if (RectF::Intersect(hv, Rc(hx - 14, r.Y + 5, 28, 28), kViewport)) Reg(hv, ActRowHeart, idx);
    }
}

void PaintServers(Painter& p)
{
    DrawRoundButton(p, 119, 111, 15, ActRefresh, 0);
    p.IconRefresh(119, 111, 14, kText);

    DrawPill(p, kAddrPill);
    p.IconHeart(kAddrPill.X + kAddrPill.Width - 22, 111, 14, kAccent2, false);
    Reg(Rc(kAddrPill.X + kAddrPill.Width - 38, 97, 30, 28), ActAddrFav);
    DrawRoundButton(p, 850, 111, 15, ActAddrGo, 0);
    p.IconPlay(851, 111, 11, kText);

    DrawRoundButton(p, 990, 111, 15, ActFilter, 0, g.OnlyOnline);
    p.IconFilter(990, 111, 13, kText);
    if (g.OnlyOnline) p.Circle(1001, 99, 3.5f, kAccent2);

    DrawPill(p, kSearchPill);
    p.IconSearch(kSearchPill.X + kSearchPill.Width - 22, 111, 14, kDim);

    const auto vis = BuildVisible();
    const float total = static_cast<float>(vis.size()) * kRowH;
    g.MaxScroll = std::max(0.0f, total - kViewport.Height);
    g.Scroll = std::clamp(g.Scroll, 0.0f, g.MaxScroll);

    if (vis.empty()) {
        const bool any = !g.Servers.empty();
        p.TextIn(any ? L"No servers match the current filter." : L"No servers saved yet. Type an address above and press the play button.",
                 kViewport, 14.0f, kDim, false, Gdiplus::StringAlignmentCenter);
        return;
    }

    p.G().SetClip(kViewport);
    for (std::size_t n = 0; n < vis.size(); ++n) {
        const float y = kViewport.Y + static_cast<float>(n) * kRowH - g.Scroll;
        if (y + kRowH < kViewport.Y || y > kViewport.Y + kViewport.Height) continue;
        PaintServerRow(p, g.Servers[vis[n]], vis[n], Rc(kViewport.X, y, kViewport.Width, kRowH - 2.0f));
    }
    p.G().ResetClip();

    if (g.MaxScroll > 0.0f) {
        const float th = std::max(30.0f, kViewport.Height * kViewport.Height / total);
        const float ty = kViewport.Y + (kViewport.Height - th) * (g.Scroll / g.MaxScroll);
        p.RoundFill(Rc(1254, ty, 4, th), 2, Rgb(255, 255, 255, 50));
    }
}

// ---------------------------------------------------------------- Detail
void PaintDetail(Painter& p)
{
    if (!ValidIdx(g.DetailIdx)) return;
    const auto& s = g.Servers[g.DetailIdx];

    const RectF banner = Rc(104, 96, 866, 230);
    p.RoundGradient(banner, 16, Rgb(78, 44, 26, 200), Rgb(20, 18, 24, 220), 20.0f);
    p.RoundStroke(banner, 16, Rgb(255, 255, 255, 18));

    // corner actions
    DrawRoundButton(p, 906, 122, 14, ActDetailRefresh, 0);
    p.IconRefresh(906, 122, 13, kText);
    DrawRoundButton(p, 942, 122, 14, ActRemove, 0, g.RemoveArmed);
    p.IconTrash(942, 122, 13, g.RemoveArmed ? kRed : kText);

    // identity: tile, name, address, tags
    DrawTile(p, Rc(128, 120, 64, 64), s);
    p.Text(Clip(NameOf(s), 46), 212, 122, 22.0f, kText, true);
    p.Text(s.Queried && !s.Online ? std::wstring(L"Offline or not answering queries") : Widen(FormatAddress(s)),
           212, 154, 12.0f, kDim);
    float tx = 212.0f;
    for (const auto& t : TagsOf(s)) {
        DrawChip(p, tx, 180, t);
        tx += ChipWidth(p, t) + 8.0f;
    }

    // metrics
    p.IconUsers(136, 222, 14, kDim);
    p.Text(PlayersText(s), 152, 213, 14.0f, kText);
    DrawPing(p, 250, 214, s);
    if (s.Info && s.Info->Passworded) {
        p.IconLock(330, 221, 12, kDim);
        p.Text(L"Password required", 342, 214, 12.0f, kDim);
    }

    // actions
    DrawConnectButton(p, Rc(128, 256, 112, 34), ActConnect, 0);
    p.CircleStroke(264, 273, 17, Rgb(255, 255, 255, 60));
    p.IconHeart(264, 273, 14, s.Favorite ? kAccent2 : kDim, s.Favorite);
    Reg(Rc(247, 256, 34, 34), ActDetailHeart);
    DrawPill(p, kPassPill);

    // rules
    p.Text(L"Rules", 104, 352, 14.0f, kText, true);
    if (!s.Rules) {
        p.Text(L"Rules unavailable (the server did not answer the rules query).", 104, 382, 12.0f, kDim);
    } else {
        for (std::size_t i = 0; i < s.Rules->size() && i < 6; ++i) {
            const auto& r = (*s.Rules)[i];
            const float cx = 104.0f + static_cast<float>(i % 3) * 294.0f;
            const float cy = 380.0f + static_cast<float>(i / 3) * 68.0f;
            p.RoundFill(Rc(cx, cy, 278, 56), 10, kGlass);
            p.Text(Clip(Lower(Widen(r.Name)), 28), cx + 14, cy + 9, 10.0f, kDim);
            p.Text(Clip(Widen(r.Value), 32), cx + 14, cy + 27, 13.0f, kText);
        }
    }

    // right column: players
    p.IconUsers(1008, 116, 12, kDim);
    p.Text(L"PLAYERS", 1024, 108, 11.0f, kDim);
    float y = 132.0f;
    if (!s.Players) {
        p.Text(L"Player list unavailable", 1000, y, 12.0f, kDim);
        y += 28.0f;
    } else {
        const auto& pl = *s.Players;
        for (std::size_t i = 0; i < pl.size() && i < 9; ++i) {
            const std::wstring name = Clip(Widen(pl[i].Name), 22);
            const float w = p.Measure(name, 12.0f) + 22.0f;
            p.RoundFill(Rc(1000, y, w, 24), 12, i < 2 ? Rgb(255, 255, 255, 34) : kChip);
            p.TextIn(name, Rc(1000, y, w, 24), 12.0f, i < 2 ? kText : kDim, false, Gdiplus::StringAlignmentCenter);
            y += 32.0f;
        }
        if (pl.size() > 9) {
            p.Text(L"+" + std::to_wstring(pl.size() - 9) + L" more", 1000, y, 12.0f, kDim);
            y += 28.0f;
        }
        if (pl.empty()) {
            p.Text(L"No players online", 1000, y, 12.0f, kDim);
            y += 28.0f;
        }
    }

    y = std::max(y + 16.0f, 450.0f);
    const std::pair<std::wstring, std::wstring> info[] = {
        { L"Address", Widen(FormatAddress(s)) },
        { L"Language", s.Info ? Clip(Widen(s.Info->Language), 24) : std::wstring(L"\u2014") },
        { L"Ping", (s.Online && s.PingMs) ? std::to_wstring(*s.PingMs) + L" ms (query round trip)" : std::wstring(L"\u2014") } };
    for (const auto& kv : info) {
        p.Text(kv.first + L":", 1000, y, 12.0f, kDim);
        p.Text(kv.second, 1062, y, 12.0f, kText);
        y += 24.0f;
    }
}

// ---------------------------------------------------------------- Settings
void PaintToggle(Painter& p, float x, float y, bool on, int act)
{
    p.RoundFill(Rc(x, y, 44, 24), 12, on ? kAccent : Rgb(255, 255, 255, 44));
    p.Circle(on ? x + 32.0f : x + 12.0f, y + 12.0f, 9.0f, on ? kOnAccent : kText);
    Reg(Rc(x - 4, y - 4, 52, 32), act);
}

void PaintPluginRow(Painter& p, float y, const wchar_t* title, const std::wstring& detail, const Color& dot)
{
    p.Circle(776.0f, y + 12.0f, 5.0f, dot);
    p.Text(title, 794, y + 1, 14.0f, kText, true);
    p.Text(detail, 794, y + 21, 11.0f, kDim);
}

void PaintPlugins(Painter& p)
{
    const RectF card = Rc(744, 110, 504, 340);
    p.RoundFill(card, 16, kGlass);
    p.RoundStroke(card, 16, Rgb(255, 255, 255, 18));
    p.Text(L"Plugins", 768, 128, 20.0f, kText, true);
    DrawRoundButton(p, 1214, 140, 14, ActRescan, 0);
    p.IconRefresh(1214, 140, 13, kText);

    const PluginInventory& inv = g.Inv;
    const std::wstring loader = !inv.AsiLoaderDll.empty() ? Widen(inv.AsiLoaderDll) + L" (recognised as an ASI loader)"
                              : !inv.RejectedProxyDll.empty() ? Widen(inv.RejectedProxyDll) + L" found, but it does not look like an ASI loader"
                              : std::wstring(L"none found in the game folder");
    PaintPluginRow(p, 172, L"ASI loader", loader, inv.AsiLoaderDll.empty() ? kAmber : kGreen);

    const auto status = [](const fs::path& asi, bool dir, const wchar_t* file) {
        if (asi.empty()) return std::wstring(L"not found (") + file + L")";
        return dir ? std::wstring(file) + L" and its folder found" : std::wstring(file) + L" found, folder missing";
    };
    PaintPluginRow(p, 224, L"MoonLoader", status(inv.MoonAsi, inv.MoonDir, L"moonloader.asi"),
                   inv.MoonAsi.empty() ? kRed : (inv.MoonDir ? kGreen : kAmber));
    PaintToggle(p, 1184, 226, g.Plug.MoonLoader, ActToggleMoon);
    PaintPluginRow(p, 276, L"ModLoader", status(inv.ModAsi, inv.ModDir, L"modloader.asi"),
                   inv.ModAsi.empty() ? kRed : (inv.ModDir ? kGreen : kAmber));
    PaintToggle(p, 1184, 278, g.Plug.ModLoader, ActToggleMod);

    p.Text(L"LAUNCH MODE", 768, 330, 10.0f, kDim);
    const wchar_t* const names[] = { L"Auto", L"Inject", L"Off" };
    for (int i = 0; i < 3; ++i) {
        const RectF seg = Rc(768.0f + 96.0f * static_cast<float>(i), 348, 90, 30);
        const bool on = static_cast<int>(g.Plug.Mode) == i;
        if (on) p.RoundGradient(seg, 15, kAccent, kAccent2, 0.0f);
        else p.RoundFill(seg, 15, Hot(ActPluginMode, i) ? kGlassHot : kGlass);
        p.TextIn(names[i], seg, 13.0f, on ? kOnAccent : kText, on, Gdiplus::StringAlignmentCenter);
        Reg(seg, ActPluginMode, i);
    }
    const wchar_t* l1 = L"Auto: an ASI loader in the game folder loads the plugins.";
    const wchar_t* l2 = L"Without one, the launcher injects them after samp.dll.";
    if (g.Plug.Mode == LoadMode::Inject) {
        l1 = L"Inject: the launcher always loads the enabled plugins itself,";
        l2 = L"after samp.dll and samp_ext.dll.";
    } else if (g.Plug.Mode == LoadMode::Off) {
        l1 = L"Off: the launcher loads no plugins. An ASI loader in the";
        l2 = L"game folder can still load them.";
    }
    p.Text(l1, 768, 394, 11.0f, kDim);
    p.Text(l2, 768, 412, 11.0f, kDim);
}

void PaintSettings(Painter& p)
{
    const RectF card = Rc(104, 110, 620, 340);
    p.RoundFill(card, 16, kGlass);
    p.RoundStroke(card, 16, Rgb(255, 255, 255, 18));
    p.Text(L"Settings", 128, 128, 20.0f, kText, true);

    p.Text(L"NICKNAME", 128, 158, 10.0f, kDim);
    DrawPill(p, kNickPill);
    const std::wstring nick = NickText();
    const std::string why = CheckNickname(nick);
    if (why.empty()) p.Text(L"Looks valid. Sent to the game exactly as: " + nick, 136, 218, 11.0f, kGreen);
    else p.Text(std::wstring(why.begin(), why.end()), 136, 218, 11.0f, kRed);

    p.Text(L"GAME FOLDER", 128, 244, 10.0f, kDim);
    DrawPill(p, kDirPill);
    p.TextIn(g.GameDir, Rc(kDirPill.X + 16, kDirPill.Y, kDirPill.Width - 32, kDirPill.Height), 12.0f, kText, false, Gdiplus::StringAlignmentNear);
    const bool hot = Hot(ActBrowse);
    p.RoundGradient(kBrowseBtn, 17, hot ? Rgb(255, 150, 70) : kAccent, hot ? Rgb(255, 120, 150) : kAccent2, 0.0f);
    p.TextIn(L"Browse", kBrowseBtn, 13.0f, kOnAccent, true, Gdiplus::StringAlignmentCenter);
    Reg(kBrowseBtn, ActBrowse);

    p.Text(L"Injected on launch, in this order: samp.dll, samp_ext.dll, then the enabled plugins.", 128, 326, 11.0f, kDim);
    p.Text(L"Server passwords are never saved. Saved servers live in servers.txt next to the launcher.", 128, 350, 11.0f, kDim);
    p.Text(L"Every launch writes its exact command line (password hidden) to launcher.log.", 128, 374, 11.0f, kDim);
    p.Text(L"Ping on server pages is a UDP query round trip, not the in-game ping.", 128, 398, 11.0f, kDim);

    PaintPlugins(p);
}

void PaintFontNote(Painter& p)
{
    p.Text(L"Font: " + g.Fonts.Name(), 104, 468, 11.0f, kDim);
}

} // namespace

void PaintScene(Painter& p)
{
    g.Regions.clear();
    PaintBackground(p);
    switch (g.Cur) {
    case Page::Home: PaintHome(p); break;
    case Page::Servers: PaintServers(p); break;
    case Page::Detail: PaintDetail(p); break;
    case Page::Settings: PaintSettings(p); PaintFontNote(p); break;
    }
    PaintTopBar(p);
    PaintSidebar(p);
    PaintToast(p);
}

} // namespace app
