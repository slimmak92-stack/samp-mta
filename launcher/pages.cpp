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
    p.Circle(cx, cy, r, active ? Rgb(147, 51, 234, 90) : (hot ? kGlassHot : kGlass));
    Reg(Rc(cx - r, cy - r, r * 2, r * 2), act, param);
}

void DrawConnectButton(Painter& p, const RectF& r, int act, int param)
{
    const bool hot = Hot(act, param);
    p.RoundGradient(r, r.Height / 2, hot ? Rgb(168, 85, 247) : kAccent, hot ? Rgb(126, 34, 206) : kAccent2, 0.0f);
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
    p.Glow(1160.0f, 720.0f, 640.0f, 340.0f, Rgb(147, 51, 234, 48));
    p.Glow(620.0f, 780.0f, 520.0f, 200.0f, Rgb(109, 40, 217, 26));
    p.Glow(260.0f, 40.0f, 520.0f, 160.0f, Rgb(40, 70, 170, 26));
}

void DrawRailButton(Painter& p, float cy, int act, bool active)
{
    const RectF r = Rc(12, cy - 20, 40, 40);
    if (active) {
        p.RoundFill(r, 10, Rgb(255, 255, 255, 26));
        p.RoundStroke(r, 10, Rgb(255, 255, 255, 46));
    } else if (Hot(act, 0)) {
        p.RoundFill(r, 10, kGlass);
    }
    Reg(r, act, 0);
}

void PaintSidebar(Painter& p)
{
    p.RoundFill(Rc(0, 0, kRailW, static_cast<float>(kH)), 0, kPanel);
    p.RoundFill(Rc(kRailW - 1.0f, 0, 1, static_cast<float>(kH)), 0, kLine);
    logo::DrawBadge(p, Rc(12, 6, 40, 40), 8);

    const bool homeA = g.Cur == Page::Home;
    const bool srvA = (g.Cur == Page::Servers && !g.FavsOnly) || g.Cur == Page::Detail;
    const bool favA = g.Cur == Page::Servers && g.FavsOnly;
    const bool setA = g.Cur == Page::Settings;
    const float ys[] = { 96, 148, 200, 252 };
    const float closeY = static_cast<float>(kH) - 44.0f;

    DrawRailButton(p, ys[0], ActNavHome, homeA);
    p.IconHome(32, ys[0], 16, homeA ? kText : kDim);
    DrawRailButton(p, ys[1], ActNavServers, srvA);
    p.IconList(32, ys[1], 15, srvA ? kText : kDim);
    DrawRailButton(p, ys[2], ActNavFavs, favA);
    p.IconHeart(32, ys[2], 16, favA ? kText : kDim, true);
    DrawRailButton(p, ys[3], ActSettings, setA);
    p.IconGear(32, ys[3], 16, setA ? kText : kDim);
    DrawRailButton(p, closeY, ActClose, false);
    p.IconClose(32, closeY, 16, kDim);

    // hover label
    const struct { float Y; int Act; const wchar_t* Label; } items[] = {
        { ys[0], ActNavHome, L"Home" }, { ys[1], ActNavServers, L"Servers" }, { ys[2], ActNavFavs, L"Favorites" },
        { ys[3], ActSettings, L"Settings" }, { closeY, ActClose, L"Close" } };
    for (const auto& it : items) {
        if (!Hot(it.Act, 0)) continue;
        const float w = p.Measure(it.Label, 12.0f) + 26.0f;
        p.RoundFill(Rc(kRailW + 6, it.Y - 14, w, 28), 8, Rgb(24, 28, 46, 248));
        p.RoundStroke(Rc(kRailW + 6, it.Y - 14, w, 28), 8, kLine);
        p.TextIn(it.Label, Rc(kRailW + 6, it.Y - 14, w, 28), 12.0f, kText, false, Gdiplus::StringAlignmentCenter);
    }
}

