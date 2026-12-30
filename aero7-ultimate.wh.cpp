// ==WindhawkMod==
// @id              aero7-ultimate
// @name            Aero7 Ultimate
// @description     Clear Aero frames for standard Windows 11 22H2+ windows
// @version         0.4.3
// @github          https://github.com/nazunamoe/Aero7-Ultimate
// @include         winver.exe
// @include         charmap.exe
// @include         7zFM.exe
// @compilerOptions -ldwmapi -luser32 -lgdi32
// ==/WindhawkMod==

// ==WindhawkModSettings==
/*
- glass: true
  $name: Acrylic title bar
  $name:ko-KR: 아크릴 제목 표시줄
  $description: Disable to use a solid gray caption.
- compactMode: true
  $name: Compact Aero buttons
  $name:ko-KR: 작은 Aero 버튼
  $description: Disable for native Windows buttons and Snap Layouts.
- closeBevel: true
  $name: Glass caption buttons
  $name:ko-KR: 창 제어 버튼 광택
- titleGlow: true
  $name: White caption glow
  $name:ko-KR: 제목 글자 주변 흰 광택
- glowStrength: 80
  $name: Title glow intensity (0-100)
  $name:ko-KR: 제목 발광 강도 (0-100)
- animateButtons: true
  $name: Animate button highlights
  $name:ko-KR: 버튼 강조 애니메이션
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
#include <map>
#include <vector>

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

bool SetAttribute(HWND window, const Attribute &attr, bool restore, bool &changed) {
    // Encode black and DWMSBT_AUTO as non-null window properties.
    constexpr DWORD mask = 0x01000000;
    HANDLE saved = GetPropW(window, attr.key);
    if (saved && !restore)
        return true;
    if (!saved && restore)
        return true;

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
        if (SUCCEEDED(read) && current == target)
            return true;
        DWORD original = FAILED(read) ? attr.fallback : current;
        if (!SetPropW(window, attr.key, reinterpret_cast<HANDLE>(ULONG_PTR(original ^ mask)))) {
            DWORD error = GetLastError();
            Wh_Log(L"Aero7 backup failed attr=%lu error=%lu", attr.id, error);
            return false;
        }
    }
    HRESULT write = DwmSetWindowAttribute(window, attr.id, &target, sizeof(target));
    Wh_Log(L"Aero7 restore=%d attr=%lu target=%lu get=0x%08lX set=0x%08lX", int(restore), attr.id,
           target, DWORD(read), DWORD(write));
    if (restore || FAILED(write))
        RemovePropW(window, attr.key);
    if (SUCCEEDED(write))
        changed = true;
    return SUCCEEDED(write);
}

BOOL CALLBACK Visit(HWND window, LPARAM restore) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId())
        return TRUE;
    if (!restore && (!IsWindowVisible(window) ||
                     (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION))
        return TRUE;

    constexpr LPCWSTR modeKey = L"Aero7Ultimate.Mode";
    bool changed = false;
    if (restore) {
        RemovePropW(window, modeKey);
        for (const auto &attr : {acrylic, border, caption, textColor})
            SetAttribute(window, attr, true, changed);
    } else {
        if (GetPropW(window, modeKey))
            return TRUE;
        HIGHCONTRASTW contrast{};
        contrast.cbSize = sizeof(contrast);
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
            (contrast.dwFlags & HCF_HIGHCONTRASTON))
            return TRUE;
        bool glass = useGlass && SetAttribute(window, acrylic, false, changed);
        if (!glass && SetAttribute(window, caption, false, changed)) {
            if (!SetAttribute(window, textColor, false, changed))
                SetAttribute(window, caption, true, changed);
        }
        SetAttribute(window, border, false, changed);
        SetPropW(window, modeKey, reinterpret_cast<HANDLE>(ULONG_PTR(glass ? 1 : 2)));
        Wh_Log(L"Aero7 mode=%ls", glass ? L"acrylic" : L"solid");
    }
    if (changed)
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    return TRUE;
}

int intensity;

// Premultiplied BGRA for UpdateLayeredWindow. Soften over native text and X.
DWORD GlassPixel(int x, int y, int w, int h, int power) {
    auto ease = [](double t) {
        if (t <= 0)
            return 0.0;
        if (t >= 1)
            return 1.0;
        return t * t * (3 - 2 * t);
    };
    double u = (x + 0.5) / w;
    double v = (y + 0.5) / h;
    double diagonal = u + 0.72 * (y - h * 0.5) / w;
    auto glow = [&](double center, double spread) {
        double d = (diagonal - center) / spread;
        return ease(1 - (d < 0 ? -d : d));
    };
    int edge = x < w - 1 - x ? x : w - 1 - x;
    int radius = h / 4;
    if (edge < radius && y < radius &&
        (radius - edge) * (radius - edge) + (radius - y) * (radius - y) > radius * radius)
        return 0;
    // Broad, feathered highlights with continuous falloff across the caption.
    double light = 125 * (1 - ease(v / 0.49)) + 45 * ease((v - 0.51) / 0.49) +
                   66 * glow(0.32, 0.145) + 34 * glow(0.73, 0.19);
    double coverage = ease((u - 0.09) / 0.27) * ease((w - x - 0.8 * h) / (3.3 * h));
    // No base tint. Premultiplied white has R = G = B = alpha.
    double opacity = light * 0.56 * (0.36 + 0.64 * coverage);
    if (y == 0 || edge == 0)
        opacity = 125;
    DWORD alpha = DWORD(opacity * power / 100 + 0.5);
    return alpha * 0x01010101u;
}

int borderWidth;
bool closeBevel;

// Add only a translucent rim and gloss. Windows still draws the glyph,
// handles hover/press, and owns the entire hit target.
DWORD ButtonPixel(int x, int y, int width, int height, DWORD underneath) {
    if (x < 0 || x >= width || y < 0 || y >= height)
        return underneath;
    int edge = x < width - 1 - x ? x : width - 1 - x;
    int bottom = height - 1 - y;
    int radius = height / 6;
    int depth = edge < bottom ? edge : bottom;
    if (edge < radius && bottom < radius) {
        int a = radius - edge, b = radius - bottom;
        int dist = a * a + b * b;
        if (dist > radius * radius)
            return underneath;
        depth = dist > (radius - 1) * (radius - 1) ? 0 : 1;
    }
    if (!depth)
        return 0x920F0F0F;
    if (depth == 1 || !y)
        return 0x98989898;
    if (y < height * 2 / 5)
        return DWORD(124 - 200 * y / height) * 0x01010101u;
    return 0x18040404;
}

// Stay inside the visible winver rectangle. The caption is the upper rail;
// the inset line below it joins the left, right and bottom bevels.
DWORD FramePixel(int x, int y, int w, int h, int side, int title, int power) {
    int dx = x < w - 1 - x ? x : w - 1 - x;
    int bottom = h - 1 - y;
    if (y < title) {
        if (side && y == title - 1 && dx >= side)
            return 0x55555555;
        return power ? GlassPixel(x, y, w, title, power) : 0;
    }
    if (!side)
        return 0;
    int d = dx < bottom ? dx : bottom;
    if (d >= side)
        return y == title ? 0x65141414 : 0;
    int radius = title / 4;
    if (dx < radius && bottom < radius) {
        int a = radius - dx, b = radius - bottom;
        if (a * a + b * b > radius * radius)
            return 0;
    }
    if (d == side - 1)
        return 0x65141414;
    // A continuous bevel around the inner pane. Bring the outer highlight
    // down from the caption without a second hard white stripe.
    int across = 100 * d / side;
    int along = bottom < dx ? 1000 * dx / w : 1000 * (y - title) / (h - title);
    int offset = along - (bottom < dx ? 300 : 155);
    if (offset < 0)
        offset = -offset;
    int shine = offset < 190 ? power * (190 - offset) * (190 - offset) / 55000 : 0;
    int shade = 118 + across * 3 / 5 + shine;
    int alpha = 76 + power / 4;
    if (d == 0) {
        shade = 255;
        alpha = 105;
    } else if (d == 1) {
        shade = 212;
        alpha = 85;
    } else if (d == side - 2) {
        shade = 255;
        alpha = 108;
    }
    if (y < title + side && d > 0) {
        int fade = y - title;
        alpha = 30 + (alpha - 30) * fade / side;
    }
    return (DWORD(alpha) << 24) | DWORD(shade * alpha / 255) * 0x010101u;
}

// DWMWA_CAPTION_BUTTON_BOUNDS can include unused space on a dialog.
// Probe the native HTCLOSE region on layout changes only, in screen pixels.
template <typename Hit> RECT CloseBounds(int w, int h, Hit hit) {
    if (h < 16 || w <= 4 * h)
        return {};
    const int cx = w - h / 2, cy = h / 2;
    if (!hit(cx, cy))
        return {};
    auto lastInside = [&](int inside, int outside, bool horizontal) {
        while (outside - inside > 1 || inside - outside > 1) {
            int mid = (inside + outside) / 2;
            if (horizontal ? hit(mid, cy) : hit(cx, mid))
                inside = mid;
            else
                outside = mid;
        }
        return inside;
    };
    RECT result{lastInside(cx, w - 3 * h - 1, true), lastInside(cy, -1, false),
                lastInside(cx, w, true) + 1, lastInside(cy, h, false) + 1};
    int width = result.right - result.left;
    if (width < h / 2 || width > 2 * h || result.bottom - result.top < h / 2)
        return {};
    return result;
}

// Composite a premultiplied light over an existing premultiplied pixel.
DWORD Light(DWORD pixel, int opacity, bool red) {
    auto over = [&](int shift, int value) {
        return DWORD((value * opacity + ((pixel >> shift) & 255) * (255 - opacity) + 127) / 255)
               << shift;
    };
    return over(24, 255) | over(16, 255) | over(8, red ? 65 : 255) | over(0, red ? 25 : 255);
}

// Two separable box passes spread the actual glyph coverage. Work only on
// the title mask, never on the client area or the desktop behind the window.
void GlowMask(const unsigned char *ink, int w, int h, int radius, int strength,
              std::vector<unsigned char> &glow) {
    glow.assign(ink, ink + w * h);
    std::vector<unsigned char> tmp(w * h);
    auto pass = [&](int len, int rows, int step, int stride) {
        for (int line = 0; line < rows; ++line) {
            int base = line * stride, sum = 0;
            for (int i = -radius; i < len; ++i) {
                if (i + radius < len)
                    sum += glow[base + (i + radius) * step];
                if (i > radius)
                    sum -= glow[base + (i - radius - 1) * step];
                if (i >= 0)
                    tmp[base + i * step] = (sum + radius) / (2 * radius + 1);
            }
        }
        glow.swap(tmp);
    };
    for (int i = 0; i < 2; ++i) {
        pass(w, h, 1, w);
        pass(h, w, w, 1);
    }
    for (int i = 0; i < w * h; ++i) {
        int a = glow[i] * strength / 32;
        if (a > 190)
            a = 190;
        glow[i] = a * (255 - ink[i]) / 255;
    }
}

struct Buttons {
    RECT boxes[3]{}; // close, maximize/restore, minimize
    int heat[3]{};
    int pressed = -1;

    int At(int x, int y) const {
        for (int i = 0; i < 3; ++i) {
            RECT r = boxes[i];
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom)
                return i;
        }
        return -1;
    }

    bool Animate(int hot, bool down) {
        int next = down ? hot : -1;
        bool dirty = next != pressed;
        pressed = next;
        for (int i = 0; i < 3; ++i) {
            int old = heat[i];
            if (i == hot)
                heat[i] = old >= 80 ? 100 : old + 20;
            else
                heat[i] = old <= 10 ? 0 : old - 10;
            dirty |= heat[i] != old;
        }
        return dirty;
    }
};

template <typename Probe> Buttons MeasureButtons(int w, int h, Probe probe) {
    Buttons buttons;
    int end = w;
    for (int i = 0; i < 3; ++i) {
        if (end <= 4 * h)
            break;
        RECT r = CloseBounds(end, h, [&](int x, int y) { return probe(x, y) == i; });
        if (!r.right)
            continue;
        buttons.boxes[i] = r;
        end = r.left;
    }
    return buttons;
}

void ShadeButtons(DWORD *pixels, int w, int title, const Buttons &buttons, bool active) {
    for (int i = 0; i < 3; ++i) {
        RECT r = buttons.boxes[i];
        if (!r.right)
            continue;
        int bw = r.right - r.left, bh = r.bottom - r.top;
        int spread = title / 4;
        for (int y = 0; y < title; ++y) {
            for (int x = r.left - spread; x < r.right + spread; ++x) {
                if (x < 0 || x >= w)
                    continue;
                DWORD &px = pixels[y * w + x];
                int u = x - r.left, v = y - r.top;
                if (u < 0 || u >= bw || v < 0 || v >= bh) {
                    if (i == 0 && buttons.heat[i]) {
                        int distance = u < 0 ? -u : u >= bw ? u - bw + 1 : 0;
                        distance += v < 0 ? -v : v >= bh ? v - bh + 1 : 0;
                        if (distance < spread)
                            px = Light(px, buttons.heat[i] * (spread - distance) / spread, true);
                    }
                    continue;
                }
                px = ButtonPixel(u, v, bw, bh, px);
                int opacity = buttons.heat[i] / 2;
                if (i == 0 && active && u > 1 && u < bw - 2 && v < bh - 2) {
                    int t = 100 * v / bh;
                    int gloss = t < 43 ? 110 - t * 2 : (t - 43) / 2;
                    int alpha = 155 + buttons.heat[i] / 2;
                    int red = 187 + gloss / 2, green = 24 + gloss, blue = 15 + gloss;
                    // Preserve contrast of the native symbol in both themes.
                    if (u > bw / 4 && u < 3 * bw / 4 && v > bh / 4 && v < 3 * bh / 4)
                        alpha -= 32;
                    px = (DWORD(alpha) << 24) | DWORD(red * alpha / 255) << 16 |
                         DWORD(green * alpha / 255) << 8 | DWORD(blue * alpha / 255);
                }
                // Leave the native symbol visible, including disabled states.
                if (u > bw / 4 && u < 3 * bw / 4 && v > bh / 4 && v < 3 * bh / 4)
                    opacity /= 3;
                if (buttons.pressed == i && v < bh / 3)
                    px = (px >> 1 & 0x7F7F7F7Fu) + 0x68000000u;
                if (opacity)
                    px = Light(px, opacity, i == 0);
            }
        }
    }
}

// Shared draw and input coordinates, relative to the upper-right strip.
// Preserve the native command set. Don't turn a partial measurement into a
// different command layout.
struct Compact {
    Buttons keys{};
    int width{}, height{}, gap{};
    bool zoom{};
    bool Build(const Buttons &native, int dpi, int title, int available, bool maximized) {
        *this = {};
        if (!native.boxes[0].right || dpi < 72 || dpi > 768)
            return false;
        auto units = [dpi](int v) { return (v * dpi + 48) / 96; };
        zoom = maximized;
        gap = zoom ? 0 : units(5);
        height = units(21);
        if (height > title)
            height = title;
        int end = gap;
        for (int i = 0; i < 3; ++i) {
            if (!native.boxes[i].right)
                continue;
            int size = units(i == 0 ? 47 : 27);
            keys.boxes[i] = {-end - size, 0, -end, height};
            end += size;
        }
        width = end;
        if (width + units(52) > available)
            return false;
        for (auto &r : keys.boxes)
            if (r.bottom) {
                r.left += width;
                r.right += width;
            }
        return true;
    }
};

DWORD ClassicPixel(int x, int y, int w, int h, int id, bool active, bool zoom, int heat,
                   bool down) {
    int edge = x < w - 1 - x ? x : w - 1 - x;
    int foot = h - y - 1;
    int radius = h / 6;
    if (edge < radius && foot < radius) {
        int q = (radius - edge) * (radius - edge) + (radius - foot) * (radius - foot);
        if (q > radius * radius)
            return 0x16050505;
        if (q > (radius - 1) * (radius - 1))
            edge = 0;
    }
    if (!edge || !foot)
        return 0xE52C2C2C;
    if (edge == 1 || foot == 1 || y == 0)
        return 0xBCACACAC;
    int t = 100 * y / h;
    bool red = id == 0 && (active || heat);
    int gloss = t < 45 ? 108 - 2 * t : (t - 45) * 3 / 4;
    int base = (red ? 30 : 98) + gloss;
    if (down)
        base = base * 2 / 3;
    int r = red ? 173 + gloss / 2 + heat / 3 : base;
    int g = red ? base + heat / 8 : base + heat / 4;
    int b = red ? base - 9 : base + heat / 2;
    if (down)
        r = r * 3 / 4;
    // The glass centre conceals the system-drawn icon under the new symbol.
    double u = (x + 0.5 - w * 0.5) * 21 / h;
    double v = (y + 0.5 - h * 0.5) * 21 / h - (down ? 1 : 0);
    auto mag = [](double a) { return a < 0 ? -a : a; };
    auto box = [&](double dx, double dy, double size) {
        double a = mag(u - dx), c = mag(v - dy);
        return a <= size && c <= size && (a > size - 1.35 || c > size - 1.35 || v - dy < 2 - size);
    };
    auto glyph = [&]() {
        if (id == 0)
            return mag(u) <= 4.5 && mag(v) <= 4.5 && mag(mag(u) - mag(v)) < 1.35;
        if (id == 2)
            return mag(u) <= 5 && v >= 2 && v <= 4.5;
        if (!zoom)
            return box(0, 0, 4.8);
        return box(-1.5, 1.5, 3.6) || ((u > 2.1 || v < -2.1) && box(1.5, -1.5, 3.6));
    };
    if (glyph())
        return 0xFFFFFFFF;
    v -= 1;
    if (glyph())
        return 0xFF444444;
    return 0xFF000000u | (DWORD(r) << 16) | (DWORD(g) << 8) | DWORD(b);
}

bool titleGlow, animateButtons, insetFrame;

Buttons ReadButtons(HWND target, POINT pos, int w, int title) {
    if (!closeBevel || (GetWindowLongPtrW(target, GWL_EXSTYLE) & WS_EX_LAYOUTRTL))
        return {};
    bool valid = true;
    ULONGLONG deadline = GetTickCount64() + 55;
    auto hit = [&](int x, int y) {
        int sx = pos.x + x, sy = pos.y + y;
        DWORD_PTR code = 0;
        if (!valid || GetTickCount64() > deadline || sx < -32768 || sx > 32767 || sy < -32768 ||
            sy > 32767 ||
            !SendMessageTimeoutW(target, WM_NCHITTEST, 0, MAKELPARAM(sx, sy),
                                 SMTO_ABORTIFHUNG | SMTO_BLOCK, 20, &code)) {
            valid = false;
            return -1;
        }
        return code == HTCLOSE ? 0 : code == HTMAXBUTTON ? 1 : code == HTMINBUTTON ? 2 : -1;
    };
    Buttons result = MeasureButtons(w, title, hit);
    RECT current{};
    if (!valid ||
        FAILED(DwmGetWindowAttribute(target, DWMWA_EXTENDED_FRAME_BOUNDS, &current,
                                     sizeof(current))) ||
        current.left + 1 != pos.x || current.top + 1 != pos.y ||
        current.right - current.left != w + 2)
        return {};
    return result;
}

bool compactMode;
int glowStrength;
int CaptionMask(HWND target, HDC dc, DWORD *pixels, int stride, int start, int limit, int title,
                bool active, std::vector<unsigned char> &glow) {
    if (start >= limit || !glowStrength)
        return 0;
    wchar_t text[512]{};
    int n = InternalGetWindowText(target, text, 512);
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    if (!n || !SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0,
                                          GetDpiForWindow(target)))
        return 0;
    metrics.lfCaptionFont.lfQuality = ANTIALIASED_QUALITY;
    HFONT font = CreateFontIndirectW(&metrics.lfCaptionFont);
    if (!font)
        return 0;
    auto old = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text, n, &size);
    int radius = (title + 3) / 7;
    int width = start + size.cx + 2 * radius + 2;
    if (width > limit)
        width = limit;
    RECT r{start, 0, limit, title};
    for (int y = 0; y < title; ++y)
        ZeroMemory(pixels + y * stride, width * sizeof(DWORD));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    int drawn =
        DrawTextW(dc, text, n, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    GdiFlush();
    SelectObject(dc, old);
    DeleteObject(font);
    if (!drawn)
        return 0;
    std::vector<unsigned char> ink(width * title);
    for (int y = 0; y < title; ++y)
        for (int x = 0; x < width; ++x)
            ink[y * width + x] = pixels[y * stride + x] & 255;
    GlowMask(ink.data(), width, title, radius, active ? glowStrength : glowStrength * 2 / 3, glow);
    return width;
}

bool PaintGlass(HWND target, HWND layer, POINT pos, int w, int h, int side, int title,
                const Buttons &buttons, bool active) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return false;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = bmp ? SelectObject(dc, bmp) : nullptr;
    bool ok = false;
    if (old) {
        auto pixels = static_cast<DWORD *>(bits);
        std::vector<unsigned char> glow;
        int glowWidth = 0;
        if (titleGlow && !(GetWindowLongPtrW(target, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)) {
            int start = insetFrame ? MulDiv(9, GetDpiForWindow(target), 96) : title + side;
            int limit = w - (compactMode && closeBevel ? 5 * title : title);
            for (RECT box : buttons.boxes)
                if (box.right)
                    limit = box.left - title / 3;
            glowWidth = CaptionMask(target, dc, pixels, w, start, limit, title, active, glow);
        }
        int power = active ? intensity : intensity * 2 / 3;
        for (int y = 0; y < h; ++y) {
            if (y > title && y < h - side) {
                ZeroMemory(pixels + y * w + side, (w - 2 * side) * sizeof(DWORD));
                for (int x = 0; x < side; ++x)
                    pixels[y * w + x] = pixels[y * w + w - 1 - x] =
                        FramePixel(x, y, w, h, side, title, power);
                continue;
            }
            for (int x = 0; x < w; ++x)
                pixels[y * w + x] = FramePixel(x, y, w, h, side, title, power);
        }
        for (int y = 1; y < title - 1; ++y)
            for (int x = 1; x < glowWidth; ++x)
                pixels[y * w + x] = Light(pixels[y * w + x], glow[y * glowWidth + x], false);
        ShadeButtons(pixels, w, title, buttons, active);
        POINT origin{};
        SIZE size{w, h};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        ok = UpdateLayeredWindow(layer, nullptr, &pos, &size, dc, &origin, 0, &blend, ULW_ALPHA);
        SelectObject(dc, old);
    }
    if (bmp)
        DeleteObject(bmp);
    DeleteDC(dc);
    return ok;
}

// Track each window independently, including inactive dialogs.
bool CanDecorate(HWND window) {
    DWORD pid = 0, cloaked = 0;
    if (!window || !GetWindowThreadProcessId(window, &pid) || pid != GetCurrentProcessId() ||
        !IsWindowVisible(window) || IsIconic(window) ||
        ULONG_PTR(GetPropW(window, L"Aero7Ultimate.Mode")) != 1 ||
        (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST))
        return false;
    return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
           !cloaked;
}

struct Strip {
    HWND hwnd{}, target{};
    Compact shape{};
    int held = -1;
    POINT frameOrigin{};
    bool dirty = true, active = false;

    void Hide() {
        if (hwnd && IsWindowVisible(hwnd))
            ShowWindow(hwnd, SW_HIDE);
        if (hwnd && GetCapture() == hwnd)
            ReleaseCapture();
        held = -1;
    }
    void Destroy() {
        Hide();
        if (hwnd)
            DestroyWindow(hwnd);
        hwnd = nullptr;
    }
    bool Current() const {
        RECT r{};
        return CanDecorate(target) && IsWindowEnabled(target) &&
               SUCCEEDED(
                   DwmGetWindowAttribute(target, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) &&
               r.right == frameOrigin.x && r.top == frameOrigin.y;
    }
    bool Allowed(int i) const {
        if (i < 0 || !Current())
            return false;
        LONG_PTR style = GetWindowLongPtrW(target, GWL_STYLE);
        if (i == 1)
            return (style & WS_MAXIMIZEBOX) != 0;
        if (i == 2)
            return (style & WS_MINIMIZEBOX) != 0;
        HMENU menu = GetSystemMenu(target, FALSE);
        UINT state = menu ? GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) : UINT(-1);
        return (style & WS_SYSMENU) && !(state & (MF_DISABLED | MF_GRAYED));
    }
    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        auto self = reinterpret_cast<Strip *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (!self)
            return DefWindowProcW(window, message, wp, lp);
        int x = short(LOWORD(lp)), y = short(HIWORD(lp));
        int hit = self->shape.keys.At(x, y);
        switch (message) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_RBUTTONUP: {
            POINT pt{x, y};
            ClientToScreen(window, &pt);
            if (self->Current())
                PostMessageW(self->target, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(self->target),
                             MAKELPARAM(pt.x, pt.y));
            return 0;
        }
        case WM_LBUTTONDOWN:
            if (!self->Current())
                return 0;
            if (hit < 0) {
                POINT pt{x, y};
                ClientToScreen(window, &pt);
                PostMessageW(self->target, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(pt.x, pt.y));
            } else if (self->Allowed(hit)) {
                self->held = hit;
                SetCapture(window);
                self->dirty = true;
            }
            return 0;
        case WM_LBUTTONUP: {
            bool fire = hit >= 0 && self->held == hit && GetCapture() == window;
            self->held = -1;
            if (GetCapture() == window)
                ReleaseCapture();
            if (fire && self->Allowed(hit)) {
                UINT cmd = hit == 0                 ? SC_CLOSE
                           : hit == 2               ? SC_MINIMIZE
                           : IsZoomed(self->target) ? SC_RESTORE
                                                    : SC_MAXIMIZE;
                PostMessageW(self->target, WM_SYSCOMMAND, cmd, 0);
            }
            self->dirty = true;
            return 0;
        }
        case WM_CANCELMODE:
            if (GetCapture() == window)
                ReleaseCapture();
            [[fallthrough]];
        case WM_CAPTURECHANGED:
            self->held = -1;
            self->dirty = true;
            return 0;
        case WM_CLOSE:
            return 0;
        }
        return DefWindowProcW(window, message, wp, lp);
    }
    bool Create(HWND owner) {
        target = owner;
        if (hwnd)
            return true;
        hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"",
                               WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr),
                               nullptr);
        if (!hwnd)
            return false;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        if (!SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(Proc))) {
            Destroy();
            return false;
        }
        return true;
    }
    bool Draw(POINT pos, int w, int h) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        HDC dc = CreateCompatibleDC(nullptr);
        if (!dc)
            return false;
        void *bits = nullptr;
        HBITMAP bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        auto old = bmp ? SelectObject(dc, bmp) : nullptr;
        bool ok = false;
        if (old) {
            auto pixels = static_cast<DWORD *>(bits);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    int i = shape.keys.At(x, y);
                    // A nearly clear drag area blocks the old native hover below the buttons.
                    DWORD px = 0x01010101;
                    const RECT &close = shape.keys.boxes[0];
                    int glow = shape.keys.heat[0];
                    if (glow && y >= shape.height && x >= close.left && x < close.right) {
                        int span = h - shape.height;
                        int fade = (h - y) * glow / span;
                        if (fade > 0)
                            px = Light(px, fade, true);
                    }
                    if (i >= 0) {
                        RECT r = shape.keys.boxes[i];
                        px = ClassicPixel(x - r.left, y, r.right - r.left, r.bottom, i, active,
                                          shape.zoom, shape.keys.heat[i], shape.keys.pressed == i);
                    }
                    pixels[y * w + x] = px;
                }
            POINT origin{};
            SIZE size{w, h};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            ok = UpdateLayeredWindow(hwnd, nullptr, &pos, &size, dc, &origin, 0, &blend, ULW_ALPHA);
            SelectObject(dc, old);
        }
        if (bmp)
            DeleteObject(bmp);
        DeleteDC(dc);
        return ok;
    }
    int stripWidth = 0;
    bool Configure(HWND owner, const Buttons &native, int dpi, int title, int available,
                   bool zoom) {
        Hide();
        if (!compactMode || !IsWindowEnabled(owner) ||
            !shape.Build(native, dpi, title, available, zoom))
            return false;
        LONG_PTR style = GetWindowLongPtrW(owner, GWL_STYLE);
        if ((style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) &&
            (!native.boxes[1].right || !native.boxes[2].right))
            return false;
        stripWidth = shape.width;
        for (RECT r : native.boxes)
            if (r.right && available - r.left > stripWidth)
                stripWidth = available - r.left;
        if (stripWidth > available / 2 || !Create(owner))
            return false;
        int extra = stripWidth - shape.width;
        // Accommodate the wider control group on Windows 11. Cover each
        // native glyph without extending the close command into its neighbor.
        if (extra > 0) {
            if (shape.keys.boxes[2].right) {
                shape.keys.boxes[2].right += extra / 2;
                shape.keys.boxes[1].left += extra / 2;
                shape.keys.boxes[1].right += extra;
            }
            shape.keys.boxes[0].left += shape.keys.boxes[2].right ? extra : 0;
            shape.keys.boxes[0].right += extra;
            shape.width = stripWidth;
        }
        dirty = true;
        return true;
    }
    bool Sync(HWND layer, RECT frame, int title, bool focused) {
        if (!IsWindowEnabled(target) || !CanDecorate(target))
            return false;
        POINT pos{frame.right - 1 - stripWidth, frame.top + 1};
        frameOrigin = {frame.right, frame.top};
        POINT cursor{};
        int hot = -1;
        if (GetCursorPos(&cursor)) {
            hot = shape.keys.At(cursor.x - pos.x, cursor.y - pos.y);
            if (hot >= 0 && (WindowFromPoint(cursor) != hwnd || !Allowed(hot)))
                hot = -1;
        }
        dirty |= shape.keys.Animate(animateButtons ? hot : -1, held >= 0 && held == hot);
        dirty |= active != focused;
        active = focused;
        if (dirty && !Draw(pos, stripWidth, title))
            return false;
        dirty = false;
        HWND above = GetWindow(layer, GW_HWNDPREV);
        RECT old{};
        if (above == hwnd && IsWindowVisible(hwnd) && GetWindowRect(hwnd, &old) &&
            old.left == pos.x && old.top == pos.y)
            return true;
        if (above && (GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TOPMOST))
            above = HWND_TOP;
        UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSIZE;
        if (above == hwnd)
            flags |= SWP_NOZORDER;
        return SetWindowPos(hwnd, above, pos.x, pos.y, 0, 0, flags) &&
               GetWindow(layer, GW_HWNDPREV) == hwnd;
    }
};
struct Reflection {
    Strip strip{};
    bool compact = false;
    int retries = 0;
    ULONGLONG retryAt = 0;
    HWND layer{}, target{}, paintedTarget{};
    int width{}, height{}, inset{}, captionHeight{};
    POINT last{};
    DWORD captionStamp{};
    Buttons buttons{};
    bool active{}, seen{}, redraw{}, maximized{};
    LONG_PTR style{};
    bool Update() {
        if (!CanDecorate(target))
            return false;
        RECT frame{};
        POINT client{};
        if (FAILED(DwmGetWindowAttribute(target, DWMWA_EXTENDED_FRAME_BOUNDS, &frame,
                                         sizeof(frame))) ||
            !ClientToScreen(target, &client))
            return false;
        int title = client.y - frame.top - 1;
        UINT dpi = GetDpiForWindow(target);
        int cap = GetSystemMetricsForDpi(SM_CYCAPTION, dpi) +
                  GetSystemMetricsForDpi(SM_CYFRAME, dpi) +
                  GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
        if (GetMenu(target) && title > cap) {
            int menu = GetSystemMetricsForDpi(SM_CYMENU, dpi);
            title = title - menu < cap ? title - menu : cap;
        }
        if (title < 8 || title > 256 || frame.right - frame.left < 66)
            return false;
        bool zoom = IsZoomed(target) != FALSE;
        int side = zoom ? 0 : MulDiv(borderWidth, dpi, 96);
        int pad = insetFrame ? 0 : side;
        POINT pos{frame.left + 1 - pad, frame.top + 1};
        int w = frame.right - frame.left - 2 + 2 * pad;
        int h = side ? frame.bottom - frame.top - 2 + pad : title;
        // Very large windows retain the title effects without a full-size DIB.
        if (w > 0 && h > 8388608 / w) {
            pos.x += pad;
            w -= 2 * pad;
            side = pad = 0;
            h = title;
        }
        if (h < title + 2 * side || w <= 2 * side || w > 16384 || h > 16384 || w * h > 8388608 ||
            (!side && !intensity && !titleGlow && !closeBevel))
            return false;
        if (!layer) {
            layer = CreateWindowExW(
                WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW, L"STATIC",
                L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!layer)
                return false;
        }
        LONG_PTR currentStyle = GetWindowLongPtrW(target, GWL_STYLE);
        bool layout = target != paintedTarget || width != w || height != h || inset != side ||
                      captionHeight != title || maximized != zoom || style != currentStyle;
        if (layout) {
            retries = 0;
            retryAt = 0;
        }
        if (retryAt && GetTickCount64() >= retryAt)
            layout = true;
        if (layout) {
            buttons = ReadButtons(target, {pos.x + pad, pos.y}, w - 2 * pad, title);
            compact = strip.Configure(target, buttons, dpi, title, w - 2 * pad, zoom);
            retryAt = 0;
            if (closeBevel && (!buttons.boxes[0].right || (compactMode && !compact)) && retries < 3)
                retryAt = GetTickCount64() + 250 * (++retries);
            Wh_Log(L"Aero7 close=%ld max=%ld min=%ld compact=%d", buttons.boxes[0].right,
                   buttons.boxes[1].right, buttons.boxes[2].right, int(compact));
            for (RECT &rect : buttons.boxes)
                if (rect.right) {
                    rect.left += pad;
                    rect.right += pad;
                }
        }
        bool focused = GetForegroundWindow() == target;
        POINT cursor{};
        int hot = -1;
        if (!compact && animateButtons && closeBevel && GetCursorPos(&cursor)) {
            hot = buttons.At(cursor.x - pos.x, cursor.y - pos.y);
            if (hot >= 0) {
                HWND hovered = WindowFromPoint(cursor);
                if (hovered != target && hovered != layer)
                    hot = -1;
            }
        }
        bool changed = buttons.Animate(hot, hot >= 0 && (GetAsyncKeyState(VK_LBUTTON) & 0x8000));
        if (layout || changed || redraw || active != focused) {
            redraw = true;
            if (!PaintGlass(target, layer, pos, w, h, side, title, compact ? Buttons{} : buttons,
                            focused))
                return false;
            paintedTarget = target;
            inset = side;
            captionHeight = title;
            width = w;
            height = h;
            last = pos;
            style = currentStyle;
            active = focused;
            maximized = zoom;
            redraw = false;
        }
        auto finish = [&]() {
            if (!compact || strip.Sync(layer, frame, title, focused))
                return true;
            Wh_Log(L"Aero7 compact layer temporarily hidden");
            strip.Hide();
            if (retries < 3)
                retryAt = GetTickCount64() + 250 * (++retries);
            compact = false;
            redraw = true;
            return false;
        };
        // Insert immediately above the dialog, below any overlapping apps.
        HWND above = GetWindow(target, GW_HWNDPREV);
        if (above == layer && IsWindowVisible(layer) && last.x == pos.x && last.y == pos.y)
            return finish();
        if (above && (GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TOPMOST))
            above = HWND_TOP;
        if (!above && !CanDecorate(target))
            return false;
        UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSIZE;
        if (above == layer)
            flags |= SWP_NOZORDER;
        if (!SetWindowPos(layer, above, pos.x, pos.y, 0, 0, flags))
            return false;
        last = pos;
        return GetWindow(target, GW_HWNDPREV) == layer && finish();
    }
};

using Layers = std::map<HWND, Reflection>;

BOOL CALLBACK Collect(HWND window, LPARAM data) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId())
        return TRUE;
    LONG_PTR ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
    LONG_PTR windowStyle = GetWindowLongPtrW(window, GWL_STYLE);
    if ((ex & (WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_LAYOUTRTL | WS_EX_TOPMOST)) ||
        !(windowStyle & WS_SYSMENU) || (windowStyle & WS_CAPTION) != WS_CAPTION) {
        if (GetPropW(window, L"Aero7Ultimate.Mode"))
            Visit(window, TRUE);
        return TRUE;
    }
    if (!IsIconic(window) && IsWindowVisible(window)) {
        RECT r{};
        POINT origin{};
        if (!ClientToScreen(window, &origin) ||
            FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) ||
            origin.y - r.top < 12) {
            if (GetPropW(window, L"Aero7Ultimate.Mode"))
                Visit(window, TRUE);
            return TRUE;
        }
    }
    if (!IsIconic(window))
        Visit(window, FALSE);
    if (useGlass && CanDecorate(window)) {
        auto &effect = (*reinterpret_cast<Layers *>(data))[window];
        effect.target = window;
        effect.seen = true;
        wchar_t buffer[512]{};
        int count = InternalGetWindowText(window, buffer, 512);
        DWORD stamp = 0;
        for (int i = 0; i < count; ++i)
            stamp = stamp * 31 + buffer[i];
        if (stamp != effect.captionStamp)
            effect.redraw = true;
        effect.captionStamp = stamp;
    }
    return TRUE;
}

// Out-of-context WinEvents run on the thread that installed the hook.
// Coalesce bursts without doing any window management inside the callback.
HWND movedWindow{};
void CALLBACK LocationChanged(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object, LONG child, DWORD,
                              DWORD) {
    if (hwnd && object == OBJID_WINDOW && child == CHILDID_SELF)
        movedWindow = hwnd;
}

bool FollowMove(Reflection &fx) {
    if (!fx.layer || !IsWindowVisible(fx.layer) || !CanDecorate(fx.target) ||
        GetWindow(fx.target, GW_HWNDPREV) != fx.layer)
        return false;
    RECT frame{};
    if (FAILED(
            DwmGetWindowAttribute(fx.target, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
        return false;
    int pad = insetFrame ? 0 : fx.inset;
    POINT pos{frame.left + 1 - pad, frame.top + 1};
    if ((pos.x == fx.last.x && pos.y == fx.last.y) ||
        frame.right - frame.left - 2 + 2 * pad != fx.width ||
        (fx.inset && frame.bottom - frame.top - 2 + pad != fx.height) ||
        fx.maximized != bool(IsZoomed(fx.target)))
        return false;
    if (fx.compact &&
        (!IsWindowVisible(fx.strip.hwnd) || GetWindow(fx.layer, GW_HWNDPREV) != fx.strip.hwnd))
        return false;
    constexpr UINT flags = SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE | SWP_NOOWNERZORDER;
    HDWP batch = BeginDeferWindowPos(fx.compact ? 2 : 1);
    if (batch)
        batch = DeferWindowPos(batch, fx.layer, nullptr, pos.x, pos.y, 0, 0, flags);
    if (batch && fx.compact)
        batch = DeferWindowPos(batch, fx.strip.hwnd, nullptr, frame.right - 1 - fx.strip.stripWidth,
                               frame.top + 1, 0, 0, flags);
    if (!batch || !EndDeferWindowPos(batch))
        return false;
    fx.last = pos;
    fx.strip.frameOrigin = {frame.right, frame.top};
    return true;
}

DWORD WINAPI Watch(void *) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Layers layers;
    movedWindow = nullptr;
    HWINEVENTHOOK locationHook = SetWinEventHook(
        EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, LocationChanged,
        GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNTHREAD);
    Wh_Log(L"Aero7 motion notifications=%d", int(locationHook != nullptr));
    ULONGLONG nextScan = 0;
    while (WaitForSingleObject(stopEvent, 0) == WAIT_TIMEOUT) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
        auto moving = layers.find(movedWindow);
        movedWindow = nullptr;
        if (moving != layers.end())
            FollowMove(moving->second);
        ULONGLONG now = GetTickCount64();
        if (now >= nextScan) {
            for (auto &entry : layers)
                entry.second.seen = false;
            HIGHCONTRASTW high{};
            high.cbSize = sizeof(high);
            if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(high), &high, 0) &&
                (high.dwFlags & HCF_HIGHCONTRASTON))
                EnumWindows(Visit, TRUE);
            else
                EnumWindows(Collect, reinterpret_cast<LPARAM>(&layers));
            nextScan = now + 500;
        }
        bool visible = false;
        for (auto it = layers.begin(); it != layers.end();) {
            auto &effect = it->second;
            if (!effect.seen) {
                effect.strip.Destroy();
                if (effect.layer)
                    DestroyWindow(effect.layer);
                it = layers.erase(it);
                continue;
            }
            if (effect.Update())
                visible = true;
            else {
                effect.strip.Hide();
                if (effect.layer && IsWindowVisible(effect.layer))
                    ShowWindow(effect.layer, SW_HIDE);
            }
            ++it;
        }
        MsgWaitForMultipleObjects(1, &stopEvent, FALSE, visible ? 16 : 150, QS_ALLINPUT);
    }
    if (locationHook)
        UnhookWinEvent(locationHook);
    for (auto &entry : layers) {
        entry.second.strip.Destroy();
        if (entry.second.layer)
            DestroyWindow(entry.second.layer);
    }
    return 0;
}
}

BOOL Wh_ModInit() {
    Wh_Log(L"Aero7 0.4.3 init pid=%lu", GetCurrentProcessId());
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    auto base = wcsrchr(path, L'\\');
    insetFrame = base && !_wcsicmp(base + 1, L"winver.exe");
    compactMode = Wh_GetIntSetting(L"compactMode") != 0;
    glowStrength = Wh_GetIntSetting(L"glowStrength");
    if (glowStrength < 0)
        glowStrength = 0;
    if (glowStrength > 100)
        glowStrength = 100;
    titleGlow = Wh_GetIntSetting(L"titleGlow") != 0;
    animateButtons = Wh_GetIntSetting(L"animateButtons") != 0;
    useGlass = Wh_GetIntSetting(L"glass") != 0;
    closeBevel = Wh_GetIntSetting(L"closeBevel") != 0;
    borderWidth = Wh_GetIntSetting(L"borderWidth");
    if (borderWidth < 0)
        borderWidth = 0;
    if (borderWidth > 10)
        borderWidth = 10;
    intensity = Wh_GetIntSetting(L"reflection");
    if (intensity < 0)
        intensity = 0;
    if (intensity > 100)
        intensity = 100;
    stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent)
        return FALSE;
    worker = CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr);
    if (!worker)
        CloseHandle(stopEvent);
    return worker != nullptr;
}

void Wh_ModUninit() {
    SetEvent(stopEvent);
    WaitForSingleObject(worker, INFINITE);
    EnumWindows(Visit, TRUE);
    CloseHandle(worker);
    CloseHandle(stopEvent);
}

BOOL Wh_ModSettingsChanged(BOOL *reload) {
    *reload = TRUE;
    return TRUE;
}
