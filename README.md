# bzoom

macOS-style full-screen zoom for Windows, built on the native
[Windows Magnification API](https://learn.microsoft.com/en-us/windows/win32/winauto/magapi/magapi-intro).

- 64-bit only (the Magnification API is not supported under WOW64)
- Requires Windows 8+ for full-screen magnification
- No installer, no dependencies beyond the Windows SDK — single `bzoom.exe`
- Runs as a single instance per Windows session
- Shows a click-to-dismiss quickstart card on startup
- Uses an embedded application icon in the tray and startup card

## Controls

| Action | Input |
| --- | --- |
| Zoom in (while zoomed) | `Alt+=` / `Alt++` |
| Zoom out (while zoomed) | `Alt+-` |
| Pan (cursor follows view, while zoomed) | `Alt` + arrow keys |
| Viewport follows pointer | Mouse move (while zoomed, ~60fps) |
| Reset to 100% | `Ctrl+Alt+0` |
| Toggle zoom | `Ctrl+Alt+Z` or left-click tray icon |
| Zoom in/out (trackpad) | two-finger swipe up/down (while zoomed) |
| Zoom (pinch gesture) | `Alt` + wheel / pinch |
| Menu / exit | Right-click tray icon |

Alt-based zoom and pan hotkeys are registered only while zoomed, so they do not capture browser, Explorer, or application shortcuts at 100%.

## Build

Visual Studio 2022+ or Build Tools for Visual Studio:

```bat
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Output: `build\Release\bzoom.exe`

Or directly with `cl` (no extra libs needed — Magnification.dll is
loaded at runtime):

```bat
rc /nologo /i src /fo bzoom.res src\bzoom.rc
cl /std:c++20 /EHsc /W4 /O2 /DUNICODE /D_UNICODE src\main.cpp bzoom.res /Fe:bzoom.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib
```

Cross-compile from Linux:

```bash
x86_64-w64-mingw32-windres -I src src/bzoom.rc -O coff -o bzoom.res
x86_64-w64-mingw32-g++ -std=c++20 -O2 -municode -mwindows \
    src/main.cpp bzoom.res -o bzoom.exe -luser32 -lgdi32 -lshell32 -static
```

## Roadmap

- [ ] Multi-monitor (virtual-screen) viewport
- [ ] `WC_MAGNIFIER` lens window (macOS "Window Zoom" style)
- [ ] UI Automation focus/caret tracking ("Follow Focus")
- [ ] Color effects via `MagSetFullscreenColorEffect` (grayscale/invert)
- [ ] Settings persistence (zoom range, smoothing, follow mode)