void PaintTopBar(Painter& p)
{
    p.RoundFill(Rc(kRailW, 0, static_cast<float>(kW) - kRailW, kTopH), 0, kPanel);
    p.RoundFill(Rc(kRailW, kTopH - 1.0f, static_cast<float>(kW) - kRailW, 1), 0, kLine);

    if (g.Cur == Page::Detail) {
        DrawRoundButton(p, kRailW + 34, kTopCy, 14, ActBack, 0);
        p.IconBack(kRailW + 34, kTopCy, 13, kText);
    }

    // right side, from the window buttons inwards: nickname chip

    const std::wstring nick = NickText();
    const bool nickBad = !CheckNickname(nick).empty();
    const std::wstring chipText = nick.empty() ? std::wstring(L"Set nickname") : Clip(nick, 18);
    const float cw = 46.0f + p.Measure(chipText, 12.0f, true) + 10.0f;
    const RectF chip = Rc(static_cast<float>(kW) - 24.0f - cw, kTopCy - 16.0f, cw, 32.0f);
    p.RoundFill(chip, 16, Hot(ActSettings, 1) ? kGlassHot : kGlass);
    p.RoundGradient(Rc(chip.X + 4, chip.Y + 4, 24, 24), 12, kAccent, kAccent2, 45.0f);
    p.TextIn(nick.empty() ? L"?" : std::wstring(1, static_cast<wchar_t>(std::towupper(nick[0]))),
             Rc(chip.X + 4, chip.Y + 4, 24, 24), 12.0f, kOnAccent, true, Gdiplus::StringAlignmentCenter);
    if (nickBad) p.Circle(chip.X + 26, chip.Y + 6.0f, 4.0f, kRed);
    p.Text(chipText, chip.X + 38.0f, chip.Y + 8.0f, 12.0f, nickBad ? kRed : kText, true);
    Reg(chip, ActSettings, 1);
}

void PaintToast(Painter& p)
{
    if (g.Status.empty() || GetTickCount64() >= g.StatusUntil) return;
    const float w = std::min(760.0f, p.Measure(g.Status, 13.0f) + 60.0f);
    const RectF r = Rc((static_cast<float>(kW) - w) / 2.0f, 7.0f, w, 38.0f);
    p.RoundFill(r, 19, Rgb(30, 28, 42, 245));
    p.RoundStroke(r, 19, Rgb(255, 255, 255, 34));
    p.Circle(r.X + 20.0f, r.Y + 19.0f, 4.0f, g.StatusErr ? kRed : kGreen);
    p.TextIn(g.Status, Rc(r.X + 34.0f, r.Y, r.Width - 48.0f, r.Height), 13.0f, kText, false, Gdiplus::StringAlignmentNear);
}

// ---------------------------------------------------------------- Home
std::wstring Upper(std::wstring t)
{
    if (!t.empty()) CharUpperBuffW(t.data(), static_cast<DWORD>(t.size()));
    return t;
}

void DrawCard(Painter& p, const RectF& r, const Color* bar, bool hot)
{
    p.RoundFill(r, 10, hot ? Rgb(21, 27, 46) : kCard);
    p.RoundStroke(r, 10, kLine);
    if (!bar) return;
    Gdiplus::GraphicsPath clip;
    gfx::RoundPath(clip, r, 10);
    p.G().SetClip(&clip, Gdiplus::CombineModeReplace);
    Gdiplus::SolidBrush brush(*bar);
    p.G().FillRectangle(&brush, r.X, r.Y, 4.0f, r.Height);
    p.G().ResetClip();
}

void DrawWideButton(Painter& p, const RectF& r, const wchar_t* title, int act, int icon)
{
    DrawCard(p, r, nullptr, Hot(act, 0));
    const float cy = r.Y + r.Height / 2.0f;
    if (icon == 0) p.IconPlay(r.X + 24, cy, 12, kAccent);
    else if (icon == 1) p.IconList(r.X + 24, cy, 12, kAccent);
    else p.IconRefresh(r.X + 24, cy, 13, kAccent);
    p.Text(title, r.X + 46, cy - 9.0f, 13.0f, kText, true);
    Reg(r, act, 0);
}

