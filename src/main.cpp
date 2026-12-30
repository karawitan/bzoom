// bzoom - macOS-style full-screen zoom for Windows.
//
// Built on the Windows Magnification API (Magnification.dll).
// 64-bit only: the API is not supported under WOW64.
//
// Controls (hotkeys):
//   Alt++ / Alt+wheel         start zoom / zoom in
//   Alt+-                     zoom out (while zoomed)
//   Alt+arrows                pan while zoomed (cursor follows the view)
//   Mouse move                viewport follows pointer (macOS continuous mode)
//   Two-finger swipe up/down  zoom in/out (while zoomed)
//   Pinch / Alt+wheel         zoom (Magic Utilities trackpad gesture)
//   Alt+wheel                 zoom in/out
//   Tilt wheel / h-swipe      pan horizontally (while zoomed)
//   Tray icon                 menu: zoom in/out/reset, exit

#define NOMINMAX
#include <windows.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "build_info.h"

// Magnification API is loaded dynamically so the project builds with any
// toolchain (MSVC, MinGW, clang-cl) without Magnification.lib/import libs.
typedef BOOL (WINAPI *MagInitialize_t)();
typedef BOOL (WINAPI *MagUninitialize_t)();
typedef BOOL (WINAPI *MagSetFullscreenTransform_t)(float, int, int);
typedef BOOL (WINAPI *MagSetInputTransform_t)(BOOL, RECT*, RECT*);

static HMODULE g_magDll = nullptr;
static MagInitialize_t pMagInitialize = nullptr;
static MagUninitialize_t pMagUninitialize = nullptr;
static MagSetFullscreenTransform_t pMagSetFullscreenTransform = nullptr;
static MagSetInputTransform_t pMagSetInputTransform = nullptr;

static bool LoadMagnification()
{
    g_magDll = LoadLibraryW(L"Magnification.dll");
    if (!g_magDll)
    {
        return false;
    }
    pMagInitialize = reinterpret_cast<MagInitialize_t>(
        GetProcAddress(g_magDll, "MagInitialize"));
    pMagUninitialize = reinterpret_cast<MagUninitialize_t>(
        GetProcAddress(g_magDll, "MagUninitialize"));
    pMagSetFullscreenTransform = reinterpret_cast<MagSetFullscreenTransform_t>(
        GetProcAddress(g_magDll, "MagSetFullscreenTransform"));
    pMagSetInputTransform = reinterpret_cast<MagSetInputTransform_t>(
        GetProcAddress(g_magDll, "MagSetInputTransform"));
    return pMagInitialize && pMagUninitialize &&
           pMagSetFullscreenTransform && pMagSetInputTransform;
}

static constexpr float kMinZoom = 1.0f;
static constexpr float kMaxZoom = 16.0f;
static constexpr float kZoomStep = 1.25f;
static constexpr UINT_PTR kPanTimer = 1;
static constexpr UINT_PTR kFollowTimer = 2;
static constexpr UINT kHotkeyZoomIn = 1;
static constexpr UINT kHotkeyZoomOut = 2;
static constexpr UINT kHotkeyPanLeft = 5;
static constexpr UINT kHotkeyPanRight = 6;
static constexpr UINT kHotkeyPanUp = 7;
static constexpr UINT kHotkeyPanDown = 8;
static constexpr UINT kHotkeyZoomInNumpad = 9;
static constexpr UINT kHotkeyZoomOutNumpad = 10;
static constexpr UINT kHotkeyZoomInShifted = 11;
static constexpr int kPanStep = 40;
static constexpr UINT kTrayCallback = WM_APP + 1;
static constexpr UINT kWheelZoom = WM_APP + 2;
static constexpr UINT kWheelPan = WM_APP + 3;
static constexpr UINT kTrayMenuReopen = WM_APP + 4;
static constexpr UINT kShowInformation = WM_APP + 5;
static constexpr UINT kMouseRemapDrain = WM_APP + 6;
static constexpr WPARAM kInfoAbout = 1;
static constexpr WPARAM kInfoVersion = 2;
static constexpr WPARAM kInfoUsage = 3;
static constexpr UINT kMenuZoomIn = 1001;
static constexpr UINT kMenuZoomOut = 1002;
static constexpr UINT kMenuZoomReset = 1003;
static constexpr UINT kMenuExit = 1004;
static constexpr int kSplashWidth = 500;
static constexpr int kSplashHeight = 340;
static constexpr int kAppIconResourceId = 1;
static constexpr wchar_t kAppUserModelId[] = L"kalou.bzoom";

