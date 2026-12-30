# bzoom

macOS-style full-screen zoom for Windows, built on the native
[Windows Magnification API](https://learn.microsoft.com/en-us/windows/win32/winauto/magapi/magapi-intro).

- 64-bit only (the Magnification API is not supported under WOW64)
- Requires Windows 8+ for full-screen magnification
- No installer, no dependencies beyond the Windows SDK — single `bzoom.exe`
- Runs as a single instance per Windows session
- Remaps mouse input into the magnified coordinate space when the native UIAccess input transform is unavailable
- Shows a quickstart card on startup and keeps a taskbar icon available while running
- Uses an embedded application icon in the taskbar, tray, and startup card
- Adds About, Version, and Usage tasks to the taskbar jump list

## Controls

| Action | Input |
| --- | --- |
| Start zoom / zoom in | `Alt++` / `Alt+Wheel` |
| Zoom out (while zoomed) | `Alt+-` / `Alt+Numpad-` / `Alt+Wheel` |
| Pan (cursor follows view, while zoomed) | `Alt` + arrow keys |
| Viewport follows pointer | Mouse move (while zoomed, ~60fps) |
| Show/minimize quickstart | Click the bzoom taskbar icon or card |
| Reset to 100% | Tray menu |
| Zoom in/out (trackpad) | two-finger swipe up/down (while zoomed) |
| Zoom (pinch gesture) | `Alt` + wheel / pinch |
| About / version / usage | Right-click bzoom taskbar icon |
| Menu / exit | Right-click tray icon |

`Alt++` and `Alt+Wheel` start zoom immediately. Alt-based zoom-out and pan hotkeys are registered only while zoomed, so they do not capture browser, Explorer, or application shortcuts at 100%. Tray-menu zoom commands reopen the menu after each click for efficient repeated zoom steps.

## Build

Visual Studio 2022+ or Build Tools for Visual Studio:

```bat
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Output: `build\Release\bzoom.exe`

CI builds regenerate `src/build_info.h` with `ci/Write-BuildInfo.ps1` so the
splash screen, Version dialog, packaged `build.txt`, and Windows file metadata
carry the same build identity. The rolling prerelease keeps a stable asset
name; inspect one of those fields to compare exact builds. Ad-hoc local builds
use the fallback `0.1.0-dev.local` unless the script is run first.

Build identities use `0.1.0-dev.<commit-count>.g<short-sha>` for development
builds, for example `0.1.0-dev.21.g5e63769`; version tags use the release
version, for example `0.1.0`.

Or directly with `cl` (no extra libs needed — Magnification.dll is
loaded at runtime):

```bat
rc /nologo /i src /fo bzoom.res src\bzoom.rc
cl /std:c++20 /EHsc /W4 /O2 src\main.cpp bzoom.res /Fe:bzoom.exe /link user32.lib gdi32.lib shell32.lib ole32.lib propsys.lib shlwapi.lib uuid.lib
```

Cross-compile from Linux:

```bash
x86_64-w64-mingw32-windres -I src src/bzoom.rc -O coff -o bzoom.res
x86_64-w64-mingw32-g++ -std=c++20 -O2 -municode -mwindows \
    src/main.cpp bzoom.res -o bzoom.exe -luser32 -lgdi32 -lshell32 -lole32 -lpropsys -lshlwapi -luuid -static
```

## Roadmap

- [ ] Multi-monitor (virtual-screen) viewport
- [ ] `WC_MAGNIFIER` lens window (macOS "Window Zoom" style)
- [ ] UI Automation focus/caret tracking ("Follow Focus")
- [ ] Color effects via `MagSetFullscreenColorEffect` (grayscale/invert)
- [ ] Settings persistence (zoom range, smoothing, follow mode)
