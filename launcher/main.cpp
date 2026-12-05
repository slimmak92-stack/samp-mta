#include "gfx.hpp"

#include <commctrl.h>
#include <shlobj.h>
#include <windowsx.h>

#include <atomic>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "launch.hpp"
#include "query.hpp"
#include "store.hpp"

// Common Controls v6 (needed for EM_SETCUEBANNER placeholder text). x86 only, matching the CMake guard.
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='x86' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace fs = std::filesystem;
using gfx::Color;
using gfx::Painter;
using gfx::Rc;
using gfx::RectF;
using gfx::Rgb;

namespace {

// ---------------------------------------------------------------- constants
constexpr int kW = 1280, kH = 720;
constexpr UINT WM_LAUNCH_DONE = WM_APP + 1;
constexpr UINT WM_QUERY_DONE = WM_APP + 2;
constexpr UINT WM_EDIT_ENTER = WM_APP + 3;
constexpr int kIdAddr = 101, kIdSearch = 102, kIdNick = 103, kIdPass = 104;
constexpr UINT_PTR kRefreshTimer = 1;
constexpr UINT_PTR kToastTimer = 2;
constexpr float kBarY = 46.0f;
constexpr float kRowH = 40.0f;
const std::wstring kBrand = L"SAMP"; // rename here

// Palette: my choice, approximating the dark/glass look of the reference screenshots.
const Color kBg = Rgb(13, 12, 19);
const Color kText = Rgb(238, 238, 243);
const Color kDim = Rgb(150, 148, 166);
const Color kGreen = Rgb(63, 207, 142);
const Color kRed = Rgb(235, 87, 87);
const Color kPink = Rgb(244, 143, 177);
const Color kCoral = Rgb(255, 160, 138);
const Color kField = Rgb(34, 32, 46);
const Color kGlass = Rgb(255, 255, 255, 14);
const Color kGlassHot = Rgb(255, 255, 255, 30);
const Color kChip = Rgb(255, 255, 255, 26);
const COLORREF kFieldRef = RGB(34, 32, 46);
const COLORREF kTextRef = RGB(238, 238, 243);

// Fixed layout rectangles shared by painting and edit-control placement.
const RectF kAddrPill = Rc(148, 96, 672, 30);
const RectF kSearchPill = Rc(1020, 96, 228, 30);
const RectF kViewport = Rc(104, 146, 1144, 540);
const RectF kNickPill = Rc(128, 178, 360, 34);
const RectF kDirPill = Rc(128, 264, 472, 34);
const RectF kBrowseBtn = Rc(612, 264, 88, 34);
const RectF kPassPill = Rc(292, 256, 210, 34);

// ---------------------------------------------------------------- model
enum class Page { Home, Servers, Detail, Settings };

enum Act {
    ActNone = 0, ActNavHome, ActNavServers, ActNavFavs, ActClose, ActMinimize, ActBack, ActSettings,
    ActRefresh, ActAddrGo, ActAddrFav, ActFilter, ActRowOpen, ActRowHeart, ActConnect, ActDetailHeart,
    ActRemove, ActDetailRefresh, ActBrowse, ActFeature, ActFeatureConnect, ActFeaturePick, ActPillAdd
};

struct Region { RectF R; int Action; int Param; };

struct RuntimeServer : SavedServer {
    bool Queried = false;
    bool Online = false;
    std::optional<ServerInfo> Info;
    std::optional<std::uint32_t> PingMs;
    std::optional<std::vector<PlayerEntry>> Players;
    std::optional<std::vector<RuleEntry>> Rules;
};

struct QueryMsg {
    std::string Host;
    std::uint16_t Port;
    bool Detailed;
    QueryOutcome Outcome;
};

struct App {
    HWND Hwnd = nullptr, EditAddr = nullptr, EditSearch = nullptr, EditNick = nullptr, EditPass = nullptr;
    HFONT EditFont = nullptr;
    HBRUSH FieldBrush = nullptr;
    fs::path IniPath, ServersPath;
    std::wstring GameDir;
    std::vector<RuntimeServer> Servers;
    Page Cur = Page::Home, Prev = Page::Home;
    bool FavsOnly = false, OnlyOnline = false;
    int DetailIdx = -1, FeaturedIdx = -1;
    float Scroll = 0.0f, MaxScroll = 0.0f;
    std::vector<Region> Regions;
    int HoverAct = 0, HoverParam = 0;
    std::wstring Status = L"Ready";
    bool StatusErr = false, Launching = false, RemoveArmed = false;
    ULONGLONG StatusUntil = 0; // toast visible while GetTickCount64() < StatusUntil
} g;

// ---------------------------------------------------------------- small helpers
std::wstring Widen(const std::string& s) // server text is in the server's ANSI codepage, not UTF-8
{
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"?";
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::wstring Lower(std::wstring s)
{
    if (!s.empty()) CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

std::wstring Clip(const std::wstring& s, std::size_t n)
{
    return s.size() > n ? s.substr(0, n - 1) + L"\u2026" : s;
}

std::wstring GetText(HWND h)
{
    wchar_t buf[512]{};
    GetWindowTextW(h, buf, 512);
    return buf;
}

// Nickname as typed, with plain leading/trailing whitespace removed. Other invisible characters are
// not removed: CheckNickname reports them by code point instead of silently changing the nick.
std::wstring NickText()
{
    std::wstring t = GetText(g.EditNick);
    const auto isPlainSpace = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n'; };
    while (!t.empty() && isPlainSpace(t.back())) t.pop_back();
    std::size_t a = 0;
    while (a < t.size() && isPlainSpace(t[a])) ++a;
    return t.substr(a);
}

std::wstring Utf16Units(const std::wstring& t)
{
    std::wstring out;
    wchar_t tmp[8]{};
    for (wchar_t c : t) {
        swprintf(tmp, 8, L"%04X ", static_cast<unsigned>(c));
        out += tmp;
    }
    return out;
}

void AppendLog(const std::wstring& line)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[48]{};
    swprintf(stamp, 48, L"%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const std::wstring full = std::wstring(stamp) + line + L"\r\n";
    const int n = WideCharToMultiByte(CP_UTF8, 0, full.data(), static_cast<int>(full.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return;
    std::string u8(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, full.data(), static_cast<int>(full.size()), u8.data(), n, nullptr, nullptr);
    HANDLE h = CreateFileW((g.IniPath.parent_path() / L"launcher.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, u8.data(), static_cast<DWORD>(u8.size()), &written, nullptr);
    CloseHandle(h);
}

std::wstring NameOf(const RuntimeServer& s)
{
    if (s.Info && !s.Info->Hostname.empty()) return Widen(s.Info->Hostname);
    return Widen(FormatAddress(s));
}

int PlayersOf(const RuntimeServer& s) { return (s.Online && s.Info) ? s.Info->Players : -1; }

bool ValidIdx(int i) { return i >= 0 && i < static_cast<int>(g.Servers.size()); }

void Redraw() { if (g.Hwnd) InvalidateRect(g.Hwnd, nullptr, FALSE); }

void SetStatus(std::wstring t, bool err)
{
    g.Status = std::move(t);
    g.StatusErr = err;
    const UINT ms = err ? 8000 : 4000;
    g.StatusUntil = GetTickCount64() + ms;
    if (g.Hwnd) SetTimer(g.Hwnd, kToastTimer, ms + 100, nullptr);
    Redraw();
}

std::wstring ReadIni(const wchar_t* key, const wchar_t* def)
{
    wchar_t buf[1024]{};
    GetPrivateProfileStringW(L"launcher", key, def, buf, 1024, g.IniPath.c_str());
    return buf;
}

void SaveSettings()
{
    WritePrivateProfileStringW(L"launcher", L"nick", NickText().c_str(), g.IniPath.c_str());
    WritePrivateProfileStringW(L"launcher", L"gamedir", g.GameDir.c_str(), g.IniPath.c_str());
    // The server password is intentionally never written to disk.
}

void SaveServers()
{
    std::vector<SavedServer> v(g.Servers.begin(), g.Servers.end()); // copies only the persisted fields
    SaveTextFile(g.ServersPath, SerializeServerFile(v));
}

int AddOrFind(const SavedServer& s, bool favorite)
{
    for (int i = 0; i < static_cast<int>(g.Servers.size()); ++i) {
        if (SameServer(g.Servers[i], s)) {
            if (favorite) g.Servers[i].Favorite = true;
            return i;
        }
    }
    RuntimeServer r;
    r.Host = s.Host;
    r.Port = s.Port;
    r.Favorite = favorite;
    g.Servers.push_back(std::move(r));
    return static_cast<int>(g.Servers.size()) - 1;
}

std::vector<int> BuildVisible()
{
    std::vector<int> v;
    const std::wstring q = Lower(GetText(g.EditSearch));
    for (int i = 0; i < static_cast<int>(g.Servers.size()); ++i) {
        const auto& s = g.Servers[i];
        if (g.FavsOnly && !s.Favorite) continue;
        if (g.OnlyOnline && s.Queried && !s.Online) continue;
        if (!q.empty() && Lower(NameOf(s) + L" " + Widen(FormatAddress(s))).find(q) == std::wstring::npos) continue;
        v.push_back(i);
    }
    std::stable_sort(v.begin(), v.end(), [](int a, int b) { return PlayersOf(g.Servers[a]) > PlayersOf(g.Servers[b]); });
    return v;
}

std::vector<int> TopServers(std::size_t limit)
{
    std::vector<int> v;
    for (int i = 0; i < static_cast<int>(g.Servers.size()); ++i) v.push_back(i);
    std::stable_sort(v.begin(), v.end(), [](int a, int b) { return PlayersOf(g.Servers[a]) > PlayersOf(g.Servers[b]); });
    if (v.size() > limit) v.resize(limit);
    return v;
}

// ---------------------------------------------------------------- regions / hover
void Reg(const RectF& r, int act, int param = 0) { g.Regions.push_back(Region{ r, act, param }); }

const Region* HitAt(float x, float y)
{
    for (auto it = g.Regions.rbegin(); it != g.Regions.rend(); ++it)
        if (it->R.Contains(x, y)) return &*it;
    return nullptr;
}

bool Hot(int act, int param = 0) { return g.HoverAct == act && g.HoverParam == param; }

// ---------------------------------------------------------------- networking glue
void StartQuery(const std::string& host, std::uint16_t port, bool detailed)
{
    HWND hwnd = g.Hwnd;
    std::thread([=] {
        auto* m = new QueryMsg{ host, port, detailed, QueryServer(host, port, detailed) };
        if (!PostMessageW(hwnd, WM_QUERY_DONE, 0, reinterpret_cast<LPARAM>(m))) delete m;
    }).detach();
}

void RefreshAll()
{
    if (g.Servers.empty()) return;
    auto targets = std::make_shared<std::vector<std::pair<std::string, std::uint16_t>>>();
    for (const auto& s : g.Servers) targets->emplace_back(s.Host, s.Port);
    auto next = std::make_shared<std::atomic<std::size_t>>(0);
    HWND hwnd = g.Hwnd;
    const std::size_t workers = std::min<std::size_t>(8, targets->size());
    for (std::size_t w = 0; w < workers; ++w) {
        std::thread([=] {
            for (;;) {
                const std::size_t i = next->fetch_add(1);
                if (i >= targets->size()) break;
                const auto& t = (*targets)[i];
                auto* m = new QueryMsg{ t.first, t.second, false, QueryServer(t.first, t.second, false) };
                if (!PostMessageW(hwnd, WM_QUERY_DONE, 0, reinterpret_cast<LPARAM>(m))) delete m;
            }
        }).detach();
    }
}

void StartDetailQuery(int idx)
{
    if (ValidIdx(idx)) StartQuery(g.Servers[idx].Host, g.Servers[idx].Port, true);
}

void ApplyQuery(const QueryMsg& m)
{
    SavedServer key;
    key.Host = m.Host;
    key.Port = m.Port;
    for (auto& s : g.Servers) {
        if (!SameServer(s, key)) continue;
        s.Queried = true;
        s.Online = m.Outcome.Info.has_value();
        if (m.Outcome.Info) s.Info = m.Outcome.Info; // keep the last known info when a later query fails
        s.PingMs = m.Outcome.PingMs;
        if (m.Detailed) {
            if (m.Outcome.Players) s.Players = m.Outcome.Players;
            if (m.Outcome.Rules) s.Rules = m.Outcome.Rules;
        }
        break;
    }
    Redraw();
}

void SetPage(Page p);

// ---------------------------------------------------------------- launching
void BeginLaunch(int idx, const std::wstring& password)
{
    if (g.Launching || !ValidIdx(idx)) return;
    const std::wstring nick = NickText();
    if (const auto why = CheckNickname(nick); !why.empty()) {
        SetStatus(std::wstring(why.begin(), why.end()), true); // message is ASCII
        if (g.Cur != Page::Settings) {
            g.Prev = g.Cur;
            SetPage(Page::Settings);
        }
        return;
    }
    const auto& s = g.Servers[idx];
    LaunchRequest req;
    req.GameDir = g.GameDir;
    req.Plugins = { req.GameDir / L"samp.dll", req.GameDir / L"samp_ext.dll" };
    req.Host.assign(s.Host.begin(), s.Host.end()); // host is validated ASCII by ParseAddress
    req.Port = std::to_wstring(s.Port);
    req.Nickname = nick;
    req.Password = password;

    if (auto why = ValidateRequest(req); !why.empty()) {
        SetStatus(std::wstring(why.begin(), why.end()), true);
        return;
    }
    SaveSettings();
    g.Launching = true;
    SetStatus(L"Starting game...", false);
    HWND hwnd = g.Hwnd;
    std::thread([hwnd, req = std::move(req)] {
        std::wstring used;
        auto* result = new std::string(LaunchGame(req, kBuild, &used));
        AppendLog(L"launch nick=[" + req.Nickname + L"] utf16=" + Utf16Units(req.Nickname) + L"| " + used +
                  L" | result=" + (result->empty() ? std::wstring(L"ok") : std::wstring(result->begin(), result->end())));
        if (!PostMessageW(hwnd, WM_LAUNCH_DONE, 0, reinterpret_cast<LPARAM>(result))) delete result;
    }).detach();
}

// ---------------------------------------------------------------- page control
void ApplyEdits()
{
    ShowWindow(g.EditAddr, g.Cur == Page::Servers ? SW_SHOW : SW_HIDE);
    ShowWindow(g.EditSearch, g.Cur == Page::Servers ? SW_SHOW : SW_HIDE);
    ShowWindow(g.EditNick, g.Cur == Page::Settings ? SW_SHOW : SW_HIDE);
    ShowWindow(g.EditPass, g.Cur == Page::Detail ? SW_SHOW : SW_HIDE);
}

void SetPage(Page p)
{
    g.Cur = p;
    g.Scroll = 0.0f;
    g.RemoveArmed = false;
    ApplyEdits();
    SetFocus(g.Hwnd);
    Redraw();
}

void OpenDetail(int idx)
{
    if (!ValidIdx(idx)) return;
    if (g.Cur != Page::Detail) g.Prev = g.Cur;
    g.DetailIdx = idx;
    SetWindowTextW(g.EditPass, L"");
    SetPage(Page::Detail);
    StartDetailQuery(idx);
}

void GoBack()
{
    if (g.Cur == Page::Detail) SetPage(g.Prev == Page::Detail ? Page::Servers : g.Prev);
    else SetPage(Page::Home);
}

void ToggleFavorite(int idx)
{
    if (!ValidIdx(idx)) return;
    g.Servers[idx].Favorite = !g.Servers[idx].Favorite;
    SaveServers();
    Redraw();
}

void RemoveServer(int idx)
{
    if (!ValidIdx(idx)) return;
    g.Servers.erase(g.Servers.begin() + idx);
    g.DetailIdx = -1;
    g.FeaturedIdx = -1;
    SaveServers();
    SetPage(Page::Servers);
}

void AddressGo()
{
    const std::wstring wide = GetText(g.EditAddr);
    auto parsed = ParseAddress(std::string(wide.begin(), wide.end())); // ASCII only; non-ASCII fails validation
    if (!parsed) {
        SetStatus(L"Invalid address. Use IP:Port or host:port", true);
        return;
    }
    const int idx = AddOrFind(*parsed, false);
    SaveServers();
    SetWindowTextW(g.EditAddr, L"");
    OpenDetail(idx);
}

void AddressFav()
{
    const std::wstring wide = GetText(g.EditAddr);
    auto parsed = ParseAddress(std::string(wide.begin(), wide.end()));
    if (!parsed) {
        SetStatus(L"Invalid address. Use IP:Port or host:port", true);
        return;
    }
    const int idx = AddOrFind(*parsed, true);
    SaveServers();
    SetWindowTextW(g.EditAddr, L"");
    StartQuery(g.Servers[idx].Host, g.Servers[idx].Port, false);
    SetStatus(L"Saved to favorites", false);
}

void ConnectOrOpen(int idx)
{
    if (!ValidIdx(idx)) return;
    const auto& s = g.Servers[idx];
    if (s.Info && s.Info->Passworded) OpenDetail(idx); // needs a password field
    else BeginLaunch(idx, L"");
}

void BrowseGameDir()
{
    BROWSEINFOW bi{};
    bi.hwndOwner = g.Hwnd;
    bi.lpszTitle = L"Select the GTA San Andreas folder (contains gta_sa.exe)";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    if (PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi)) {
        wchar_t path[MAX_PATH]{};
        if (SHGetPathFromIDListW(pidl, path)) g.GameDir = path;
        CoTaskMemFree(pidl);
        SaveSettings();
        Redraw();
    }
}

void OnAction(int act, int param)
{
    switch (act) {
    case ActNavHome: SetPage(Page::Home); break;
    case ActNavServers: g.FavsOnly = false; SetPage(Page::Servers); break;
    case ActNavFavs: g.FavsOnly = true; SetPage(Page::Servers); break;
    case ActClose: DestroyWindow(g.Hwnd); break;
    case ActMinimize: ShowWindow(g.Hwnd, SW_MINIMIZE); break;
    case ActBack: GoBack(); break;
    case ActSettings: SetPage(Page::Settings); break;
    case ActRefresh: RefreshAll(); break;
    case ActAddrGo: AddressGo(); break;
    case ActAddrFav: AddressFav(); break;
    case ActFilter: g.OnlyOnline = !g.OnlyOnline; Redraw(); break;
    case ActRowOpen: OpenDetail(param); break;
    case ActRowHeart: ToggleFavorite(param); break;
    case ActConnect: BeginLaunch(g.DetailIdx, GetText(g.EditPass)); break;
    case ActDetailHeart: ToggleFavorite(g.DetailIdx); break;
    case ActRemove:
        if (g.RemoveArmed) {
            RemoveServer(g.DetailIdx);
        } else {
            g.RemoveArmed = true;
            SetStatus(L"Click the trash icon again to remove this server", false);
        }
        break;
    case ActDetailRefresh: StartDetailQuery(g.DetailIdx); break;
    case ActBrowse: BrowseGameDir(); break;
    case ActFeature: OpenDetail(param); break;
    case ActFeatureConnect: ConnectOrOpen(param); break;
    case ActFeaturePick: g.FeaturedIdx = param; Redraw(); break;
    case ActPillAdd: g.FavsOnly = false; SetPage(Page::Servers); SetFocus(g.EditAddr); break;
    default: break;
    }
}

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
    p.Circle(cx, cy, r, active ? Rgb(255, 255, 255, 36) : (hot ? kGlassHot : kGlass));
    Reg(Rc(cx - r, cy - r, r * 2, r * 2), act, param);
}

void DrawConnectButton(Painter& p, const RectF& r, int act, int param)
{
    const bool hot = Hot(act, param);
    p.RoundGradient(r, r.Height / 2, hot ? Rgb(255, 170, 200) : kPink, hot ? Rgb(255, 185, 160) : kCoral, 0.0f);
    p.IconPlay(r.X + 24, r.Y + r.Height / 2, 11, Rgb(255, 255, 255));
    p.TextIn(L"Connect", Rc(r.X + 36, r.Y, r.Width - 40, r.Height), 13.0f, Rgb(255, 255, 255), false, Gdiplus::StringAlignmentNear);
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
    p.Glow(260.0f, 640.0f, 520.0f, 300.0f, Rgb(120, 60, 170, 70));
    p.Glow(1100.0f, 420.0f, 420.0f, 320.0f, Rgb(200, 80, 120, 40));
    p.Glow(700.0f, 40.0f, 600.0f, 150.0f, Rgb(70, 60, 150, 36));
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
    p.GradientText(kBrand, 104.0f, 26.0f, 28.0f, Rgb(255, 110, 180), Rgb(80, 200, 255));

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

    // nickname chip (opens Settings) and minimize
    const std::wstring nick = NickText();
    const bool nickBad = !CheckNickname(nick).empty();
    const std::wstring chipText = nick.empty() ? std::wstring(L"Set nickname") : Clip(nick, 18);
    const float cw = 46.0f + p.Measure(chipText, 12.0f, true) + 10.0f;
    const RectF chip = Rc(1248.0f - cw, kBarY - 16.0f, cw, 32.0f);
    p.RoundFill(chip, 16, Hot(ActSettings, 1) ? kGlassHot : kGlass);
    p.RoundGradient(Rc(chip.X + 4, kBarY - 12.0f, 24, 24), 12, Rgb(150, 90, 255), Rgb(80, 60, 200), 45.0f);
    p.TextIn(nick.empty() ? L"?" : std::wstring(1, static_cast<wchar_t>(std::towupper(nick[0]))),
             Rc(chip.X + 4, kBarY - 12.0f, 24, 24), 12.0f, Rgb(255, 255, 255), true, Gdiplus::StringAlignmentCenter);
    if (nickBad) p.Circle(chip.X + 26, kBarY - 9.0f, 4.0f, kRed);
    p.Text(chipText, chip.X + 38.0f, kBarY - 8.0f, 12.0f, nickBad ? kRed : kText, true);
    Reg(chip, ActSettings, 1);

    DrawRoundButton(p, chip.X - 26.0f, kBarY, 15, ActMinimize, 0);
    p.IconMinimize(chip.X - 26.0f, kBarY, 14, kText);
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
            p.RoundGradient(pl.R, 31, Rgb(120, 70, 170, 190), Rgb(150, 90, 80, 150), 0.0f);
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
        p.RoundGradient(fc, 14, Rgb(70, 50, 90, 200), Rgb(22, 20, 32, 220), 60.0f);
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
        p.IconHeart(264, 517, 14, f.Favorite ? kPink : kDim, f.Favorite);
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
    if (hot) p.RoundGradient(r, 8, Rgb(98, 66, 82, 170), Rgb(44, 36, 58, 70), 0.0f);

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
    if (s.Favorite) p.IconHeart(hx, hy, 15, kPink, true);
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
    p.IconHeart(kAddrPill.X + kAddrPill.Width - 22, 111, 14, kPink, false);
    Reg(Rc(kAddrPill.X + kAddrPill.Width - 38, 97, 30, 28), ActAddrFav);
    DrawRoundButton(p, 850, 111, 15, ActAddrGo, 0);
    p.IconPlay(851, 111, 11, kText);

    DrawRoundButton(p, 990, 111, 15, ActFilter, 0, g.OnlyOnline);
    p.IconFilter(990, 111, 13, kText);
    if (g.OnlyOnline) p.Circle(1001, 99, 3.5f, kPink);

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
    p.RoundGradient(banner, 16, Rgb(86, 56, 110, 200), Rgb(20, 18, 30, 220), 20.0f);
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
    p.IconHeart(264, 273, 14, s.Favorite ? kPink : kDim, s.Favorite);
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
    p.RoundGradient(kBrowseBtn, 17, hot ? Rgb(255, 170, 200) : kPink, hot ? Rgb(255, 185, 160) : kCoral, 0.0f);
    p.TextIn(L"Browse", kBrowseBtn, 13.0f, Rgb(255, 255, 255), false, Gdiplus::StringAlignmentCenter);
    Reg(kBrowseBtn, ActBrowse);

    p.Text(L"Injected on launch, in this order (from the game folder): samp.dll, then samp_ext.dll", 128, 326, 11.0f, kDim);
    p.Text(L"Server passwords are never saved. Saved servers live in servers.txt next to the launcher.", 128, 350, 11.0f, kDim);
    p.Text(L"Every launch writes its exact command line (password hidden) to launcher.log.", 128, 374, 11.0f, kDim);
    p.Text(L"Ping on server pages is a UDP query round trip, not the in-game ping.", 128, 398, 11.0f, kDim);
}

// ---------------------------------------------------------------- window
void Paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, kW, kH);
    HGDIOBJ old = SelectObject(mem, bmp);
    {
        Gdiplus::Graphics gr(mem);
        Painter p(gr);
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
    BitBlt(hdc, 0, 0, kW, kH, mem, 0, 0, SRCCOPY);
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

HWND MakeEdit(HWND parent, int id, const RectF& pill, float rightReserve, DWORD style, const wchar_t* cue)
{
    const int x = static_cast<int>(pill.X + 16.0f);
    const int y = static_cast<int>(pill.Y + (pill.Height - 18.0f) / 2.0f);
    const int w = static_cast<int>(pill.Width - 16.0f - rightReserve);
    HWND h = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | style, x, y, w, 18, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g.EditFont), TRUE);
    SendMessageW(h, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue));
    SendMessageW(h, EM_SETLIMITTEXT, 120, 0);
    SetWindowSubclass(h, EditSubclass, static_cast<UINT_PTR>(id), 0);
    return h;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g.Hwnd = hwnd;
        g.EditFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        g.FieldBrush = CreateSolidBrush(kFieldRef);
        g.EditAddr = MakeEdit(hwnd, kIdAddr, kAddrPill, 56.0f, 0, L"Enter an address [IP:Port]");
        g.EditSearch = MakeEdit(hwnd, kIdSearch, kSearchPill, 46.0f, 0, L"Search server...");
        g.EditNick = MakeEdit(hwnd, kIdNick, kNickPill, 16.0f, 0, L"Nickname");
        g.EditPass = MakeEdit(hwnd, kIdPass, kPassPill, 16.0f, ES_PASSWORD, L"Password (if required)");
        SetWindowTextW(g.EditNick, ReadIni(L"nick", L"").c_str());
        SetTimer(hwnd, kRefreshTimer, 30000, nullptr);
        RefreshAll();
        return 0;
    case WM_CTLCOLOREDIT:
        SetTextColor(reinterpret_cast<HDC>(wp), kTextRef);
        SetBkColor(reinterpret_cast<HDC>(wp), kFieldRef);
        return reinterpret_cast<LRESULT>(g.FieldBrush);
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE) Redraw();
        return 0;
    case WM_EDIT_ENTER:
        if (wp == kIdAddr) AddressGo();
        else if (wp == kIdPass) OnAction(ActConnect, 0);
        return 0;
    case WM_TIMER:
        if (wp == kRefreshTimer && !IsIconic(hwnd)) RefreshAll();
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
    case WM_NCHITTEST: {
        LRESULT r = DefWindowProcW(hwnd, msg, wp, lp);
        if (r == HTCLIENT) {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            if (pt.y < 84 && !HitAt(static_cast<float>(pt.x), static_cast<float>(pt.y))) return HTCAPTION;
        }
        return r;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && g.HoverAct != ActNone) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_MOUSEMOVE: {
        const Region* r = HitAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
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
        }
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        return 0;
    case WM_LBUTTONUP: {
        const Region* r = HitAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
        if (r) {
            const int a = r->Action, pa = r->Param; // copy: OnAction may repaint and rebuild the regions
            OnAction(a, pa);
        }
        return 0;
    }
    case WM_LAUNCH_DONE: {
        std::unique_ptr<std::string> result(reinterpret_cast<std::string*>(lp));
        g.Launching = false;
        if (result->empty()) SetStatus(L"Game started", false);
        else SetStatus(std::wstring(result->begin(), result->end()), true);
        return 0;
    }
    case WM_QUERY_DONE: {
        std::unique_ptr<QueryMsg> m(reinterpret_cast<QueryMsg*>(lp));
        ApplyQuery(*m);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, kRefreshTimer);
        SaveSettings();
        SaveServers();
        DeleteObject(g.EditFont);
        DeleteObject(g.FieldBrush);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show)
{
    SetProcessDPIAware(); // fixed 1280x720 device pixels, no DPI scaling

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &in, nullptr) != Gdiplus::Ok) return 1;
    CoInitialize(nullptr);
    if (!NetStartup()) return 1;

    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const fs::path dir = fs::path(exe).parent_path();
    g.IniPath = dir / L"launcher.ini";
    g.ServersPath = dir / L"servers.txt";
    g.GameDir = ReadIni(L"gamedir", dir.c_str());

    std::string contents;
    if (LoadTextFile(g.ServersPath, contents)) {
        for (const auto& s : ParseServerFile(contents)) {
            RuntimeServer r;
            r.Host = s.Host;
            r.Port = s.Port;
            r.Favorite = s.Favorite;
            g.Servers.push_back(std::move(r));
        }
    }

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"SampCustomLauncher";
    RegisterClassW(&wc);

    const int sx = (GetSystemMetrics(SM_CXSCREEN) - kW) / 2;
    const int sy = (GetSystemMetrics(SM_CYSCREEN) - kH) / 2;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"SA-MP Custom Launcher",
                                WS_POPUP | WS_MINIMIZEBOX | WS_CLIPCHILDREN, sx, sy, kW, kH,
                                nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    NetShutdown();
    CoUninitialize();
    Gdiplus::GdiplusShutdown(token);
    return static_cast<int>(m.wParam);
}
