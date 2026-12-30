// ==WindhawkMod==
// @id              aero7-ultimate
// @name            Aero7 Ultimate
// @description     Windows 7 inspired caption colors for Windows 11 (winver preview)
// @version         0.1.0-alpha.2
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
    {35, RGB(0, 90, 170), L"Aero7Ultimate.Caption"},
    {36, RGB(255, 255, 255), L"Aero7Ultimate.Text"},
};

BOOL CALLBACK Visit(HWND window, LPARAM restore) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    if (!restore && (!IsWindowVisible(window) ||
        (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION))
        return TRUE;

    constexpr DWORD mask = 0x01000000;
    constexpr COLORREF systemDefault = 0xFFFFFFFF;
    bool changed = false;
    for (const auto& tint : palette) {
        HANDLE saved = GetPropW(window, tint.backup);
        if ((restore && !saved) || (!restore && saved)) continue;

        COLORREF current = systemDefault;
        HRESULT read = DwmGetWindowAttribute(window, tint.attribute,
                                             &current, sizeof(current));
        COLORREF target = tint.color;
        if (restore) {
            RemovePropW(window, tint.backup);
            if (SUCCEEDED(read) && current != tint.color) continue;
            target = DWORD(reinterpret_cast<ULONG_PTR>(saved)) ^ mask;
        } else {
            if (SUCCEEDED(read) && current == target) continue;
            COLORREF original = FAILED(read) ? systemDefault : current;
            if (!SetPropW(window, tint.backup,
                          reinterpret_cast<HANDLE>(ULONG_PTR(original ^ mask)))) {
                Wh_Log(L"Aero7 backup failed attr=%lu error=%lu", tint.attribute, GetLastError());
                continue;
            }
        }
        HRESULT write = DwmSetWindowAttribute(window, tint.attribute,
                                              &target, sizeof(target));
        Wh_Log(L"Aero7 hwnd=%p restore=%ld attr=%lu get=0x%08lX set=0x%08lX",
               (void*)window, (long)restore, tint.attribute, (DWORD)read, (DWORD)write);
        if (FAILED(write)) {
            if (!restore) RemovePropW(window, tint.backup);
        } else {
            changed = true;
        }
    }
    if (changed) RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    return TRUE;
}

DWORD WINAPI Watch(void*) {
    unsigned scans = 0;
    do {
        EnumWindows(Visit, FALSE);
        if (++scans == 5) Wh_Log(L"Aero7 completed five window scans");
    } while (WaitForSingleObject(stopEvent, 500) == WAIT_TIMEOUT);
    return 0;
}
}

BOOL Wh_ModInit() {
    Wh_Log(L"Aero7 alpha.2 init pid=%lu", GetCurrentProcessId());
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
