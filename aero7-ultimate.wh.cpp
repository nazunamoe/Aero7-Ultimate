// ==WindhawkMod==
// @id              aero7-ultimate
// @name            Aero7 Ultimate
// @description     Windows 7 inspired caption colors for Windows 11 (winver preview)
// @version         0.1.0-alpha.1
// @github          https://github.com/nazunamoe/Aero7-Ultimate
// @include         winver.exe
// @compilerOptions -ldwmapi -luser32
// ==/WindhawkMod==

#include <windows.h>
#include <dwmapi.h>

namespace {
HANDLE stopEvent;
HANDLE worker;

struct Tint {
    DWORD attribute;
    COLORREF color;
    LPCWSTR backup;
};

// Windows 11 DWMWA_BORDER_COLOR, CAPTION_COLOR and TEXT_COLOR.
constexpr Tint palette[] = {
    {34, RGB(91, 145, 187), L"Aero7Ultimate.Border"},
    {35, RGB(178, 215, 244), L"Aero7Ultimate.Caption"},
    {36, RGB(10, 28, 48), L"Aero7Ultimate.Text"},
};

BOOL CALLBACK Visit(HWND window, LPARAM restore) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    if (!restore && (!IsWindowVisible(window) ||
        (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION))
        return TRUE;

    for (const auto& tint : palette) {
        HANDLE saved = GetPropW(window, tint.backup);
        if (!restore && saved) continue;
        if (restore && !saved) continue;
        COLORREF current;
        if (FAILED(DwmGetWindowAttribute(window, tint.attribute,
                                         &current, sizeof(current)))) continue;
        // Invert the low bit of the high byte so black and DWM defaults
        // both have non-null property values.
        constexpr DWORD mask = 0x01000000;
        if (restore) {
            COLORREF original = DWORD(reinterpret_cast<ULONG_PTR>(saved)) ^ mask;
            if (current == tint.color)
                DwmSetWindowAttribute(window, tint.attribute, &original, sizeof(original));
            RemovePropW(window, tint.backup);
        } else if (current != tint.color &&
                   SetPropW(window, tint.backup,
                            reinterpret_cast<HANDLE>(ULONG_PTR(current ^ mask)))) {
            if (FAILED(DwmSetWindowAttribute(window, tint.attribute,
                                              &tint.color, sizeof(tint.color))))
                RemovePropW(window, tint.backup);
        }
    }
    return TRUE;
}

DWORD WINAPI Watch(void*) {
    do {
        EnumWindows(Visit, FALSE);
    } while (WaitForSingleObject(stopEvent, 500) == WAIT_TIMEOUT);
    return 0;
}
}

BOOL Wh_ModInit() {
    stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent) return FALSE;
    worker = CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr);
    if (!worker) CloseHandle(stopEvent);
    return worker != nullptr;
}

void Wh_ModUninit() {
    SetEvent(stopEvent);
    WaitForSingleObject(worker, INFINITE);
    EnumWindows(Visit, TRUE);
    CloseHandle(worker);
    CloseHandle(stopEvent);
}