static float g_zoom = 1.0f;
static float g_zoomTarget = 1.0f;
static int g_offsetX = 0;
static int g_offsetY = 0;
static int g_targetOffsetX = 0;
static int g_targetOffsetY = 0;
static HWND g_hwnd = nullptr;
static HWND g_splash = nullptr;
static NOTIFYICONDATAW g_nid{};
static bool g_trayAdded = false;
static bool g_zoomHotkeysRegistered = false;
static bool g_inputTransformActive = false;
static HHOOK g_mouseHook = nullptr;
static POINT g_trayMenuPoint{};

struct RemappedMouseEvent
{
    POINT pt;
};

static constexpr ULONG_PTR kInjectedMouseInfo = 0x627a6d01;
static RemappedMouseEvent g_mouseRemapPendingEvent{};
static bool g_mouseRemapPending = false;
static bool g_mouseRemapPosted = false;

static HICON LoadAppIcon(int width, int height)
{
    HICON icon = static_cast<HICON>(LoadImageW(
        GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kAppIconResourceId),
        IMAGE_ICON, width, height, LR_SHARED));
    if (!icon)
    {
        icon = static_cast<HICON>(LoadImageW(nullptr, MAKEINTRESOURCEW(32512),
                                             IMAGE_ICON, width, height, LR_SHARED));
    }
    return icon;
}

