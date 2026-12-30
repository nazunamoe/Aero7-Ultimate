// Native integration test: compile as a console EXE on a Windows desktop.
// Replace only the Windhawk host calls. All window, DWM and GDI calls are real.
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <algorithm>
#include <cwchar>

static void Wh_Log(const wchar_t *message, ...) {
    va_list args;
    va_start(args, message);
    vwprintf(message, args);
    va_end(args);
    wprintf(L"\n");
}
static int Wh_GetIntSetting(const wchar_t *key) {
    if (!wcscmp(key, L"glowStrength") || !wcscmp(key, L"reflection"))
        return 80;
    if (!wcscmp(key, L"borderOpacity")) return 12;
    if (!wcscmp(key, L"borderWidth"))
        return 7;
    return 1;
}
#include "../aero7-ultimate.wh.cpp"

static void Pump(int ms) {
    auto until = GetTickCount64() + ms;
    do {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    } while (GetTickCount64() < until);
}

struct Counts {
    DWORD tid;
    int visible;
};
static BOOL CALLBACK CountLayer(HWND hwnd, LPARAM data) {
    auto &c = *reinterpret_cast<Counts *>(data);
    if (GetWindowThreadProcessId(hwnd, nullptr) == c.tid && IsWindowVisible(hwnd) &&
        (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED))
        ++c.visible;
    return TRUE;
}
static bool HasLayers(DWORD tid, int expected) {
    expected *= 2;
    Counts counts{tid, 0};
    EnumWindows(CountLayer, reinterpret_cast<LPARAM>(&counts));
    wprintf(L"Visible layers %d, expected %d\n", counts.visible, expected);
    return counts.visible == expected;
}

static bool CheckButtons(HWND target, int expected) {
    RECT frame{};
    POINT client{};
    if (FAILED(DwmGetWindowAttribute(target, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) ||
        !ClientToScreen(target, &client))
        return false;
    POINT origin{frame.left + 1, frame.top + 1};
    auto buttons = ReadButtons(target, origin, frame.right - frame.left - 2, client.y - origin.y);
    int codes[] = {HTCLOSE, HTMAXBUTTON, HTMINBUTTON};
    for (int i = 0; i < 3; ++i) {
        RECT r = buttons.boxes[i];
        wprintf(L"Control %d bounds %ld,%ld to %ld,%ld\n", i, r.left, r.top, r.right, r.bottom);
        if (i >= expected) {
            if (r.right)
                return false;
            continue;
        }
        if (!r.right)
            return false;
        int y = origin.y + (r.top + r.bottom) / 2;
        for (int x = r.left - 1; x <= r.right; ++x) {
            LRESULT hit = SendMessageW(target, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, y));
            if (x == r.right && origin.x + x >= frame.right - 1)
                continue;
            if ((hit == codes[i]) != (x >= r.left && x < r.right))
                return false;
        }
    }
    return true;
}

static bool CheckStrip(HWND dialog, DWORD tid) {
    HWND layer = GetWindow(dialog, GW_HWNDPREV);
    HWND strip = GetWindow(layer, GW_HWNDPREV);
    if (!strip || GetWindowThreadProcessId(strip, nullptr) != tid ||
        GetWindowLongPtrW(strip, GWLP_WNDPROC) != reinterpret_cast<LONG_PTR>(Strip::Proc))
        return false;
    RECT r{};
    GetWindowRect(strip, &r);
    int width = r.right - r.left;
    wprintf(L"Compact close strip width %d\n", width);
    if (width < 47)
        return false;
    PostMessageW(strip, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(width / 2, 8));
    PostMessageW(strip, WM_LBUTTONUP, 0, MAKELPARAM(-10, 8));
    Pump(180);
    if (!IsWindow(dialog))
        return false;
    PostMessageW(strip, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(width / 2, 8));
    PostMessageW(strip, WM_LBUTTONUP, 0, MAKELPARAM(width / 2, 8));
    Pump(700);
    return !IsWindow(dialog);
}

static bool ClickControl(HWND target, DWORD tid, int index) {
    HWND layer = GetWindow(target, GW_HWNDPREV);
    HWND strip = GetWindow(layer, GW_HWNDPREV);
    if (!strip || GetWindowThreadProcessId(strip, nullptr) != tid ||
        GetWindowLongPtrW(strip, GWLP_WNDPROC) != reinterpret_cast<LONG_PTR>(Strip::Proc))
        return false;
    RECT r{};
    GetWindowRect(strip, &r);
    int width = r.right - r.left;
    int gap = IsZoomed(target) ? 0 : MulDiv(5, GetDpiForWindow(target), 96);
    int pair = width - gap - MulDiv(47, GetDpiForWindow(target), 96);
    if (pair < 20)
        return false;
    int x = index == 1 ? pair * 3 / 4 : pair / 4;
    PostMessageW(strip, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, 8));
    PostMessageW(strip, WM_LBUTTONUP, 0, MAKELPARAM(x, 8));
    Pump(900);
    wprintf(L"Command %d maximized=%d minimized=%d\n", index, IsZoomed(target), IsIconic(target));
    return true;
}

