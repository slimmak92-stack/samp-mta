#pragma once
// Shared state and the functions the launcher's parts call on each other.
//   app.cpp     state, settings, queries, launching, actions
//   pages.cpp   painting of every page and of the window chrome
//   window.cpp  window procedure, resize / DPI handling, edit controls
//   main.cpp    entry point
#include "gfx.hpp"
#include "theme.hpp"

#include <atomic>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "launch.hpp"
#include "plugins.hpp"
#include "query.hpp"
#include "store.hpp"

namespace app {

namespace fs = std::filesystem;
using namespace theme;
using gfx::Painter;

constexpr UINT WM_LAUNCH_DONE = WM_APP + 1;
constexpr UINT WM_QUERY_DONE = WM_APP + 2;
constexpr UINT WM_EDIT_ENTER = WM_APP + 3;
constexpr int kIdAddr = 101, kIdSearch = 102, kIdNick = 103, kIdPass = 104;
constexpr UINT_PTR kRefreshTimer = 1;
constexpr UINT_PTR kToastTimer = 2;

enum class Page { Home, Servers, Detail, Settings };

enum Act {
    ActNone = 0, ActNavHome, ActNavServers, ActNavFavs, ActClose, ActMinimize, ActMaximize, ActBack, ActSettings,
    ActRefresh, ActAddrGo, ActAddrFav, ActFilter, ActRowOpen, ActRowHeart, ActConnect, ActDetailHeart,
    ActRemove, ActDetailRefresh, ActBrowse, ActFeature, ActFeatureConnect, ActPillAdd,
    ActPluginMode, ActToggleMoon, ActToggleMod, ActRescan, ActToggleMoonFile, ActToggleModFile,
    ActToggleHighPrio, ActCycleFps, ActToggleMulticore, ActToggleDirectMode, ActToggleAudioProxy, ActToggleHeadMove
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
    HICON IconBig = nullptr, IconSmall = nullptr;
    fs::path IniPath, ServersPath, FontsDir;
    std::wstring GameDir;
    gfx::FontSet Fonts;
    PluginOptions Plug;
    PluginInventory Inv;
    std::vector<RuntimeServer> Servers;
    Page Cur = Page::Home, Prev = Page::Home;
    bool FavsOnly = false, OnlyOnline = false;
    int DetailIdx = -1;
    std::string LastKey; // "host:port" of the server launched last, saved in launcher.ini
    float Scroll = 0.0f, MaxScroll = 0.0f;
    int MoonScroll = 0, ModScroll = 0;
    bool HighPriority = false;
    int FpsLimit = 90;
    bool Multicore = true;
    bool DirectMode = false;
    bool AudioProxyOff = false;
    bool DisableHeadMove = false;
    std::vector<Region> Regions; // logical coordinates
    int HoverAct = 0, HoverParam = 0;
    std::wstring Status = L"Ready";
    bool StatusErr = false, Launching = false, RemoveArmed = false;
    ULONGLONG StatusUntil = 0; // toast visible while GetTickCount64() < StatusUntil
    // canvas -> client mapping, recomputed on every resize
    float Scale = 1.0f, OffX = 0.0f, OffY = 0.0f;
    int ClientW = kW, ClientH = kH;
};
extern App g;

// ---- app.cpp
std::wstring Widen(const std::string& s);
std::wstring Lower(std::wstring s);
std::wstring Clip(const std::wstring& s, std::size_t n);
std::wstring GetText(HWND h);
std::wstring NickText();
void AppendLog(const std::wstring& line);
std::wstring NameOf(const RuntimeServer& s);
int PlayersOf(const RuntimeServer& s);
bool ValidIdx(int i);
void Redraw();
void SetStatus(std::wstring t, bool err);
std::wstring ReadIni(const wchar_t* key, const wchar_t* def, const wchar_t* section = L"launcher");
void LoadSettings();
void SaveSettings();
void SaveServers();
std::vector<int> BuildVisible();
std::vector<int> TopServers(std::size_t limit);
int FindServer(const std::string& key); // index of a saved server, -1 if absent
int HeroIdx();                          // last played server if it is still saved, else the busiest one, else -1
void Reg(const RectF& r, int act, int param = 0);
const Region* HitAt(float x, float y);
bool Hot(int act, int param = 0);
void RefreshAll();
void ApplyQuery(const QueryMsg& m);
void SetPage(Page p);
void ApplyEdits();
void RescanPlugins();
void OnAction(int act, int param);

// ---- window.cpp
HWND CreateMainWindow(HINSTANCE inst);
void ToggleMaximize();
void LayoutEdits();

// ---- pages.cpp
void PaintScene(Painter& p);

} // namespace app