static HICON LoadLargeAppIcon()
{
    return LoadAppIcon(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
}

static HICON LoadSmallAppIcon()
{
    return LoadAppIcon(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
}

static int DesktopW() { return GetSystemMetrics(SM_CXSCREEN); }
static int DesktopH() { return GetSystemMetrics(SM_CYSCREEN); }

static std::wstring AsciiToWide(const char* text)
{
    std::wstring result;
    while (*text)
    {
        result.push_back(static_cast<wchar_t>(*text++));
    }
    return result;
}

static std::wstring BuildId()
{
    return AsciiToWide(BZOOM_BUILD_ID);
}

static void ShowAboutDialog()
{
    MessageBoxW(nullptr,
                L"bzoom\n"
                L"macOS-style full-screen zoom for Windows\n\n"
                L"Copyright (c) 2026 Olivier KALOUDOFF",
                L"About bzoom", MB_ICONINFORMATION | MB_TOPMOST);
}

static void ShowVersionDialog()
{
    const std::wstring text = L"bzoom version " + BuildId() + L"\nBuilt " +
                              AsciiToWide(__DATE__) + L" " + AsciiToWide(__TIME__);
    MessageBoxW(nullptr, text.c_str(), L"bzoom version", MB_ICONINFORMATION | MB_TOPMOST);
}

static void ShowUsageDialog()
{
    MessageBoxW(nullptr,
                L"Alt++ / Alt+wheel - start zoom / zoom in\n"
                L"Alt+- / Alt+wheel - zoom out while zoomed\n"
                L"Alt+arrows - pan while zoomed\n"
                L"Mouse move - viewport follows pointer while zoomed\n"
                L"Pinch / Alt+wheel - zoom\n\n"
                L"Right-click the tray icon for zoom, reset, and exit.\n"
                L"Click the quickstart card to minimize it.",
                L"bzoom usage", MB_ICONINFORMATION | MB_TOPMOST);
}

static void ShowInformationDialog(WPARAM command)
{
    switch (command)
    {
    case kInfoAbout:   ShowAboutDialog(); break;
    case kInfoVersion: ShowVersionDialog(); break;
    case kInfoUsage:   ShowUsageDialog(); break;
    }
}

static bool HandleInformationCommand(LPWSTR commandLine)
{
    while (*commandLine == L' ' || *commandLine == L'\t')
    {
        ++commandLine;
    }
    wchar_t* end = commandLine + lstrlenW(commandLine);
    while (end > commandLine && (end[-1] == L' ' || end[-1] == L'\t'))
    {
        *--end = L'\0';
    }

    WPARAM command = 0;
    if (lstrcmpiW(commandLine, L"--about") == 0)
    {
        command = kInfoAbout;
    }
    else if (lstrcmpiW(commandLine, L"--version") == 0)
    {
        command = kInfoVersion;
    }
    else if (lstrcmpiW(commandLine, L"--usage") == 0)
    {
        command = kInfoUsage;
    }
    if (!command)
    {
        return false;
    }

    HWND runtime = FindWindowExW(HWND_MESSAGE, nullptr, L"bzoomWindow", L"bzoom");
    if (runtime && PostMessageW(runtime, kShowInformation, command, 0))
    {
        return true;
    }

    ShowInformationDialog(command);
    return true;
}

// Zoom-out/pan keys are registered only while magnification is active.
// At 100% they remain available to browsers, Explorer, Excel, and other
// applications; Alt++ and Alt+wheel can still enter zoom.
static void UnregisterZoomHotkeys()
{
    if (!g_zoomHotkeysRegistered)
    {
        return;
    }
    UnregisterHotKey(g_hwnd, kHotkeyZoomOut);
    UnregisterHotKey(g_hwnd, kHotkeyZoomOutNumpad);
    UnregisterHotKey(g_hwnd, kHotkeyPanLeft);
    UnregisterHotKey(g_hwnd, kHotkeyPanRight);
    UnregisterHotKey(g_hwnd, kHotkeyPanUp);
    UnregisterHotKey(g_hwnd, kHotkeyPanDown);
    g_zoomHotkeysRegistered = false;
}

static bool RegisterZoomHotkeys()
{
    if (g_zoomHotkeysRegistered)
    {
        return true;
    }

    struct Hotkey
    {
        UINT id;
        UINT modifiers;
        UINT key;
    };
    constexpr Hotkey hotkeys[] = {
        { kHotkeyZoomOut,       MOD_ALT, VK_OEM_MINUS },
        { kHotkeyZoomOutNumpad, MOD_ALT, VK_SUBTRACT  },
        { kHotkeyPanLeft,       MOD_ALT, VK_LEFT      },
        { kHotkeyPanRight,      MOD_ALT, VK_RIGHT     },
        { kHotkeyPanUp,         MOD_ALT, VK_UP        },
        { kHotkeyPanDown,       MOD_ALT, VK_DOWN      },
    };

    for (const Hotkey& hotkey : hotkeys)
    {
        if (!RegisterHotKey(g_hwnd, hotkey.id, hotkey.modifiers, hotkey.key))
        {
            // Avoid leaving a partial registration behind if another app
            // already owns one of these combinations.
            for (const Hotkey& cleanup : hotkeys)
            {
                UnregisterHotKey(g_hwnd, cleanup.id);
            }
            return false;
        }
    }
    g_zoomHotkeysRegistered = true;
    return true;
}

static void SyncZoomHotkeys()
{
    if (g_zoomTarget > 1.0f || g_zoom > 1.0f)
    {
        RegisterZoomHotkeys();
    }
    else
    {
        UnregisterZoomHotkeys();
    }
}

static void VisibleSize(float zoom, int* w, int* h)
{
    *w = static_cast<int>(DesktopW() / zoom);
    *h = static_cast<int>(DesktopH() / zoom);
}

static void ClampOffsets()
{
    int vw, vh;
    VisibleSize(g_zoomTarget, &vw, &vh);
    const int maxX = std::max(0, DesktopW() - vw);
    const int maxY = std::max(0, DesktopH() - vh);
    g_targetOffsetX = std::clamp(g_targetOffsetX, 0, maxX);
    g_targetOffsetY = std::clamp(g_targetOffsetY, 0, maxY);
}

// Apply the current animated zoom/offset to the screen.
static bool ApplyZoom()
{
    const int vw = static_cast<int>(DesktopW() / g_zoom);
    const int vh = static_cast<int>(DesktopH() / g_zoom);

    if (!pMagSetFullscreenTransform(g_zoom, g_offsetX, g_offsetY))
    {
        return false;
    }

    // Required from Windows 10 1703: route input in the magnified
    // view back to the real screen coordinates. This needs
    // UIAccess; when unavailable the mouse hook below performs the mapping.
    RECT source{ g_offsetX, g_offsetY,
                 g_offsetX + vw, g_offsetY + vh };
    RECT dest{ 0, 0, DesktopW(), DesktopH() };
    g_inputTransformActive =
        pMagSetInputTransform(g_zoom > 1.0f, &source, &dest) != FALSE &&
        g_zoom > 1.0f;
    return true;
}

// Zoom by factor, keeping the desktop point under the cursor stable.
static void ZoomBy(float factor)
{
    const float prevZoom = g_zoomTarget;
    g_zoomTarget = std::clamp(g_zoomTarget * factor, kMinZoom, kMaxZoom);
    if (g_zoomTarget == prevZoom)
    {
        return;
    }

    if (g_zoomTarget > 1.0f && prevZoom > 1.0f)
    {
        POINT cursor{};
        GetCursorPos(&cursor);

        const float oldW = DesktopW() / prevZoom;
        const float oldH = DesktopH() / prevZoom;
        const float newW = DesktopW() / g_zoomTarget;
        const float newH = DesktopH() / g_zoomTarget;

        const float relX = static_cast<float>(cursor.x - g_targetOffsetX) / oldW;
        const float relY = static_cast<float>(cursor.y - g_targetOffsetY) / oldH;

        g_targetOffsetX = static_cast<int>(cursor.x - relX * newW + 0.5f);
        g_targetOffsetY = static_cast<int>(cursor.y - relY * newH + 0.5f);
    }
    else if (g_zoomTarget == 1.0f)
    {
        g_targetOffsetX = 0;
        g_targetOffsetY = 0;
    }
    else if (prevZoom <= 1.0f)
    {
        // Zooming in from 100%: center the view on the cursor.
        POINT cursor{};
        GetCursorPos(&cursor);
        int vw, vh;
        VisibleSize(g_zoomTarget, &vw, &vh);
        g_targetOffsetX = cursor.x - vw / 2;
        g_targetOffsetY = cursor.y - vh / 2;
    }

    ClampOffsets();
    SetTimer(g_hwnd, kPanTimer, 16, nullptr); // ensure animation runs
    SyncZoomHotkeys();
}

static void ZoomReset()
{
    g_zoomTarget = 1.0f;
    g_targetOffsetX = 0;
    g_targetOffsetY = 0;
    SetTimer(g_hwnd, kPanTimer, 16, nullptr);
    SyncZoomHotkeys();
}

static void PanBy(int dx, int dy)
{
    if (g_zoomTarget <= 1.0f)
    {
        return;
    }
    g_targetOffsetX += dx;
    g_targetOffsetY += dy;
    ClampOffsets();
    SetTimer(g_hwnd, kPanTimer, 16, nullptr);
}

// Keep the magnified viewport centered on the pointer — macOS "screen
// image moves continuously with pointer" behavior. Once the view hits a
// desktop edge the offset clamps, so the pointer can still reach every
// screen corner. PanAndFollow keeps working because it moves the cursor
// itself, which the next poll picks up consistently.
static void FollowCursor()
{
    if (g_zoomTarget <= 1.0f)
    {
        return;
    }
    POINT cursor{};
    GetCursorPos(&cursor);
    int vw, vh;
    VisibleSize(g_zoomTarget, &vw, &vh);
    const int nx = cursor.x - vw / 2;
    const int ny = cursor.y - vh / 2;
    if (nx == g_targetOffsetX && ny == g_targetOffsetY)
    {
        return;
    }
    g_targetOffsetX = nx;
    g_targetOffsetY = ny;
    ClampOffsets();
    SetTimer(g_hwnd, kPanTimer, 16, nullptr);
}

// Pan and move the cursor with the view so the pointer travels along.
static void PanAndFollow(int dx, int dy)
{
    if (g_zoomTarget <= 1.0f)
    {
        return;
    }
    POINT cursor{};
    GetCursorPos(&cursor);
    SetCursorPos(cursor.x + static_cast<int>(dx * g_zoom),
                 cursor.y + static_cast<int>(dy * g_zoom));
    PanBy(dx, dy);
}

// Convert wheel deltas into zoom steps (shared by pinch and swipe).
static void WheelZoom(short delta)
{
    static short accumulated = 0;
    accumulated += delta;
    const float step = 1.10f;
    while (accumulated >= WHEEL_DELTA)
    {
        ZoomBy(step);
        accumulated -= WHEEL_DELTA;
    }
    while (accumulated <= -WHEEL_DELTA)
    {
        ZoomBy(1.0f / step);
        accumulated += WHEEL_DELTA;
    }
}

static bool QueueRemappedMouse(POINT pt)
{
    g_mouseRemapPendingEvent = { pt };
    g_mouseRemapPending = true;
    if (!g_mouseRemapPosted)
    {
        if (!PostMessageW(g_hwnd, kMouseRemapDrain, 0, 0))
        {
            g_mouseRemapPending = false;
            return false;
        }
        g_mouseRemapPosted = true;
    }
    return true;
}

static POINT MapDisplayToDesktop(POINT pt)
{
    const float zoom = std::max(g_zoom, 1.0f);
    const int vw = std::max(1, static_cast<int>(DesktopW() / zoom));
    const int vh = std::max(1, static_cast<int>(DesktopH() / zoom));
    const double scaleX = static_cast<double>(DesktopW()) / vw;
    const double scaleY = static_cast<double>(DesktopH()) / vh;
    const int x = static_cast<int>(std::lround(g_offsetX + pt.x / scaleX));
    const int y = static_cast<int>(std::lround(g_offsetY + pt.y / scaleY));
    return { std::clamp(x, 0, DesktopW() - 1),
             std::clamp(y, 0, DesktopH() - 1) };
}

static void FillAbsoluteMouseInput(INPUT& input, POINT pt, DWORD flags)
{
    const double sx = 65535.0 / std::max(1, DesktopW() - 1);
    const double sy = 65535.0 / std::max(1, DesktopH() - 1);
    input.type = INPUT_MOUSE;
    input.mi.dx = static_cast<LONG>(std::lround(pt.x * sx));
    input.mi.dy = static_cast<LONG>(std::lround(pt.y * sy));
    input.mi.dwFlags = flags | MOUSEEVENTF_ABSOLUTE;
    input.mi.dwExtraInfo = kInjectedMouseInfo;
}

static void InjectRemappedMouse(const RemappedMouseEvent& event)
{
    INPUT input{};
    FillAbsoluteMouseInput(input, event.pt, MOUSEEVENTF_MOVE);
    SendInput(1, &input, sizeof(input));
}

static void DrainRemappedMouse()
{
    while (g_mouseRemapPending)
    {
        const RemappedMouseEvent event = g_mouseRemapPendingEvent;
        g_mouseRemapPending = false;
        InjectRemappedMouse(event);
    }
    g_mouseRemapPosted = false;
}

// Global wheel hook. Alt+wheel always zooms; a plain wheel
// (two-finger swipe) zooms only while magnified so normal scrolling
// still works at 100%. Swallowed events never reach the focused app.
static LRESULT CALLBACK LowLevelMouseProc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HC_ACTION)
    {
        const auto* hookEvent = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        if (hookEvent->dwExtraInfo == kInjectedMouseInfo)
        {
            return CallNextHookEx(g_mouseHook, code, wParam, lParam);
        }
        if (!g_inputTransformActive && g_zoom > 1.0f &&
            wParam == WM_MOUSEMOVE &&
            QueueRemappedMouse(MapDisplayToDesktop(hookEvent->pt)))
        {
            return 1;
        }
    }
    if (code == HC_ACTION && wParam == WM_MOUSEWHEEL)
    {
        const auto* m = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (alt || g_zoomTarget > 1.0f)
        {
            PostMessageW(g_hwnd, kWheelZoom,
                         GET_WHEEL_DELTA_WPARAM(m->mouseData), 0);
            return 1;
        }
    }
    // Tilt wheel / trackpad horizontal swipe pans sideways while zoomed;
    // at 100% the events pass through to the focused app as usual.
    if (code == HC_ACTION && wParam == WM_MOUSEHWHEEL &&
        g_zoomTarget > 1.0f)
    {
        const auto* m = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        PostMessageW(g_hwnd, kWheelPan,
                     GET_WHEEL_DELTA_WPARAM(m->mouseData), 0);
        return 1;
    }
    return CallNextHookEx(g_mouseHook, code, wParam, lParam);
}

