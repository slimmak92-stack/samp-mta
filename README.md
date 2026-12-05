# samp-mta launcher

A launcher for SA-MP 0.3.7 DL R1 styled after the MTA:RG launcher: navy UI with a crimson accent, icon rail, top nav, a "PLAY"
hero card, live server queries, favorites, and MoonLoader / ModLoader support. Windows 10 and 11, x86.

The logo is `assets/logo.png`, embedded in the exe. Replace the file and rebuild to change it; `python assets/make_icon.py` rebuilds the
.exe icon from it.

## Build

    cmake -S . -B build -A Win32
    cmake --build build --config Release
    ctest --test-dir build -C Release

Output: `build/Release/launcher.exe` and `samp_ext.dll`. Put both next to each other; the launcher asks for the GTA folder
on first use (Settings).

## Window

Borderless window with minimize / maximize / close buttons, drag the header to move, double-click it to maximize, drag the
edges to resize (16:9 locked). The UI is drawn on a 1280x720 canvas that scales to the window, per-monitor DPI aware.

## Fonts

Order: `font=` from `launcher.ini` -> Segoe UI Variable Text (Windows 11) -> Segoe UI (Windows 10). To use another font,
drop its `.ttf` / `.otf` into a `fonts` folder next to `launcher.exe` and set `font=<family name>` under `[launcher]`.

## MoonLoader / ModLoader

Both are ASI plugins. Settings -> Plugins shows what the launcher found in the game folder and lets you choose:

| Mode   | Behaviour |
|--------|-----------|
| Auto   | An ASI loader (dinput8.dll, vorbisFile.dll, ... containing ".asi") loads the plugins. If none is found, the launcher injects `moonloader.asi` and `modloader.asi` after `samp.dll` and `samp_ext.dll`. |
| Inject | The launcher always injects the enabled plugins itself. |
| Off    | The launcher injects nothing. |

The toggles choose which plugins the launcher injects. File names are an assumption (see `launcher/plugins.hpp`), every
injected file must be a 32-bit DLL, and each launch logs what it decided to `launcher.log`.

## Layout

    launcher/app.cpp      state, settings, queries, launching, actions
    launcher/pages.cpp    every page and the window chrome
    launcher/window.cpp   window procedure, resize / DPI, edit controls
    launcher/gfx.hpp      GDI+ painter, icons, font selection
    launcher/theme.hpp    palette and layout
    launcher/logo.hpp     logo picture (embedded resource), fallback mark, window icon
    launcher/plugins.*    MoonLoader / ModLoader detection and policy (pure)
    launcher/launch.*     process start and DLL injection
    assets/logo.png       the logo; assets/make_icon.py turns it into assets/launcher.ico