void DrawActionTile(Painter& p, const RectF& r, const wchar_t* title, const std::wstring& sub, int act, int param, int icon)
{
    DrawCard(p, r, nullptr, Hot(act, param));
    if (icon == 0) p.IconPlay(r.X + 18, r.Y + 22, 9, kAccent);
    else if (icon == 1) p.IconList(r.X + 18, r.Y + 22, 9, kAccent);
    else if (icon == 2) p.IconGear(r.X + 18, r.Y + 22, 10, kAccent);
    else p.IconClose(r.X + 18, r.Y + 22, 10, kAccent);
    p.Text(title, r.X + 32, r.Y + 14, 11.0f, kText, true);
    p.TextIn(sub, Rc(r.X + 12, r.Y + 34, r.Width - 22, 20), 11.0f, kDim, false, Gdiplus::StringAlignmentNear);
    Reg(r, act, param);
}

void PaintHome(Painter& p)
{
    constexpr float kL = 80.0f, kLW = 620.0f; // left column
    const int hero = HeroIdx();
    const bool hasHero = ValidIdx(hero);
    const RuntimeServer* hs = hasHero ? &g.Servers[hero] : nullptr;
    const std::wstring heroName = hasHero ? NameOf(*hs) : std::wstring(L"");

    // ---- hero card: banner cut from the logo, "PLAY <server>", last played
    const RectF hr = Rc(kL, 68, kLW, 214);
    p.RoundFill(hr, 10, kCard);
    p.RoundStroke(hr, 10, Rgb(147, 51, 234, 120));
    const RectF banner = Rc(hr.X + 8, hr.Y + 8, hr.Width - 16, 82);
    logo::DrawBanner(p, banner, 6, 150.0f);
    p.RoundGradient(banner, 6, Rgb(14, 18, 32, 0), Rgb(14, 18, 32, 200), 90.0f);
    p.RoundFill(Rc(hr.X + 4, hr.Y + 12, 3, hr.Height - 24), 1.5f, kAccent);
    if (hasHero) Reg(Rc(hr.X, hr.Y + 94, hr.Width, hr.Height - 94), ActFeatureConnect, hero);
    else Reg(Rc(hr.X, hr.Y + 94, hr.Width, hr.Height - 94), ActPillAdd, 0);
    if (Hot(hasHero ? ActFeatureConnect : ActPillAdd, hasHero ? hero : 0)) p.RoundFill(Rc(hr.X + 4, hr.Y + 94, hr.Width - 8, hr.Height - 100), 8, kGlass);

    p.IconPlay(hr.X + 34, hr.Y + 118, 14, kAccent);
    p.Text(hasHero ? L"PLAY " + Upper(Clip(heroName, 26)) : std::wstring(L"ADD YOUR FIRST SERVER"), hr.X + 54, hr.Y + 102, 26.0f, kText, true);
    const float wl = p.Measure(L"Welcome back to ", 13.0f);
    p.Text(L"Welcome back to ", hr.X + 54, hr.Y + 140, 13.0f, kDim);
    p.Text(kBrandName, hr.X + 54 + wl, hr.Y + 140, 13.0f, kText, true);
    p.RoundFill(Rc(hr.X + 24, hr.Y + 184, 8, 8), 2, kAccent);
    std::wstring last = L"No servers saved yet. Use Quick Connect to add one.";
    if (hasHero) {
        const bool wasLast = FindServer(g.LastKey) == hero;
        last = std::wstring(wasLast ? L"Last played: " : L"Busiest server: ") + Clip(heroName, 34) + L" \u2014 " +
               (hs->Info ? std::to_wstring(hs->Info->Players) + L"/" + std::to_wstring(hs->Info->MaxPlayers) + L" players" : std::wstring(L"not queried yet"));
    }
    p.Text(last, hr.X + 40, hr.Y + 181, 12.0f, kDim);
    logo::DrawBadge(p, Rc(hr.X + hr.Width - 76, hr.Y + 112, 56, 56), 12);

    // ---- stats card
    int online = 0, players = 0, queried = 0;
    for (const auto& s : g.Servers) {
        queried += s.Queried ? 1 : 0;
        if (s.Online && s.Info) { ++online; players += s.Info->Players; }
    }
    const RectF ir = Rc(kL, 298, kLW, 76);
    DrawCard(p, ir, &kBlue, false);
    p.Text(kBrandName + L" \u2014 SA-MP 0.3.7 DL R1", ir.X + 24, ir.Y + 14, 14.0f, kText, true);
    p.IconUsers(ir.X + 30, ir.Y + 52, 13, kDim);
    p.Text(queried == 0 && !g.Servers.empty() ? std::wstring(L"checking...") : std::to_wstring(players) + L" players", ir.X + 44, ir.Y + 44, 12.0f, kDim);
    p.Text(std::to_wstring(online) + L"/" + std::to_wstring(g.Servers.size()) + L" servers online", ir.X + 170, ir.Y + 44, 12.0f, kDim);

    // ---- two info cards
    const RectF addr = Rc(kL, 390, 304, 118), plug = Rc(kL + 316, 390, 304, 118);
    DrawCard(p, addr, nullptr, Hot(ActPillAdd, 1));
    p.IconList(addr.X + 24, addr.Y + 28, 12, kAccent);
    p.Text(L"ADD SERVER", addr.X + 44, addr.Y + 18, 15.0f, kText, true);
    p.Text(L"Save a server by IP:Port and connect in one click.", addr.X + 20, addr.Y + 84, 11.0f, kDim);
    Reg(addr, ActPillAdd, 1);
    DrawCard(p, plug, nullptr, Hot(ActSettings, 2));
    p.IconGear(plug.X + 24, plug.Y + 28, 13, kAccent);
    p.Text(L"PLUGINS", plug.X + 44, plug.Y + 18, 15.0f, kText, true);
    const auto state = [](const fs::path& asi, bool on) { return asi.empty() ? L"not found" : on ? L"ready" : L"off"; };
    p.Text(std::wstring(L"MoonLoader: ") + state(g.Inv.MoonAsi, g.Plug.MoonLoader), plug.X + 20, plug.Y + 56, 11.0f, kDim);
    p.Text(std::wstring(L"ModLoader: ") + state(g.Inv.ModAsi, g.Plug.ModLoader) + L"  \u00B7  mode " + Widen(LoadModeName(g.Plug.Mode)), plug.X + 20, plug.Y + 76, 11.0f, kDim);
    Reg(plug, ActSettings, 2);

    // ---- bottom action tiles
    const float tw = (kLW - 3 * 12.0f) / 4.0f;
    const auto tile = [&](int i) { return Rc(kL + static_cast<float>(i) * (tw + 12.0f), 612, tw, 64); };
    DrawActionTile(p, tile(0), L"PLAY NOW", hasHero ? L"Connect to " + Clip(heroName, 14) : std::wstring(L"Add a server first"),
                   hasHero ? ActFeatureConnect : ActPillAdd, hasHero ? hero : 0, 0);
    DrawActionTile(p, tile(1), L"SERVERS", std::to_wstring(g.Servers.size()) + (g.Servers.size() == 1 ? L" saved server" : L" saved servers"), ActNavServers, 2, 1);
    DrawActionTile(p, tile(2), L"SETTINGS", L"Nickname and folder", ActSettings, 3, 2);
    DrawActionTile(p, tile(3), L"QUIT", L"Exit launcher", ActClose, 2, 3);
    p.Text(kBrandName + L" \u2014 made for the community", kL, 690, 12.0f, kDim);

    // ---- middle column: shortcuts
    DrawWideButton(p, Rc(714, 68, 250, 46), L"QUICK CONNECT", ActPillAdd, 0);
    DrawWideButton(p, Rc(714, 126, 250, 46), L"SERVER BROWSER", ActNavServers, 1);
    DrawWideButton(p, Rc(714, 184, 250, 46), L"REFRESH", ActRefresh, 2);

    // ---- launcher news card
    const RectF nr = Rc(714, 246, 250, 440);
    DrawCard(p, nr, nullptr, false);
    p.RoundFill(Rc(nr.X + 16, nr.Y + 20, 6, 6), 2, kAccent);
    p.Text(L"LAUNCHER NEWS", nr.X + 28, nr.Y + 15, 11.0f, kDim, true);
    p.Text(L"v4.1 Update", nr.X + 16, nr.Y + 42, 15.0f, kText, true);
    const wchar_t* const news[] = {
        L"\u2022 New purple UI theme",
        L"\u2022 Animated GIF hero banner",
        L"\u2022 Custom hud.ttf font",
        L"\u2022 MoonLoader & ModLoader",
        L"  file/mod toggles in Settings",
        L"\u2022 Smoother window dragging",
        L"\u2022 Removed window edge",
    };
    for (int i = 0; i < 7; ++i) {
        p.Text(news[i], nr.X + 16, nr.Y + 72.0f + 22.0f * static_cast<float>(i), 11.5f, kDim);
    }

    // ---- right column: favorites
    const RectF fr = Rc(980, 68, 284, 618);
    DrawCard(p, fr, nullptr, false);
    p.IconHeart(1002, 92, 12, kAccent, true);
    p.Text(L"FAVORITES", 1018, 84, 11.0f, kDim, true);
    int shown = 0;
    for (int i = 0; i < static_cast<int>(g.Servers.size()) && shown < 9; ++i) {
        const auto& s = g.Servers[i];
        if (!s.Favorite) continue;
        const RectF row = Rc(992, 112.0f + 58.0f * static_cast<float>(shown), 260, 54);
        if (Hot(ActFeature, i)) p.RoundFill(row, 8, kGlass);
        p.TextIn(NameOf(s), Rc(row.X + 10, row.Y + 6, row.Width - 20, 20), 13.0f, kText, true, Gdiplus::StringAlignmentNear);
        p.Text((s.Info ? PlayersText(s) + L" players" : std::wstring(L"not queried")) + L"  \u00B7  " + Widen(FormatAddress(s)), row.X + 10, row.Y + 30, 11.0f, kDim);
        p.RoundFill(Rc(row.X, row.Y + row.Height, row.Width, 1), 0, kLine);
        Reg(row, ActFeature, i);
        ++shown;
    }
    if (shown == 0) {
        p.Text(L"No favorites yet.", 1000, 120, 12.0f, kText, true);
        p.Text(L"Press the heart on a server", 1000, 142, 11.0f, kDim);
        p.Text(L"to pin it here.", 1000, 160, 11.0f, kDim);
    }
}