static int EaseOffset(int current, int target, float ease)
{
    const int delta = target - current;
    if (delta == 0)
    {
        return current;
    }
    int step = static_cast<int>(delta * ease);
    if (step == 0)
    {
        step = delta > 0 ? 1 : -1;
    }
    return current + step;
}

// Smooth animation: ease current transform toward target each frame.
static void Animate()
{
    constexpr float kEase = 0.35f;
    bool done = true;

    if (std::fabs(g_zoom - g_zoomTarget) > 0.001f)
    {
        g_zoom += (g_zoomTarget - g_zoom) * kEase;
        if (std::fabs(g_zoom - g_zoomTarget) <= 0.001f)
        {
            g_zoom = g_zoomTarget;
        }
        done = false;
    }
    if (g_offsetX != g_targetOffsetX)
    {
        g_offsetX = EaseOffset(g_offsetX, g_targetOffsetX, kEase);
        if (std::abs(g_targetOffsetX - g_offsetX) <= 1)
        {
            g_offsetX = g_targetOffsetX;
        }
        done = false;
    }
    if (g_offsetY != g_targetOffsetY)
    {
        g_offsetY = EaseOffset(g_offsetY, g_targetOffsetY, kEase);
        if (std::abs(g_targetOffsetY - g_offsetY) <= 1)
        {
            g_offsetY = g_targetOffsetY;
        }
        done = false;
    }

    if (!done)
    {
        ApplyZoom();
    }
    else
    {
        KillTimer(g_hwnd, kPanTimer);
    }
    SyncZoomHotkeys();
}