// Measure API-visible geometry only, not compositor or monitor latency.
static bool MeasureFollow(HWND target, DWORD tid) {
    HWND layer = GetWindow(target, GW_HWNDPREV);
    HWND strip = GetWindow(layer, GW_HWNDPREV);
    if (!strip || GetWindowThreadProcessId(strip, nullptr) != tid)
        return false;
    RECT start{}, glass{}, controls{};
    if (!GetWindowRect(target, &start) || !GetWindowRect(layer, &glass) ||
        !GetWindowRect(strip, &controls))
        return false;
    LARGE_INTEGER freq{}, begin{}, end{};
    QueryPerformanceFrequency(&freq);
    double samples[40]{};
    for (int i = 0; i < 40; ++i) {
        int dx = (i % 2 ? -1 : 1) * (i + 1), dy = i % 8;
        QueryPerformanceCounter(&begin);
        if (!SetWindowPos(target, nullptr, start.left + dx, start.top + dy, 0, 0,
                          SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE))
            return false;
        for (;;) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                DispatchMessageW(&msg);
            RECT a{}, b{};
            GetWindowRect(layer, &a);
            GetWindowRect(strip, &b);
            QueryPerformanceCounter(&end);
            samples[i] = 1000.0 * (end.QuadPart - begin.QuadPart) / freq.QuadPart;
            if (a.left == glass.left + dx && a.top == glass.top + dy &&
                b.left == controls.left + dx && b.top == controls.top + dy)
                break;
            if (samples[i] > 500)
                return false;
            SwitchToThread();
        }
    }
    std::sort(samples, samples + 40);
    wprintf(L"Geometry n=40 median=%.3fms p95=%.3fms max=%.3fms\n", (samples[19] + samples[20]) / 2,
            samples[37], samples[39]);
    SetWindowPos(target, nullptr, start.left, start.top, 0, 0,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE);
    Pump(150);
    return true;
}

static bool CheckGlow(HWND target) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = 480;
    info.bmiHeader.biHeight = -32;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return false;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto old = bmp ? SelectObject(dc, bmp) : nullptr;
    std::vector<unsigned char> glow;
    int count = 0;
    if (old) {
        CaptionMask(target, dc, static_cast<DWORD *>(bits), 480, 9, 360, 32, true, glow);
        for (auto alpha : glow)
            if (alpha > 10)
                ++count;
        SelectObject(dc, old);
    }
    if (bmp)
        DeleteObject(bmp);
    DeleteDC(dc);
    wprintf(L"Caption glow pixels %d\n", count);
    return count > 100;
}

int main(int argc, char **) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Aero7WindowTest";
    wc.lpfnWndProc = DefWindowProcW;
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&wc))
        return 1;
    auto create = [&](int x, DWORD style) {
        return CreateWindowExW(0, wc.lpszClassName, L"Aero7 test", style | WS_VISIBLE, x, 80, 470,
                               300, nullptr, nullptr, wc.hInstance, nullptr);
    };
    HWND a = create(50, WS_OVERLAPPEDWINDOW);
    HWND b = create(370, WS_CAPTION | WS_SYSMENU);
    if (!a || !b)
        return 2;
    DWORD before = 0, after = 0;
    HRESULT original = DwmGetWindowAttribute(a, 38, &before, sizeof(before));
    if (!Wh_ModInit())
        return 3;
    DWORD tid = GetThreadId(worker);
    Pump(1600);
    bool ok = HasLayers(tid, 2);
    ok &= CheckGlow(b);
    for (auto window : {a, b}) {
        RECT visible{}, overlay{};
        HWND above=GetWindow(window,GW_HWNDPREV);
        int side=MulDiv(7,GetDpiForWindow(window),96);
        ok &= SUCCEEDED(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,&visible,sizeof(visible))) &&
              GetWindowRect(above,&overlay) && overlay.left==visible.left-side &&
              overlay.right==visible.right+side && overlay.bottom==visible.bottom+side;
        wprintf(L"Outside frame distances %ld %ld %ld\n",visible.left-overlay.left,
                overlay.right-visible.right,overlay.bottom-visible.bottom);
        DWORD style = 0;
        HRESULT hr = DwmGetWindowAttribute(window, 38, &style, sizeof(style));
        if (SUCCEEDED(hr))
            ok &= style == 3;
        ok &= ULONG_PTR(GetPropW(window, L"Aero7Ultimate.Mode")) == 1;
    }
    ok &= CheckButtons(a, 3);
    ok &= CheckButtons(b, 1);
    ShowWindow(b, SW_HIDE);
    Pump(700);
    ok &= MeasureFollow(a, tid);
    ok &= ClickControl(a, tid, 1) && IsZoomed(a);
    ok &= HasLayers(tid, 1);
    ok &= CheckButtons(a, 3);
    ok &= ClickControl(a, tid, 1) && !IsZoomed(a);
    ok &= ClickControl(a, tid, 2) && IsIconic(a);
    ok &= HasLayers(tid, 0);
    ShowWindow(a, SW_RESTORE);
    ShowWindow(b, SW_SHOW);
    Pump(900);
    ok &= HasLayers(tid, 2);
    if (argc > 1)
        Pump(10000);
    ok &= CheckStrip(b, tid);
    ok &= HasLayers(tid, 1);
    Wh_ModUninit();
    ok &= HasLayers(tid, 0);
    for (auto window : {a, b})
        ok &= !GetPropW(window, L"Aero7Ultimate.Mode");
    if (SUCCEEDED(original))
        ok &= SUCCEEDED(DwmGetWindowAttribute(a, 38, &after, sizeof(after))) && before == after;
    if (IsWindow(b))
        DestroyWindow(b);
    DestroyWindow(a);
    return ok ? 0 : 4;
}
