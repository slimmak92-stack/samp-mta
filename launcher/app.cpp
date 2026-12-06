#include "app.hpp"

#include <shlobj.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <thread>
#include <utility>

namespace app {

App g;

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

std::wstring ReadIni(const wchar_t* key, const wchar_t* def, const wchar_t* section)
{
    wchar_t buf[1024]{};
    GetPrivateProfileStringW(section, key, def, buf, 1024, g.IniPath.c_str());
    return buf;
}

fs::path SampCfgPath()
{
    wchar_t docs[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_MYDOCUMENTS, nullptr, 0, docs))) {
        return fs::path(docs) / L"GTA San Andreas User Files" / L"SAMP" / L"sa-mp.cfg";
    }
    return {};
}

void LoadSampCfg()
{
    const fs::path p = SampCfgPath();
    if (p.empty()) return;
    std::ifstream in(p);
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
        while (!v.empty() && (v.back() == '\r' || v.back() == ' ' || v.back() == '\t')) v.pop_back();
        if (k == "fpslimit") {
            try { g.FpsLimit = std::clamp(std::stoi(v), 20, 300); } catch (...) {}
        } else if (k == "multicore") g.Multicore = (v != "0");
        else if (k == "directmode") g.DirectMode = (v == "1");
        else if (k == "audioproxyoff") g.AudioProxyOff = (v == "1");
        else if (k == "disableheadmove") g.DisableHeadMove = (v == "1");
    }
}

void SaveSampCfg()
{
    const fs::path p = SampCfgPath();
    if (p.empty()) return;
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::vector<std::string> lines;
    {
        std::ifstream in(p);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t eq = line.find('=');
            std::string k = eq == std::string::npos ? "" : line.substr(0, eq);
            while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
            if (k == "fpslimit" || k == "multicore" || k == "directmode" || k == "audioproxyoff" || k == "disableheadmove") continue;
            if (!line.empty()) lines.push_back(line);
        }
    }
    lines.push_back("fpslimit=" + std::to_string(g.FpsLimit));
    lines.push_back("multicore=" + std::string(g.Multicore ? "1" : "0"));
    lines.push_back("directmode=" + std::string(g.DirectMode ? "1" : "0"));
    lines.push_back("audioproxyoff=" + std::string(g.AudioProxyOff ? "1" : "0"));
    lines.push_back("disableheadmove=" + std::string(g.DisableHeadMove ? "1" : "0"));
    std::ofstream out(p, std::ios::trunc);
    for (const auto& l : lines) out << l << "\n";
}

void LoadSettings()
{
    std::string mode;
    const std::wstring w = ReadIni(L"mode", L"auto", L"plugins");
    WideToAscii(w, mode); // a non-ASCII value simply fails to parse and the default stays
    g.Plug.Mode = ParseLoadMode(mode, LoadMode::Auto);
    g.Plug.MoonLoader = ReadIni(L"moonloader", L"1", L"plugins") != L"0";
    g.Plug.ModLoader = ReadIni(L"modloader", L"1", L"plugins") != L"0";
    g.HighPriority = ReadIni(L"highprio", L"0") == L"1";
    std::string last;
    if (WideToAscii(ReadIni(L"last", L""), last)) g.LastKey = last;
    LoadSampCfg();
}

void RescanPlugins()
{
    g.Inv = ScanGameDir(fs::path(g.GameDir));
    Redraw();
}