static void UpdateTrayTip()
{
    if (!g_trayAdded)
    {
        return;
    }
    wchar_t tip[64];
    swprintf_s(tip, L"bzoom - %.0f%%", g_zoom * 100.0f);
    wcsncpy_s(g_nid.szTip, tip, _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

static void AddTrayIcon()
{
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = kTrayCallback;
    g_nid.hIcon = LoadSmallAppIcon();
    wcscpy_s(g_nid.szTip, L"bzoom");
    g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE;
}

static void ShowTrayMenuAt(int x, int y)
{
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kMenuZoomIn, L"Zoom In\tAlt++");
    AppendMenuW(menu, MF_STRING, kMenuZoomOut, L"Zoom Out\tAlt+-");
    AppendMenuW(menu, MF_STRING, kMenuZoomReset, L"Reset 100%");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit");

    SetForegroundWindow(g_hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, x, y, 0, g_hwnd, nullptr);
    DestroyMenu(menu);
}

static void ShowTrayMenu()
{
    GetCursorPos(&g_trayMenuPoint);
    ShowTrayMenuAt(g_trayMenuPoint.x, g_trayMenuPoint.y);
}

static HRESULT CreateJumpListTask(PCWSTR arguments, PCWSTR title, IShellLinkW** result)
{
    *result = nullptr;
    wchar_t appPath[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, appPath, ARRAYSIZE(appPath)))
    {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    IShellLinkW* link = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&link));
    if (FAILED(hr))
    {
        return hr;
    }

    hr = link->SetPath(appPath);
    if (SUCCEEDED(hr))
    {
        hr = link->SetArguments(arguments);
    }
    if (SUCCEEDED(hr))
    {
        hr = link->SetIconLocation(appPath, 0);
    }
    if (SUCCEEDED(hr))
    {
        IPropertyStore* store = nullptr;
        hr = link->QueryInterface(IID_PPV_ARGS(&store));
        if (SUCCEEDED(hr))
        {
            PROPVARIANT titleValue;
            hr = InitPropVariantFromString(title, &titleValue);
            if (SUCCEEDED(hr))
            {
                hr = store->SetValue(PKEY_Title, titleValue);
                if (SUCCEEDED(hr))
                {
                    hr = store->Commit();
                }
                PropVariantClear(&titleValue);
            }
            store->Release();
        }
    }

    if (SUCCEEDED(hr))
    {
        *result = link;
    }
    else
    {
        link->Release();
    }
    return hr;
}

