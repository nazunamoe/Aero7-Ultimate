// ==WindhawkMod==
// @id              aero7-ultimate
// @name            Aero7 Ultimate
// @description     Acrylic title bar for Windows 11 22H2+ (winver preview)
// @version         0.2.7
// @github          https://github.com/nazunamoe/Aero7-Ultimate
// @include         winver.exe
// @compilerOptions -ldwmapi -luser32 -lgdi32
// ==/WindhawkMod==

// ==WindhawkModSettings==
/*
- glass: true
  $name: Acrylic title bar
  $name:ko-KR: 아크릴 제목 표시줄
  $description: Disable to use a solid gray caption.
- closeBevel: true
  $name: Glass close button
  $name:ko-KR: 닫기 버튼 유리 윤곽선
- borderWidth: 7
  $name: Glass border width (0-10)
  $name:ko-KR: 유리 테두리 두께 (0-10)
  $description: Set to 0 to keep only the native border.
- reflection: 80
  $name: Glass reflection (0-100)
  $name:ko-KR: 유리 반사광 (0-100)
  $description: Set to 0 to hide caption highlights.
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
constexpr Attribute border{34, RGB(150, 150, 150), systemColor, L"Aero7Ultimate.Border"};
constexpr Attribute caption{35, RGB(76, 76, 76), systemColor, L"Aero7Ultimate.Caption"};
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

int intensity;

// Premultiplied BGRA for UpdateLayeredWindow. Soften over native text and X.
DWORD GlassPixel(int x, int y, int w, int h, int power) {
    auto ease = [](double t) {
        if (t <= 0) return 0.0;
        if (t >= 1) return 1.0;
        return t*t*(3 - 2*t);
    };
    double u = (x + 0.5) / w;
    double v = (y + 0.5) / h;
    double diagonal = u + 0.72 * (y - h*0.5) / w;
    auto glow = [&](double center, double spread) {
        double d = (diagonal - center) / spread;
        return ease(1 - (d < 0 ? -d : d));
    };
    int edge = x < w - 1 - x ? x : w - 1 - x;
    int radius = h / 4;
    if (edge < radius && y < radius &&
        (radius-edge)*(radius-edge) + (radius-y)*(radius-y) > radius*radius) return 0;
    // Broad, feathered highlights with continuous falloff across the caption.
    double light = 125 * (1-ease(v/0.49)) + 45 * ease((v-0.51)/0.49)
                 + 66 * glow(0.32, 0.145) + 34 * glow(0.73, 0.19);
    double coverage = ease((u-0.09)/0.27) * ease((w-x-0.8*h)/(3.3*h));
    // No base tint. Premultiplied white has R = G = B = alpha.
    double opacity = light * 0.56 * (0.36 + 0.64 * coverage);
    if (y == 0 || edge == 0) opacity = 125;
    DWORD alpha = DWORD(opacity * power / 100 + 0.5);
    return alpha * 0x01010101u;
}

int borderWidth;
bool closeBevel;

// Add only a translucent rim and gloss. Windows still draws the glyph,
// handles hover/press, and owns the entire hit target.
DWORD ButtonPixel(int x, int y, int width, int height, DWORD underneath) {
    if (x < 0 || x >= width || y < 0 || y >= height) return underneath;
    int edge = x < width-1-x ? x : width-1-x;
    int bottom = height-1-y;
    int radius = height/6;
    int depth = edge < bottom ? edge : bottom;
    if (edge < radius && bottom < radius) {
        int a = radius-edge, b = radius-bottom;
        int dist = a*a + b*b;
        if (dist > radius*radius) return underneath;
        depth = dist > (radius-1)*(radius-1) ? 0 : 1;
    }
    if (!depth) return 0x920F0F0F;
    if (depth == 1 || !y) return 0x98989898;
    if (y < height*2/5) return DWORD(70-120*y/height)*0x01010101u;
    return 0x18040404;
}


// Stay inside the visible winver rectangle. The caption is the upper rail;
// the inset line below it joins the left, right and bottom bevels.
DWORD FramePixel(int x, int y, int w, int h, int side, int title, int power) {
    int dx = x < w-1-x ? x : w-1-x;
    int bottom = h-1-y;
    if (y < title) {
        if (side && y == title-1 && dx >= side) return 0x99999999;
        return power ? GlassPixel(x,y,w,title,power) : 0;
    }
    if (!side) return 0;
    int d = dx < bottom ? dx : bottom;
    if (d >= side)
        return y == title ? 0x93151515 : 0;
    int radius = title/4;
    if (dx < radius && bottom < radius) {
        int a = radius-dx, b = radius-bottom;
        if (a*a+b*b > radius*radius) return 0;
    }
    if (d == side-1) return 0x93151515;
    if (d == 0 || d == side-2) return 0xCBCBCBCB;
    int shade = 136 + 48*d/side + 18*(h-y)/h;
    return 0x71000000u | DWORD(shade*113/255)*0x010101u;
}

// DWMWA_CAPTION_BUTTON_BOUNDS can include unused space on a dialog.
// Probe the native HTCLOSE region on layout changes only, in screen pixels.
template<typename Hit>
RECT CloseBounds(int w, int h, Hit hit) {
    if (h < 16 || w <= 4*h) return {};
    const int cx = w-h/2, cy = h/2;
    if (!hit(cx,cy)) return {};
    auto lastInside = [&](int inside, int outside, bool horizontal) {
        while (outside-inside > 1 || inside-outside > 1) {
            int mid = (inside+outside)/2;
            if (horizontal ? hit(mid,cy) : hit(cx,mid)) inside = mid;
            else outside = mid;
        }
        return inside;
    };
    RECT result{lastInside(cx,w-3*h-1,true), lastInside(cy,-1,false),
                lastInside(cx,w,true)+1, lastInside(cy,h,false)+1};
    int width = result.right-result.left;
    if (width < h/2 || width > 2*h || result.bottom-result.top < h/2)
        return {};
    return result;
}

bool PaintGlass(HWND target, HWND layer, POINT pos, int w, int h, int side, int title) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = bmp ? SelectObject(dc, bmp) : nullptr;
    bool ok = false;
    if (old) {
        auto pixels = static_cast<DWORD*>(bits);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                pixels[y*w+x] = FramePixel(x, y, w, h, side, title, intensity);
        if (closeBevel && title >= 16 && w > 4*title &&
            !(GetWindowLongPtrW(target, GWL_STYLE) & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) &&
            !(GetWindowLongPtrW(target, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)) {
            bool valid = true;
            auto hit = [&](int x, int y) {
                int sx = pos.x+x, sy = pos.y+y;
                DWORD_PTR code = 0;
                if (!valid || sx < -32768 || sx > 32767 || sy < -32768 || sy > 32767 ||
                    !SendMessageTimeoutW(target, WM_NCHITTEST, 0, MAKELPARAM(sx,sy),
                                         SMTO_ABORTIFHUNG | SMTO_BLOCK, 30, &code)) {
                    valid = false;
                    return false;
                }
                return code == HTCLOSE;
            };
            RECT button = CloseBounds(w, title, hit);
            RECT current{};
            if (valid && button.right && SUCCEEDED(DwmGetWindowAttribute(
                    target, DWMWA_EXTENDED_FRAME_BOUNDS, &current, sizeof(current))) &&
                current.left+1 == pos.x && current.top+1 == pos.y &&
                current.right-current.left == w+2) {
                int bw = button.right-button.left, bh = button.bottom-button.top;
                Wh_Log(L"Aero7 HTCLOSE x=%ld y=%ld size=%dx%d", button.left, button.top, bw, bh);
                for (int y=0; y<bh; ++y)
                    for (int x=0; x<bw; ++x) {
                        DWORD& px = pixels[(button.top+y)*w+button.left+x];
                        px = ButtonPixel(x, y, bw, bh, px);
                    }
            } else {
                Wh_Log(L"Aero7 HTCLOSE unavailable, keeping native button");
            }
        }
        POINT origin{};
        SIZE size{w,h};
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        ok = UpdateLayeredWindow(layer, nullptr, &pos, &size, dc, &origin,
                                 0, &blend, ULW_ALPHA);
        SelectObject(dc, old);
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(dc);
    return ok;
}

// A winver process normally has one dialog. Discover it even when the
// process starts in the background. Never follow focus into another app.
bool CanDecorate(HWND window) {
    DWORD pid = 0, cloaked = 0;
    if (!window || !GetWindowThreadProcessId(window, &pid) ||
        pid != GetCurrentProcessId() || !IsWindowVisible(window) || IsIconic(window) ||
        ULONG_PTR(GetPropW(window, L"Aero7Ultimate.Mode")) != 1 ||
        (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST)) return false;
    return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED,
                                            &cloaked, sizeof(cloaked))) && !cloaked;
}

BOOL CALLBACK FindDialog(HWND window, LPARAM data) {
    if (!CanDecorate(window)) return TRUE;
    *reinterpret_cast<HWND*>(data) = window;
    return FALSE;
}

struct Reflection {
    HWND layer{}, target{}, paintedTarget{};
    int width{}, height{}, inset{}, captionHeight{};
    POINT last{};
    bool Update() {
        if (!CanDecorate(target)) return false;
        RECT frame{};
        POINT client{};
        if (FAILED(DwmGetWindowAttribute(target, DWMWA_EXTENDED_FRAME_BOUNDS,
                                         &frame, sizeof(frame))) ||
            !ClientToScreen(target, &client)) return false;
        int title = client.y-frame.top-1;
        if (title < 8 || title > 256 || frame.right-frame.left < 66) return false;
        int side = IsZoomed(target) ? 0 : MulDiv(borderWidth, GetDpiForWindow(target), 96);
        POINT pos{frame.left+1, frame.top+1};
        int w = frame.right-frame.left-2;
        int h = side ? frame.bottom-frame.top-2 : title;
        if (h < title+2*side || w <= 2*side || w > 16384 || h > 16384 ||
            w*h > 8388608 || (!side && !intensity)) return false;
        if (!layer) {
            layer = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT |
                                    WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
                                    0,0,0,0,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
            if (!layer) return false;
        }
        if (target != paintedTarget || width != w || height != h || inset != side || captionHeight != title) {
            if (!PaintGlass(target, layer, pos, w, h, side, title)) return false;
            paintedTarget = target;
            inset = side;
            captionHeight = title;
            width = w;
            height = h;
            last = pos;
            Wh_Log(L"Aero7 inset %dx%d border=%d intensity=%d", w, h, side, intensity);
        }
        // Insert immediately above the dialog, below any overlapping apps.
        HWND above = GetWindow(target, GW_HWNDPREV);
        if (above == layer && IsWindowVisible(layer) && last.x == pos.x && last.y == pos.y)
            return true;
        if (above && (GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TOPMOST))
            above = HWND_TOP;
        if (!above && !CanDecorate(target)) return false;
        UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSIZE;
        if (above == layer) flags |= SWP_NOZORDER;
        if (!SetWindowPos(layer, above, pos.x, pos.y, 0, 0, flags)) return false;
        last = pos;
        return GetWindow(target, GW_HWNDPREV) == layer;
    }
};

DWORD WINAPI Watch(void*) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Reflection effect{};
    ULONGLONG nextScan = 0;
    while (WaitForSingleObject(stopEvent, 0) == WAIT_TIMEOUT) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
        ULONGLONG now = GetTickCount64();
        if (now >= nextScan) {
            EnumWindows(Visit, FALSE);
            if (useGlass && (intensity || borderWidth)) {
                effect.target = nullptr;
                EnumWindows(FindDialog, reinterpret_cast<LPARAM>(&effect.target));
            }
            nextScan = now + 500;
        }
        bool visible = useGlass && (intensity || borderWidth) && effect.Update();
        if (!visible && effect.layer && IsWindowVisible(effect.layer))
            ShowWindow(effect.layer, SW_HIDE);
        MsgWaitForMultipleObjects(1, &stopEvent, FALSE, visible ? 16 : 150, QS_ALLINPUT);
    }
    if (effect.layer) DestroyWindow(effect.layer);
    return 0;
}
}

BOOL Wh_ModInit() {
    Wh_Log(L"Aero7 0.2.7 init pid=%lu", GetCurrentProcessId());
    useGlass = Wh_GetIntSetting(L"glass") != 0;
    closeBevel = Wh_GetIntSetting(L"closeBevel") != 0;
    borderWidth = Wh_GetIntSetting(L"borderWidth");
    if (borderWidth < 0) borderWidth = 0;
    if (borderWidth > 10) borderWidth = 10;
    intensity = Wh_GetIntSetting(L"reflection");
    if (intensity < 0) intensity = 0;
    if (intensity > 100) intensity = 100;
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
