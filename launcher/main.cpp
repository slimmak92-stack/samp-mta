#include "app.hpp"
#include "logo.hpp"

#include <commctrl.h>

#include <utility>

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show)
{
    using namespace app;
    // DPI awareness (per-monitor v2) and Common Controls 6 come from launcher.manifest.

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
    g.FontsDir = dir / L"fonts";
    g.GameDir = ReadIni(L"gamedir", dir.c_str());
    g.Fonts.Init(ReadIni(L"font", L""), g.FontsDir);
    logo::Load(inst); // false = the drawn fallback mark is used
    LoadSettings();
    RescanPlugins();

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

    HWND hwnd = CreateMainWindow(inst);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    NetShutdown();
    CoUninitialize();
    g.Fonts.Reset(); // GDI+ objects must go before GdiplusShutdown
    logo::Unload();
    Gdiplus::GdiplusShutdown(token);
    return static_cast<int>(m.wParam);
}