static HRESULT AddJumpListTask(IObjectCollection* tasks, PCWSTR arguments, PCWSTR title)
{
    IShellLinkW* link = nullptr;
    HRESULT hr = CreateJumpListTask(arguments, title, &link);
    if (FAILED(hr))
    {
        return hr;
    }
    hr = tasks->AddObject(link);
    link->Release();
    return hr;
}

static void ConfigureTaskbarJumpList()
{
    ICustomDestinationList* destinationList = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_DestinationList, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&destinationList));
    if (FAILED(hr))
    {
        return;
    }

    hr = destinationList->SetAppID(kAppUserModelId);
    UINT minSlots = 0;
    IObjectArray* removed = nullptr;
    if (SUCCEEDED(hr))
    {
        hr = destinationList->BeginList(&minSlots, IID_PPV_ARGS(&removed));
    }
    if (removed)
    {
        removed->Release();
    }

    if (SUCCEEDED(hr))
    {
        IObjectCollection* tasks = nullptr;
        hr = CoCreateInstance(CLSID_EnumerableObjectCollection, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&tasks));
        if (SUCCEEDED(hr))
        {
            hr = AddJumpListTask(tasks, L"--about", L"About");
            if (SUCCEEDED(hr))
            {
                hr = AddJumpListTask(tasks, L"--version", L"Version");
            }
            if (SUCCEEDED(hr))
            {
                hr = AddJumpListTask(tasks, L"--usage", L"Usage");
            }
            if (SUCCEEDED(hr))
            {
                IObjectArray* taskArray = nullptr;
                hr = tasks->QueryInterface(IID_PPV_ARGS(&taskArray));
                if (SUCCEEDED(hr))
                {
                    hr = destinationList->AddUserTasks(taskArray);
                    taskArray->Release();
                }
            }
            tasks->Release();
        }
    }

    if (SUCCEEDED(hr))
    {
        destinationList->CommitList();
    }
    destinationList->Release();
}

static HFONT SplashFont(int height, int weight)
{
    return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
}