// ---------------------------------------------------------------- Servers
void PaintServerRow(Painter& p, const RuntimeServer& s, int idx, const RectF& r)
{
    const bool hot = Hot(ActRowOpen, idx) || Hot(ActRowHeart, idx);
    if (hot) p.RoundGradient(r, 8, Rgb(76, 29, 149, 170), Rgb(26, 30, 48, 70), 0.0f);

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
    p.RoundGradient(banner, 16, Rgb(59, 24, 110, 200), Rgb(14, 18, 32, 220), 20.0f);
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
void PaintToggle(Painter& p, float x, float y, bool on, int act, int param = 0)
{
    p.RoundFill(Rc(x, y, 44, 24), 12, on ? kAccent : Rgb(255, 255, 255, 44));
    p.Circle(on ? x + 32.0f : x + 12.0f, y + 12.0f, 9.0f, on ? kOnAccent : kText);
    Reg(Rc(x - 4, y - 4, 52, 32), act, param);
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

    const auto paintFileList = [&](float x, const wchar_t* title, const std::vector<PluginFileItem>& files, int& scroll, int act, const wchar_t* emptyMsg) {
        const RectF box = Rc(x, 466, 560, 214);
        p.RoundFill(box, 16, kGlass);
        p.RoundStroke(box, 16, Rgb(255, 255, 255, 18));
        p.Text(title, x + 20, 482, 14.0f, kText, true);
        p.Text(std::to_wstring(files.size()) + (files.size() == 1 ? L" item" : L" items"), x + 480, 484, 11.0f, kDim);
        if (files.empty()) {
            p.Text(emptyMsg, x + 20, 520, 12.0f, kDim);
            return;
        }
        const int maxShow = 5;
        const int maxScroll = std::max(0, static_cast<int>(files.size()) - maxShow);
        scroll = std::clamp(scroll, 0, maxScroll);
        for (int i = 0; i < maxShow && (scroll + i) < static_cast<int>(files.size()); ++i) {
            const int idx = scroll + i;
            const float ry = 514.0f + 31.0f * static_cast<float>(i);
            const auto& f = files[static_cast<size_t>(idx)];
            p.RoundFill(Rc(x + 16, ry, 528, 27), 6, Rgb(255, 255, 255, 10));
            p.Text(Clip(f.Name, 44), x + 26, ry + 6, 12.0f, f.Enabled ? kText : kDim);
            PaintToggle(p, x + 494, ry + 2, f.Enabled, act, idx);
        }
        if (maxScroll > 0) {
            const float trackH = 150.0f;
            const float thumbH = std::max(24.0f, trackH * static_cast<float>(maxShow) / static_cast<float>(files.size()));
            const float thumbY = 514.0f + (trackH - thumbH) * (static_cast<float>(scroll) / static_cast<float>(maxScroll));
            p.RoundFill(Rc(x + 550, thumbY, 4, thumbH), 2, Rgb(255, 255, 255, 50));
        }
    };
    paintFileList(104, L"MoonLoader Scripts", inv.MoonFiles, g.MoonScroll, ActToggleMoonFile, L"No .lua / .luac scripts found in moonloader\\");
    paintFileList(688, L"ModLoader Mods", inv.ModFiles, g.ModScroll, ActToggleModFile, L"No mods found in modloader\\");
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
    p.RoundGradient(kBrowseBtn, 17, hot ? Rgb(168, 85, 247) : kAccent, hot ? Rgb(126, 34, 206) : kAccent2, 0.0f);
    p.TextIn(L"Browse", kBrowseBtn, 13.0f, kOnAccent, true, Gdiplus::StringAlignmentCenter);
    Reg(kBrowseBtn, ActBrowse);

    p.Text(L"FPS & GRAPHICS TWEAKS (sa-mp.cfg)", 128, 314, 10.0f, kDim);

    const RectF fpsBtn = Rc(128, 336, 130, 30);
    p.RoundFill(fpsBtn, 8, Hot(ActCycleFps) ? kGlassHot : kGlass);
    p.TextIn(L"FPS Limit: " + std::to_wstring(g.FpsLimit), fpsBtn, 12.0f, kText, true, Gdiplus::StringAlignmentCenter);
    Reg(fpsBtn, ActCycleFps);

    const auto paintTweak = [&](float x, float y, const wchar_t* label, bool on, int act) {
        p.Text(label, x, y + 4.0f, 12.0f, kText);
        PaintToggle(p, x + 116.0f, y, on, act);
    };
    paintTweak(284, 338, L"Multicore", g.Multicore, ActToggleMulticore);
    paintTweak(476, 338, L"High Priority", g.HighPriority, ActToggleHighPrio);
    paintTweak(128, 384, L"DirectMode", g.DirectMode, ActToggleDirectMode);
    paintTweak(302, 384, L"AudioProxyOff", g.AudioProxyOff, ActToggleAudioProxy);
    paintTweak(476, 384, L"NoHeadMove", g.DisableHeadMove, ActToggleHeadMove);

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
    case Page::Settings: PaintSettings(p); break;
    }
    PaintTopBar(p);
    PaintSidebar(p);
    PaintToast(p);
}

} // namespace app
