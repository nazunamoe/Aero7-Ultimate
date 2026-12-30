// ==WindhawkMod==
// @id              aero7-ultimate
// @name            Aero7 Ultimate
// @description     Acrylic title bar for Windows 11 22H2+ (winver preview)
// @version         0.2.0
// @github          https://github.com/nazunamoe/Aero7-Ultimate
// @include         winver.exe
// @compilerOptions -ldwmapi -luser32
// ==/WindhawkMod==

// ==WindhawkModSettings==
/*
- glass: true
  $name: Acrylic title bar
  $name:ko-KR: 아크릴 제목 표시줄
  $description: Disable to use a solid blue caption.
*/
// ==/WindhawkModSettings==

#include <windows.h>
#include <dwmapi.h>
#include <initializer_list>

namespace {
HANDLE stopEvent;
HANDLE worker;

bool useGlass;
constexpr DWORD systemColor = 0xFFFFFFFF;
struct Attribute {
    DWORD id;
    DWORD target;
    DWORD fallback;
    LPCWSTR key;
};

// DWMWA_SYSTEMBACKDROP_TYPE: DWMSBT_TRANSIENTWINDOW (Desktop Acrylic).
// Leave the native caption and text colors alone so DWM can show the material.
constexpr Attribute acrylic{38, 3, 0, L"Aero7Ultimate.Backdrop"};
constexpr Attribute border{34, RGB(91, 145, 187), systemColor, L"Aero7Ultimate.Border"};
constexpr Attribute caption{35, RGB(0, 90, 170), systemColor, L"Aero7Ultimate.Caption"};
constexpr Attribute textColor{36, RGB(255, 255, 255), systemColor, L"Aero7Ultimate.Text"};

bool SetAttribute(HWND window, const Attribute& attr, bool restore, bool& changed) {
    // Encode black and DWMSBT_AUTO as non-null window properties.
    constexpr DWORD mask = 0x01000000;
    HANDLE saved = GetPropW(window, attr.key);
    if (saved && !restore) return true;
    if (!saved && restore) return true;

    DWORD current = attr.fallback;
    HRESULT read = DwmGetWindowAttribute(window, attr.id, &current, sizeof(current));
    DWORD target = attr.target;
    if (restore) {
        if (SUCCEEDED(read) && current != attr.target) {
            RemovePropW(window, attr.key);
            return true;
        }
        target = DWORD(reinterpret_cast<ULONG_PTR>(saved)) ^ mask;
    } else {
        if (SUCCEEDED(read) && current == target) return true;
        DWORD original = FAILED(read) ? attr.fallback : current;
        if (!SetPropW(window, attr.key, reinterpret_cast<HANDLE>(ULONG_PTR(original ^ mask)))) {
            DWORD error = GetLastError();
            Wh_Log(L"Aero7 backup failed attr=%lu error=%lu", attr.id, error);
            return false;
        }
    }
    HRESULT write = DwmSetWindowAttribute(window, attr.id, &target, sizeof(target));
    Wh_Log(L"Aero7 restore=%d attr=%lu target=%lu get=0x%08lX set=0x%08lX",
           int(restore), attr.id, target, DWORD(read), DWORD(write));
    if (restore || FAILED(write)) RemovePropW(window, attr.key);
    if (SUCCEEDED(write)) changed = true;
    return SUCCEEDED(write);
}

BOOL CALLBACK Visit(HWND window, LPARAM restore) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    if (!restore && (!IsWindowVisible(window) ||
        (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION))
        return TRUE;

    constexpr LPCWSTR modeKey = L"Aero7Ultimate.Mode";
    bool changed = false;
    if (restore) {
        RemovePropW(window, modeKey);
        for (const auto& attr : {acrylic, border, caption, textColor})
            SetAttribute(window, attr, true, changed);
    } else {
        if (GetPropW(window, modeKey)) return TRUE;
        HIGHCONTRASTW contrast{};
        contrast.cbSize = sizeof(contrast);
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0)
            && (contrast.dwFlags & HCF_HIGHCONTRASTON)) return TRUE;
        bool glass = useGlass && SetAttribute(window, acrylic, false, changed);
        if (!glass && SetAttribute(window, caption, false, changed)) {
            if (!SetAttribute(window, textColor, false, changed))
                SetAttribute(window, caption, true, changed);
        }
        SetAttribute(window, border, false, changed);
        SetPropW(window, modeKey, reinterpret_cast<HANDLE>(ULONG_PTR(glass ? 1 : 2)));
        Wh_Log(L"Aero7 mode=%s", glass ? L"acrylic" : L"solid");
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
    Wh_Log(L"Aero7 0.2.0 init pid=%lu", GetCurrentProcessId());
    useGlass = Wh_GetIntSetting(L"glass") != 0;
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

BOOL Wh_ModSettingsChanged(BOOL* reload) {
    *reload = TRUE;
    return TRUE;
}