static void PaintSplash(HWND hwnd)
{
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);

    HBRUSH background = CreateSolidBrush(RGB(17, 24, 39));
    HBRUSH accentBrush = CreateSolidBrush(RGB(59, 130, 246));
    FillRect(hdc, &rc, background);

    RECT stripe{ 0, 0, rc.right, 6 };
    FillRect(hdc, &stripe, accentBrush);

    HFONT titleFont = SplashFont(30, FW_SEMIBOLD);
    HFONT sectionFont = SplashFont(13, FW_SEMIBOLD);
    HFONT bodyFont = SplashFont(16, FW_NORMAL);
    HFONT smallFont = SplashFont(13, FW_NORMAL);

    SetBkMode(hdc, TRANSPARENT);
    int y = 24;
    auto drawLine = [&](HFONT font, COLORREF color, int height, const wchar_t* text) {
        RECT line{ 32, y, rc.right - 32, y + height };
        SelectObject(hdc, font);
        SetTextColor(hdc, color);
        DrawTextW(hdc, text, -1, &line, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        y += height;
    };

    drawLine(titleFont, RGB(248, 250, 252), 40, L"bzoom");
    drawLine(bodyFont, RGB(148, 163, 184), 25, L"macOS-style full-screen zoom");
    const std::wstring buildLine = L"build " + BuildId();
    drawLine(smallFont, RGB(100, 116, 139), 18, buildLine.c_str());
    y += 10;
    drawLine(sectionFont, RGB(96, 165, 250), 22, L"QUICK START");

    auto drawShortcut = [&](const wchar_t* keys, const wchar_t* action) {
        RECT keyRect{ 32, y, 205, y + 24 };
        RECT actionRect{ 215, y, rc.right - 32, y + 24 };
        SelectObject(hdc, bodyFont);
        SetTextColor(hdc, RGB(147, 197, 253));
        DrawTextW(hdc, keys, -1, &keyRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SetTextColor(hdc, RGB(226, 232, 240));
        DrawTextW(hdc, action, -1, &actionRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        y += 24;
    };

    drawShortcut(L"Alt++ / Alt+wheel", L"start zoom / zoom in");
    drawShortcut(L"Alt+- / wheel", L"zoom out while zoomed");
    drawShortcut(L"Alt+arrows", L"pan while zoomed");
    drawShortcut(L"Mouse move", L"viewport follows pointer");
    drawShortcut(L"Pinch / Alt+wheel", L"zoom");
    drawShortcut(L"Tray icon", L"menu / reset / exit");
    y += 12;
    drawLine(smallFont, RGB(148, 163, 184), 22, L"Click anywhere to minimize");

    SelectObject(hdc, GetStockObject(SYSTEM_FONT));
    DeleteObject(titleFont);
    DeleteObject(sectionFont);
    DeleteObject(bodyFont);
    DeleteObject(smallFont);
    DeleteObject(background);
    DeleteObject(accentBrush);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK SplashWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_CLOSE:
        ShowWindow(hwnd, SW_MINIMIZE);
        return 0;

    case WM_PAINT:
        PaintSplash(hwnd);
        return 0;

    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_NCLBUTTONDOWN:
    case WM_NCRBUTTONDOWN:
    case WM_NCMBUTTONDOWN:
        ShowWindow(hwnd, SW_MINIMIZE);
        return 0;

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE)
        {
            ShowWindow(hwnd, SW_MINIMIZE);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);

    case WM_NCDESTROY:
        if (g_splash == hwnd)
        {
            g_splash = nullptr;
        }
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

static void ShowSplash(HINSTANCE hInstance)
{
    constexpr wchar_t className[] = L"bzoomSplash";
    WNDCLASSW existing{};
    if (!GetClassInfoW(hInstance, className, &existing))
    {
        WNDCLASSW wc{};
        wc.lpfnWndProc = SplashWndProc;
        wc.hInstance = hInstance;
        wc.lpszClassName = className;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hIcon = LoadLargeAppIcon();
        RegisterClassW(&wc);
    }

    const int x = (DesktopW() - kSplashWidth) / 2;
    const int y = (DesktopH() - kSplashHeight) / 2;
    g_splash = CreateWindowExW(WS_EX_TOPMOST,
                               className, L"bzoom quick start", WS_POPUP,
                               x, y, kSplashWidth, kSplashHeight,
                               nullptr, nullptr, hInstance, nullptr);
    if (!g_splash)
    {
        return;
    }

    HRGN region = CreateRoundRectRgn(0, 0, kSplashWidth + 1, kSplashHeight + 1, 18, 18);
    if (region)
    {
        if (!SetWindowRgn(g_splash, region, TRUE))
        {
            DeleteObject(region);
        }
    }
    ShowWindow(g_splash, SW_SHOW);
    SetWindowPos(g_splash, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(g_splash);
    UpdateWindow(g_splash);
}

static void Cleanup()
{
    UnregisterZoomHotkeys();
    UnregisterHotKey(g_hwnd, kHotkeyZoomIn);
    UnregisterHotKey(g_hwnd, kHotkeyZoomInShifted);
    UnregisterHotKey(g_hwnd, kHotkeyZoomInNumpad);
    if (g_splash)
    {
        DestroyWindow(g_splash);
    }
    if (g_trayAdded)
    {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_trayAdded = false;
    }
    if (g_mouseHook)
    {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
    }
    pMagSetInputTransform(FALSE, nullptr, nullptr);
    g_inputTransformActive = false;
    pMagSetFullscreenTransform(1.0f, 0, 0);
    pMagUninitialize();
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_HOTKEY:
        switch (wParam)
        {
        case kHotkeyZoomIn:
        case kHotkeyZoomInShifted:
        case kHotkeyZoomInNumpad:  ZoomBy(kZoomStep); break;
        case kHotkeyZoomOut:
        case kHotkeyZoomOutNumpad: ZoomBy(1.0f / kZoomStep); break;
        case kHotkeyPanLeft:  PanAndFollow(-kPanStep, 0); break;
        case kHotkeyPanRight: PanAndFollow(kPanStep, 0); break;
        case kHotkeyPanUp:    PanAndFollow(0, -kPanStep); break;
        case kHotkeyPanDown:  PanAndFollow(0, kPanStep); break;
        }
        UpdateTrayTip();
        return 0;

    case WM_TIMER:
        if (wParam == kPanTimer)
        {
            Animate();
        }
        else if (wParam == kFollowTimer)
        {
            FollowCursor();
        }
        return 0;

    case kWheelZoom:
        WheelZoom(static_cast<short>(wParam));
        UpdateTrayTip();
        return 0;

    case kWheelPan:
        // Wheel delta is in screen-orientation units; positive = right.
        PanBy(static_cast<short>(wParam) / 3, 0);
        return 0;

    case kMouseRemapDrain:
        DrainRemappedMouse();
        return 0;

    case kTrayMenuReopen:
        ShowTrayMenuAt(g_trayMenuPoint.x, g_trayMenuPoint.y);
        return 0;

    case kShowInformation:
        ShowInformationDialog(wParam);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case kMenuZoomIn:
            ZoomBy(kZoomStep);
            PostMessageW(hwnd, kTrayMenuReopen, 0, 0);
            break;
        case kMenuZoomOut:
            ZoomBy(1.0f / kZoomStep);
            PostMessageW(hwnd, kTrayMenuReopen, 0, 0);
            break;
        case kMenuZoomReset: ZoomReset(); break;
        case kMenuExit:      DestroyWindow(hwnd); break;
        }
        UpdateTrayTip();
        return 0;

    case kTrayCallback:
        if (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_CONTEXTMENU)
        {
            ShowTrayMenu();
        }
        return 0;

    case WM_DESTROY:
        Cleanup();
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR commandLine, int)
{
    SetCurrentProcessExplicitAppUserModelID(kAppUserModelId);
    if (HandleInformationCommand(commandLine))
    {
        return 0;
    }

    HANDLE singleInstanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\bzoom.single-instance");
    if (!singleInstanceMutex)
    {
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(singleInstanceMutex);
        return 0;
    }

    if (!LoadMagnification() || !pMagInitialize())
    {
        MessageBoxW(nullptr, L"Magnification API unavailable - is another magnifier running?",
                    L"bzoom", MB_ICONERROR);
        return 1;
    }

    // Apply a neutral 1.0x transform so the API owns the screen pipeline.
    pMagSetFullscreenTransform(1.0f, 0, 0);

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"bzoomWindow";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadLargeAppIcon();
    RegisterClassW(&wc);

    // Message-only window: receives hotkeys, timers, tray callbacks.
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"bzoom",
                             0, 0, 0, 0, 0,
                             HWND_MESSAGE, nullptr, hInstance, nullptr);
    if (!g_hwnd)
    {
        pMagUninitialize();
        return 1;
    }

    RegisterHotKey(g_hwnd, kHotkeyZoomIn, MOD_ALT, VK_OEM_PLUS);
    RegisterHotKey(g_hwnd, kHotkeyZoomInShifted, MOD_ALT | MOD_SHIFT, VK_OEM_PLUS);
    RegisterHotKey(g_hwnd, kHotkeyZoomInNumpad, MOD_ALT, VK_ADD);

    g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc,
                                    nullptr, 0);

    // Pointer-follow polling (~60fps while zoomed).
    SetTimer(g_hwnd, kFollowTimer, 16, nullptr);

    AddTrayIcon();
    UpdateTrayTip();
    ShowSplash(hInstance);

    const bool comInitialized =
        SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    if (comInitialized)
    {
        ConfigureTaskbarJumpList();
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (comInitialized)
    {
        CoUninitialize();
    }
    return static_cast<int>(msg.wParam);
}