void SaveSettings()
{
    WritePrivateProfileStringW(L"launcher", L"nick", NickText().c_str(), g.IniPath.c_str());
    WritePrivateProfileStringW(L"launcher", L"gamedir", g.GameDir.c_str(), g.IniPath.c_str());
    const char* mode = LoadModeName(g.Plug.Mode);
    WritePrivateProfileStringW(L"plugins", L"mode", std::wstring(mode, mode + std::strlen(mode)).c_str(), g.IniPath.c_str());
    WritePrivateProfileStringW(L"plugins", L"moonloader", g.Plug.MoonLoader ? L"1" : L"0", g.IniPath.c_str());
    WritePrivateProfileStringW(L"plugins", L"modloader", g.Plug.ModLoader ? L"1" : L"0", g.IniPath.c_str());
    WritePrivateProfileStringW(L"launcher", L"last", Widen(g.LastKey).c_str(), g.IniPath.c_str());
    WritePrivateProfileStringW(L"launcher", L"highprio", g.HighPriority ? L"1" : L"0", g.IniPath.c_str());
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

int FindServer(const std::string& key)
{
    const auto parsed = ParseAddress(key);
    if (!parsed) return -1;
    for (int i = 0; i < static_cast<int>(g.Servers.size()); ++i)
        if (SameServer(g.Servers[i], *parsed)) return i;
    return -1;
}

int HeroIdx()
{
    if (const int last = FindServer(g.LastKey); last >= 0) return last;
    const auto top = TopServers(1);
    return top.empty() ? -1 : top[0];
}

// ---------------------------------------------------------------- regions / hover
void Reg(const RectF& r, int act, int param) { g.Regions.push_back(Region{ r, act, param }); }

const Region* HitAt(float x, float y)
{
    for (auto it = g.Regions.rbegin(); it != g.Regions.rend(); ++it)
        if (it->R.Contains(x, y)) return &*it;
    return nullptr;
}

bool Hot(int act, int param) { return g.HoverAct == act && g.HoverParam == param; }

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
    RescanPlugins(); // the folder may have changed since the last look
    const InjectPlan plan = PlanAsiInjection(g.Inv, g.Plug);
    for (const auto& asi : plan.Asi) req.Plugins.push_back(asi); // MoonLoader / ModLoader go in after SA-MP
    req.Host.assign(s.Host.begin(), s.Host.end()); // host is validated ASCII by ParseAddress
    req.Port = std::to_wstring(s.Port);
    req.Nickname = nick;
    req.Password = password;
    req.HighPriority = g.HighPriority;

    if (auto why = ValidateRequest(req); !why.empty()) {
        SetStatus(std::wstring(why.begin(), why.end()), true);
        return;
    }
    g.LastKey = FormatAddress(s);
    SaveSettings();
    g.Launching = true;
    HWND hwnd = g.Hwnd;
    std::thread([hwnd, req = std::move(req), notes = plan.Notes] {
        for (const auto& n : notes) AppendLog(Widen(n));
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
    SaveServers();
    SetPage(Page::Servers);
}

void AddressGo()
{
    std::string ascii;
    const auto parsed = WideToAscii(GetText(g.EditAddr), ascii) ? ParseAddress(ascii) : std::nullopt;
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
    std::string ascii;
    const auto parsed = WideToAscii(GetText(g.EditAddr), ascii) ? ParseAddress(ascii) : std::nullopt;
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
        RescanPlugins();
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
    case ActMaximize: ToggleMaximize(); break;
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
    case ActPillAdd: g.FavsOnly = false; SetPage(Page::Servers); SetFocus(g.EditAddr); break;
    case ActPluginMode:
        g.Plug.Mode = param == 1 ? LoadMode::Inject : param == 2 ? LoadMode::Off : LoadMode::Auto;
        SaveSettings();
        Redraw();
        break;
    case ActToggleMoon: g.Plug.MoonLoader = !g.Plug.MoonLoader; SaveSettings(); Redraw(); break;
    case ActToggleMoonFile:
        if (param >= 0 && static_cast<size_t>(param) < g.Inv.MoonFiles.size()) {
            TogglePluginFile(g.Inv.MoonFiles[static_cast<size_t>(param)]);
            RescanPlugins();
            Redraw();
        }
        break;
    case ActToggleModFile:
        if (param >= 0 && static_cast<size_t>(param) < g.Inv.ModFiles.size()) {
            TogglePluginFile(g.Inv.ModFiles[static_cast<size_t>(param)]);
            RescanPlugins();
            Redraw();
        }
        break;
    case ActToggleMod: g.Plug.ModLoader = !g.Plug.ModLoader; SaveSettings(); Redraw(); break;
    case ActToggleHighPrio: g.HighPriority = !g.HighPriority; SaveSettings(); Redraw(); break;
    case ActCycleFps: {
        static constexpr int kFps[] = { 60, 90, 144, 200 };
        int next = kFps[0];
        for (int i = 0; i < 4; ++i) {
            if (g.FpsLimit == kFps[i]) { next = kFps[(i + 1) % 4]; break; }
        }
        g.FpsLimit = next;
        SaveSampCfg();
        Redraw();
        break;
    }
    case ActToggleMulticore: g.Multicore = !g.Multicore; SaveSampCfg(); Redraw(); break;
    case ActToggleDirectMode: g.DirectMode = !g.DirectMode; SaveSampCfg(); Redraw(); break;
    case ActToggleAudioProxy: g.AudioProxyOff = !g.AudioProxyOff; SaveSampCfg(); Redraw(); break;
    case ActToggleHeadMove: g.DisableHeadMove = !g.DisableHeadMove; SaveSampCfg(); Redraw(); break;
    case ActRescan: RescanPlugins(); SetStatus(L"Game folder rescanned", false); break;
    default: break;
    }
}

} // namespace app
