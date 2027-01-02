/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Native Windows Text Services Framework (TSF) frontend wrapping cedryu_core.dll.
 * Features:
 *   - Windows 11 native DWM rounded corners + Acrylic backdrop candidate window
 *   - Vertical & Horizontal layouts, dark/light theme, mouse hover/click & gear shortcut
 *   - Gaming WASD protection (EMPTYCONTEXT / KEYBOARD_DISABLED / TF_SD_READONLY / Fullscreen auto-English)
 *   - Clean Shift-tap (< 420ms) Chinese/English toggle synced with Windows taskbar tray
 *   - Live hot-reload from %APPDATA%\CedryuType\config.ini
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <msctf.h>
#include <ctffunc.h>
#include <objbase.h>
#include <olectl.h>

#include <algorithm>
#include <atomic>
#include <new>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

#include "cedryu_core_loader.hpp"
#include "cedryu_win_config.hpp"

#ifndef MAPVK_VSC_TO_VK_EX
#define MAPVK_VSC_TO_VK_EX 3
#endif
#ifndef TF_CONVERSIONMODE_NATIVE
#define TF_CONVERSIONMODE_NATIVE 0x0001
#endif

namespace {

// 唯一識別 GUID（請勿重複用於其他輸入法）
// CLSID:   {569294EB-15D8-493F-BEE1-9E86DAE835DE}
// Profile: {5F17E3B2-DD0E-431D-BD86-2BD141664307}
static const CLSID kClsidCedryuType = {
    0x569294eb, 0x15d8, 0x493f, { 0xbe, 0xe1, 0x9e, 0x86, 0xda, 0xe8, 0x35, 0xde }
};
static const GUID kGuidProfileZhTw = {
    0x5f17e3b2, 0xdd0e, 0x431d, { 0xbd, 0x86, 0x2b, 0xd1, 0x41, 0x66, 0x43, 0x07 }
};

// 定義於 msctf.h 的 Windows 8+ 類別 GUID，本地定義避免舊版 uuid.lib 缺符號
static const GUID kCatImmersiveSupport = {
    0x13a016df, 0x560b, 0x46cd, { 0x94, 0x7a, 0x4c, 0x3a, 0xf1, 0xe0, 0xe3, 0x5d }
};
static const GUID kCatSystraySupport = {
    0x25504fb4, 0x7bab, 0x4bc1, { 0x9c, 0x69, 0xcf, 0x81, 0x89, 0x0f, 0x0e, 0xf5 }
};

static const LANGID kLangZhTw = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL);
static const wchar_t *kImeDisplayName = L"Cedryu Type";
static const wchar_t *kCandClassName = L"CedryuTypeCandidateWnd";
static const wchar_t *kToastClassName = L"CedryuTypeModeToastWnd";
static const wchar_t *kLayoutTipStr =
    L"0x0404:{569294EB-15D8-493F-BEE1-9E86DAE835DE}{5F17E3B2-DD0E-431D-BD86-2BD141664307}";

HINSTANCE g_hInst = nullptr;
std::atomic<LONG> g_dllRefs{0};
std::atomic<bool> g_candClassRegistered{false};
std::atomic<bool> g_toastClassRegistered{false};

std::wstring get_module_dir() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD len = GetModuleFileNameW(g_hInst, buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0 || len >= std::size(buf)) return {};
    std::wstring path(buf, len);
    auto sep = path.find_last_of(L"\\/");
    return sep != std::wstring::npos ? path.substr(0, sep) : std::wstring{};
}

std::wstring get_module_path() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD len = GetModuleFileNameW(g_hInst, buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0 || len >= std::size(buf)) return {};
    return std::wstring(buf, len);
}

UINT get_window_dpi_safe(HWND hwnd) {
    using FnGetDpiForWindow = UINT(WINAPI *)(HWND);
    static FnGetDpiForWindow fn = reinterpret_cast<FnGetDpiForWindow>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (fn && hwnd) {
        UINT dpi = fn(hwnd);
        if (dpi > 0) return dpi;
    }
    HDC hdc = GetDC(hwnd);
    UINT dpi = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSY)) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);
    return dpi > 0 ? dpi : 96;
}

// 判斷前景視窗是否為全螢幕遊戲／獨佔全螢幕應用程式（覆蓋整個螢幕含工作列區域，且非桌面/殼層）
bool is_foreground_fullscreen_app(HWND *outHwnd = nullptr) {
    HWND fg = GetForegroundWindow();
    if (outHwnd) *outHwnd = fg;
    if (!fg || !IsWindowVisible(fg) || IsIconic(fg)) return false;

    wchar_t cls[64]{};
    if (GetClassNameW(fg, cls, static_cast<int>(std::size(cls))) > 0) {
        if (std::wcscmp(cls, L"Progman") == 0 ||
            std::wcscmp(cls, L"WorkerW") == 0 ||
            std::wcscmp(cls, L"Shell_TrayWnd") == 0 ||
            std::wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
            return false;
        }
    }

    LONG_PTR style = GetWindowLongPtrW(fg, GWL_STYLE);
    if (style & WS_CHILD) return false;

    RECT wr{};
    if (!GetWindowRect(fg, &wr)) return false;
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;

    return wr.left <= mi.rcMonitor.left &&
           wr.top <= mi.rcMonitor.top &&
           wr.right >= mi.rcMonitor.right &&
           wr.bottom >= mi.rcMonitor.bottom;
}

// 動態載入 Windows 11 DWM 圓角與毛玻璃 API（相容 Windows 10 自動降級）
struct DwmMargins {
    int left, right, top, bottom;
};

struct DwmHelper {
    using FnSetAttr = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    using FnExtend = HRESULT(WINAPI *)(HWND, const DwmMargins *);

    HMODULE hDwm = nullptr;
    FnSetAttr setAttr = nullptr;
    FnExtend extendFrame = nullptr;

    DwmHelper() {
        hDwm = LoadLibraryW(L"dwmapi.dll");
        if (hDwm) {
            setAttr = reinterpret_cast<FnSetAttr>(GetProcAddress(hDwm, "DwmSetWindowAttribute"));
            extendFrame = reinterpret_cast<FnExtend>(GetProcAddress(hDwm, "DwmExtendFrameIntoClientArea"));
        }
    }

    static DwmHelper &instance() {
        static DwmHelper inst;
        return inst;
    }

    // 回傳是否成功啟用 Windows 11 原生 Acrylic 毛玻璃背板
    bool apply_win11_acrylic(HWND hwnd, bool dark) {
        if (!hwnd || !setAttr) return false;

        BOOL darkVal = dark ? TRUE : FALSE;
        setAttr(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &darkVal, sizeof(darkVal));
        setAttr(hwnd, 19 /* Win10 1809 fallback */, &darkVal, sizeof(darkVal));

        DWORD corner = 2; // DWMWCP_ROUND (Windows 11 原生硬體圓角 + 陰影)
        setAttr(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));

        DWORD backdrop = 3; // DWMSBT_TRANSIENTWINDOW (Windows 11 Acrylic 浮動毛玻璃)
        HRESULT hr = setAttr(hwnd, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &backdrop, sizeof(backdrop));
        if (SUCCEEDED(hr) && extendFrame) {
            DwmMargins m{ -1, -1, -1, -1 };
            if (SUCCEEDED(extendFrame(hwnd, &m))) {
                return true;
            }
        }
        return false;
    }
};

// 32-bit Premultiplied ARGB 雙緩衝畫布（支援抗鋸齒圓角膠囊與無黑邊清晰文字）
class ArgbCanvas {
public:
    ~ArgbCanvas() { reset(); }

    bool ensure(int w, int h) {
        if (w <= 0 || h <= 0) return false;
        if (w == w_ && h == h_ && dc_ && dib_ && mask_dc_ && mask_dib_) return true;
        reset();

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // Top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        dc_ = CreateCompatibleDC(nullptr);
        mask_dc_ = CreateCompatibleDC(nullptr);
        if (!dc_ || !mask_dc_) { reset(); return false; }

        void *bits = nullptr;
        dib_ = CreateDIBSection(dc_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        void *mbits = nullptr;
        mask_dib_ = CreateDIBSection(mask_dc_, &bmi, DIB_RGB_COLORS, &mbits, nullptr, 0);
        if (!dib_ || !mask_dib_ || !bits || !mbits) { reset(); return false; }

        old_bmp_ = static_cast<HBITMAP>(SelectObject(dc_, dib_));
        old_mask_bmp_ = static_cast<HBITMAP>(SelectObject(mask_dc_, mask_dib_));
        SetBkMode(mask_dc_, TRANSPARENT);
        SetTextColor(mask_dc_, RGB(255, 255, 255));

        bits_ = static_cast<uint32_t *>(bits);
        mask_bits_ = static_cast<uint32_t *>(mbits);
        w_ = w;
        h_ = h;
        return true;
    }

    void reset() {
        if (dc_ && old_bmp_) SelectObject(dc_, old_bmp_);
        if (mask_dc_ && old_mask_bmp_) SelectObject(mask_dc_, old_mask_bmp_);
        if (dib_) DeleteObject(dib_);
        if (mask_dib_) DeleteObject(mask_dib_);
        if (dc_) DeleteDC(dc_);
        if (mask_dc_) DeleteDC(mask_dc_);
        dc_ = nullptr;
        mask_dc_ = nullptr;
        dib_ = nullptr;
        mask_dib_ = nullptr;
        old_bmp_ = nullptr;
        old_mask_bmp_ = nullptr;
        bits_ = nullptr;
        mask_bits_ = nullptr;
        w_ = h_ = 0;
    }

    void clear(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (!bits_) return;
        uint32_t pr = (static_cast<uint32_t>(r) * a + 127) / 255;
        uint32_t pg = (static_cast<uint32_t>(g) * a + 127) / 255;
        uint32_t pb = (static_cast<uint32_t>(b) * a + 127) / 255;
        uint32_t px = (static_cast<uint32_t>(a) << 24) | (pr << 16) | (pg << 8) | pb;
        std::fill(bits_, bits_ + static_cast<size_t>(w_) * static_cast<size_t>(h_), px);
    }

    void fill_round_rect(const RECT &rc, float radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (!bits_ || a == 0) return;
        int x0 = std::max(0, static_cast<int>(rc.left) - 1);
        int y0 = std::max(0, static_cast<int>(rc.top) - 1);
        int x1 = std::min(w_, static_cast<int>(rc.right) + 1);
        int y1 = std::min(h_, static_cast<int>(rc.bottom) + 1);
        if (x0 >= x1 || y0 >= y1) return;

        float cx = 0.5f * static_cast<float>(rc.left + rc.right);
        float cy = 0.5f * static_cast<float>(rc.top + rc.bottom);
        float rw = 0.5f * static_cast<float>(rc.right - rc.left);
        float rh = 0.5f * static_cast<float>(rc.bottom - rc.top);
        float rad = std::max(0.0f, std::min(radius, std::min(rw, rh)));
        float hx = rw - rad;
        float hy = rh - rad;

        for (int py = y0; py < y1; ++py) {
            float dy = std::fabs((static_cast<float>(py) + 0.5f) - cy) - hy;
            uint32_t *row = bits_ + py * w_;
            for (int px = x0; px < x1; ++px) {
                float dx = std::fabs((static_cast<float>(px) + 0.5f) - cx) - hx;
                float dist = 0.0f;
                if (dx <= 0.0f && dy <= 0.0f) {
                    dist = std::max(dx, dy) - rad;
                } else {
                    float cdx = std::max(dx, 0.0f);
                    float cdy = std::max(dy, 0.0f);
                    dist = std::sqrt(cdx * cdx + cdy * cdy) - rad;
                }
                float cov = std::clamp(0.5f - dist, 0.0f, 1.0f);
                if (cov <= 0.0f) continue;
                uint32_t ea = static_cast<uint32_t>(static_cast<float>(a) * cov + 0.5f);
                if (ea > 0) blend_pixel(row[px], r, g, b, ea);
            }
        }
    }

    void stroke_border_1px(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (!bits_ || w_ < 2 || h_ < 2) return;
        for (int x = 0; x < w_; ++x) {
            blend_pixel(bits_[x], r, g, b, a);
            blend_pixel(bits_[(h_ - 1) * w_ + x], r, g, b, a);
        }
        for (int y = 1; y < h_ - 1; ++y) {
            blend_pixel(bits_[y * w_], r, g, b, a);
            blend_pixel(bits_[y * w_ + (w_ - 1)], r, g, b, a);
        }
    }

    void draw_text(HFONT font, const std::wstring &text, RECT rc, UINT flags,
                   uint8_t r, uint8_t g, uint8_t b) {
        if (!bits_ || !mask_bits_ || text.empty()) return;
        int x0 = std::clamp(static_cast<int>(rc.left), 0, w_);
        int y0 = std::clamp(static_cast<int>(rc.top), 0, h_);
        int x1 = std::clamp(static_cast<int>(rc.right), 0, w_);
        int y1 = std::clamp(static_cast<int>(rc.bottom), 0, h_);
        if (x0 >= x1 || y0 >= y1) return;

        for (int y = y0; y < y1; ++y) {
            std::memset(mask_bits_ + y * w_ + x0, 0, static_cast<size_t>(x1 - x0) * sizeof(uint32_t));
        }

        HFONT old = font ? static_cast<HFONT>(SelectObject(mask_dc_, font)) : nullptr;
        DrawTextW(mask_dc_, text.c_str(), static_cast<int>(text.size()), &rc, flags);
        if (old) SelectObject(mask_dc_, old);

        for (int y = y0; y < y1; ++y) {
            const uint32_t *mrow = mask_bits_ + y * w_;
            uint32_t *drow = bits_ + y * w_;
            for (int x = x0; x < x1; ++x) {
                uint32_t m = mrow[x];
                if ((m & 0x00FFFFFF) == 0) continue;
                uint32_t mr = (m >> 16) & 0xFF;
                uint32_t mg = (m >> 8) & 0xFF;
                uint32_t mb = m & 0xFF;
                uint32_t cov = (mr + 2 * mg + mb) >> 2;
                if (cov > 0) blend_pixel(drow[x], r, g, b, cov);
            }
        }
    }

    void fill_hline(int x0, int x1, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (!bits_ || a == 0 || y < 0 || y >= h_) return;
        int sx = std::max(0, x0);
        int ex = std::min(w_, x1);
        uint32_t *row = bits_ + y * w_;
        for (int x = sx; x < ex; ++x) blend_pixel(row[x], r, g, b, a);
    }

    void stroke_round_rect(const RECT &rc, float radius, float thickness,
                           uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (!bits_ || a == 0 || thickness <= 0.0f) return;
        int pad = static_cast<int>(std::ceil(thickness)) + 1;
        int x0 = std::max(0, static_cast<int>(rc.left) - pad);
        int y0 = std::max(0, static_cast<int>(rc.top) - pad);
        int x1 = std::min(w_, static_cast<int>(rc.right) + pad);
        int y1 = std::min(h_, static_cast<int>(rc.bottom) + pad);
        if (x0 >= x1 || y0 >= y1) return;

        float cx = 0.5f * static_cast<float>(rc.left + rc.right);
        float cy = 0.5f * static_cast<float>(rc.top + rc.bottom);
        float rw = 0.5f * static_cast<float>(rc.right - rc.left);
        float rh = 0.5f * static_cast<float>(rc.bottom - rc.top);
        float rad = std::max(0.0f, std::min(radius, std::min(rw, rh)));
        float hx = rw - rad;
        float hy = rh - rad;
        float halfT = 0.5f * thickness;

        for (int py = y0; py < y1; ++py) {
            float dy = std::fabs((static_cast<float>(py) + 0.5f) - cy) - hy;
            uint32_t *row = bits_ + py * w_;
            for (int px = x0; px < x1; ++px) {
                float dx = std::fabs((static_cast<float>(px) + 0.5f) - cx) - hx;
                float dist = (dx <= 0.0f && dy <= 0.0f)
                                 ? (std::max(dx, dy) - rad)
                                 : (std::sqrt(std::max(dx, 0.0f) * std::max(dx, 0.0f) +
                                              std::max(dy, 0.0f) * std::max(dy, 0.0f)) - rad);
                float cov = std::clamp(0.5f - (std::fabs(dist) - halfT), 0.0f, 1.0f);
                if (cov <= 0.0f) continue;
                uint32_t ea = static_cast<uint32_t>(static_cast<float>(a) * cov + 0.5f);
                if (ea > 0) blend_pixel(row[px], r, g, b, ea);
            }
        }
    }

    void fill_circle(float cx, float cy, float rad, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (!bits_ || a == 0 || rad <= 0.0f) return;
        int x0 = std::max(0, static_cast<int>(std::floor(cx - rad - 1.5f)));
        int y0 = std::max(0, static_cast<int>(std::floor(cy - rad - 1.5f)));
        int x1 = std::min(w_, static_cast<int>(std::ceil(cx + rad + 1.5f)));
        int y1 = std::min(h_, static_cast<int>(std::ceil(cy + rad + 1.5f)));
        for (int py = y0; py < y1; ++py) {
            float dy = (static_cast<float>(py) + 0.5f) - cy;
            uint32_t *row = bits_ + py * w_;
            for (int px = x0; px < x1; ++px) {
                float dx = (static_cast<float>(px) + 0.5f) - cx;
                float dist = std::sqrt(dx * dx + dy * dy) - rad;
                float cov = std::clamp(0.5f - dist, 0.0f, 1.0f);
                if (cov <= 0.0f) continue;
                uint32_t ea = static_cast<uint32_t>(static_cast<float>(a) * cov + 0.5f);
                if (ea > 0) blend_pixel(row[px], r, g, b, ea);
            }
        }
    }

    void draw_segment(float ax, float ay, float bx, float by, float thickness,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (!bits_ || a == 0 || thickness <= 0.0f) return;
        float halfT = 0.5f * thickness;
        int pad = static_cast<int>(std::ceil(halfT)) + 2;
        int x0 = std::max(0, static_cast<int>(std::floor(std::min(ax, bx))) - pad);
        int y0 = std::max(0, static_cast<int>(std::floor(std::min(ay, by))) - pad);
        int x1 = std::min(w_, static_cast<int>(std::ceil(std::max(ax, bx))) + pad);
        int y1 = std::min(h_, static_cast<int>(std::ceil(std::max(ay, by))) + pad);
        float vx = bx - ax;
        float vy = by - ay;
        float len2 = vx * vx + vy * vy;
        for (int py = y0; py < y1; ++py) {
            float ppy = static_cast<float>(py) + 0.5f;
            uint32_t *row = bits_ + py * w_;
            for (int px = x0; px < x1; ++px) {
                float ppx = static_cast<float>(px) + 0.5f;
                float t = (len2 > 1e-4f)
                              ? std::clamp(((ppx - ax) * vx + (ppy - ay) * vy) / len2, 0.0f, 1.0f)
                              : 0.0f;
                float dx = ppx - (ax + t * vx);
                float dy = ppy - (ay + t * vy);
                float dist = std::sqrt(dx * dx + dy * dy) - halfT;
                float cov = std::clamp(0.5f - dist, 0.0f, 1.0f);
                if (cov <= 0.0f) continue;
                uint32_t ea = static_cast<uint32_t>(static_cast<float>(a) * cov + 0.5f);
                if (ea > 0) blend_pixel(row[px], r, g, b, ea);
            }
        }
    }

    void draw_happy_eye(float cx, float cy, float rx, float ry, float thickness,
                        uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        draw_segment(cx - rx, cy + ry * 0.45f, cx, cy - ry * 0.55f, thickness, r, g, b, a);
        draw_segment(cx, cy - ry * 0.55f, cx + rx, cy + ry * 0.45f, thickness, r, g, b, a);
    }

    void draw_robot_icon(const RECT &rc, bool dark, bool active, bool hovered) {
        float w = static_cast<float>(rc.right - rc.left);
        float h = static_cast<float>(rc.bottom - rc.top);
        if (w <= 4.0f || h <= 4.0f) return;
        float s = std::min(w, h);
        float cx = 0.5f * static_cast<float>(rc.left + rc.right);
        float cy = 0.5f * static_cast<float>(rc.top + rc.bottom);

        // 主體色與面罩色（idle / hover / active 三態）
        uint8_t bodyR = active ? (dark ? 96 : 37) : (hovered ? (dark ? 125 : 59) : (dark ? 148 : 100));
        uint8_t bodyG = active ? (dark ? 165 : 99) : (hovered ? (dark ? 186 : 130) : (dark ? 163 : 116));
        uint8_t bodyB = active ? (dark ? 250 : 235) : (hovered ? (dark ? 252 : 246) : (dark ? 184 : 139));

        uint8_t visorR = active ? 17 : (dark ? 28 : 30);
        uint8_t visorG = active ? 24 : (dark ? 35 : 41);
        uint8_t visorB = active ? 39 : (dark ? 48 : 59);

        uint8_t eyeR = (active || hovered) ? 103 : (dark ? 226 : 241);
        uint8_t eyeG = (active || hovered) ? 232 : (dark ? 232 : 245);
        uint8_t eyeB = (active || hovered) ? 249 : (dark ? 240 : 249);

        // 天線＋發光頂珠
        float antTopY = cy - s * 0.39f;
        float headTopY = cy - s * 0.16f;
        draw_segment(cx, antTopY + s * 0.05f, cx, headTopY + s * 0.02f, std::max(1.2f, s * 0.07f),
                     bodyR, bodyG, bodyB, 255);
        if (active || hovered) {
            fill_circle(cx, antTopY + s * 0.02f, s * 0.13f, 56, 189, 248, active ? 90 : 55);
        }
        fill_circle(cx, antTopY + s * 0.02f, std::max(1.4f, s * 0.08f),
                    (active || hovered) ? 56 : bodyR,
                    (active || hovered) ? 189 : bodyG,
                    (active || hovered) ? 248 : bodyB, 255);

        // 左右小耳
        RECT earL{ static_cast<LONG>(std::lround(cx - s * 0.42f)), static_cast<LONG>(std::lround(cy + s * 0.01f)),
                   static_cast<LONG>(std::lround(cx - s * 0.28f)), static_cast<LONG>(std::lround(cy + s * 0.22f)) };
        RECT earR{ static_cast<LONG>(std::lround(cx + s * 0.28f)), static_cast<LONG>(std::lround(cy + s * 0.01f)),
                   static_cast<LONG>(std::lround(cx + s * 0.42f)), static_cast<LONG>(std::lround(cy + s * 0.22f)) };
        fill_round_rect(earL, s * 0.07f, bodyR, bodyG, bodyB, 235);
        fill_round_rect(earR, s * 0.07f, bodyR, bodyG, bodyB, 235);

        // 圓角頭部
        RECT head{ static_cast<LONG>(std::lround(cx - s * 0.34f)), static_cast<LONG>(std::lround(headTopY)),
                   static_cast<LONG>(std::lround(cx + s * 0.34f)), static_cast<LONG>(std::lround(cy + s * 0.36f)) };
        fill_round_rect(head, s * 0.19f, bodyR, bodyG, bodyB, 255);

        // 弧形暗色面罩螢幕
        RECT visor{ static_cast<LONG>(std::lround(cx - s * 0.25f)), static_cast<LONG>(std::lround(cy - s * 0.04f)),
                    static_cast<LONG>(std::lround(cx + s * 0.25f)), static_cast<LONG>(std::lround(cy + s * 0.25f)) };
        fill_round_rect(visor, s * 0.11f, visorR, visorG, visorB, 255);

        // 表情雙眼（idle 圓眼 / hover・active 微笑弧眼）
        float eyeY = cy + s * 0.105f;
        float eyeDx = s * 0.115f;
        if (active || hovered) {
            float eth = std::max(1.2f, s * 0.068f);
            draw_happy_eye(cx - eyeDx, eyeY, s * 0.068f, s * 0.065f, eth, eyeR, eyeG, eyeB, 255);
            draw_happy_eye(cx + eyeDx, eyeY, s * 0.068f, s * 0.065f, eth, eyeR, eyeG, eyeB, 255);
        } else {
            float er = std::max(1.25f, s * 0.062f);
            fill_circle(cx - eyeDx, eyeY, er, eyeR, eyeG, eyeB, 255);
            fill_circle(cx + eyeDx, eyeY, er, eyeR, eyeG, eyeB, 255);
        }
    }

    void draw_gear_icon(const RECT &rc, bool dark, bool hovered) {
        float w = static_cast<float>(rc.right - rc.left);
        float h = static_cast<float>(rc.bottom - rc.top);
        if (w <= 4.0f || h <= 4.0f) return;
        float s = std::min(w, h);
        float cx = 0.5f * static_cast<float>(rc.left + rc.right);
        float cy = 0.5f * static_cast<float>(rc.top + rc.bottom);
        uint8_t cr = hovered ? (dark ? 226 : 37) : (dark ? 148 : 115);
        uint8_t cg = hovered ? (dark ? 232 : 99) : (dark ? 163 : 128);
        uint8_t cb = hovered ? (dark ? 240 : 235) : (dark ? 184 : 145);

        float rInner = s * 0.21f;
        float rOuter = s * 0.34f;
        float toothW = std::max(1.4f, s * 0.115f);
        for (int i = 0; i < 8; ++i) {
            float ang = static_cast<float>(i) * 0.78539816f;
            float ca = std::cos(ang), sa = std::sin(ang);
            draw_segment(cx + ca * rInner, cy + sa * rInner,
                         cx + ca * rOuter, cy + sa * rOuter, toothW, cr, cg, cb, 255);
        }
        RECT ring{ static_cast<LONG>(std::lround(cx - s * 0.25f)), static_cast<LONG>(std::lround(cy - s * 0.25f)),
                   static_cast<LONG>(std::lround(cx + s * 0.25f)), static_cast<LONG>(std::lround(cy + s * 0.25f)) };
        stroke_round_rect(ring, s * 0.25f, std::max(1.6f, s * 0.115f), cr, cg, cb, 255);
    }

    HDC dc() const { return dc_; }
    int width() const { return w_; }
    int height() const { return h_; }

private:
    static inline void blend_pixel(uint32_t &dst, uint32_t sr, uint32_t sg, uint32_t sb, uint32_t sa) {
        if (sa >= 255) {
            dst = (0xFFu << 24) | (sr << 16) | (sg << 8) | sb;
            return;
        }
        uint32_t inv = 255 - sa;
        uint32_t da = (dst >> 24) & 0xFF;
        uint32_t dr = (dst >> 16) & 0xFF;
        uint32_t dg = (dst >> 8) & 0xFF;
        uint32_t db = dst & 0xFF;

        uint32_t or_ = (sr * sa + dr * inv + 127) / 255;
        uint32_t og  = (sg * sa + dg * inv + 127) / 255;
        uint32_t ob  = (sb * sa + db * inv + 127) / 255;
        uint32_t oa  = sa + (da * inv + 127) / 255;
        if (oa > 255) oa = 255;
        dst = (oa << 24) | (or_ << 16) | (og << 8) | ob;
    }

    HDC dc_ = nullptr;
    HDC mask_dc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HBITMAP mask_dib_ = nullptr;
    HBITMAP old_bmp_ = nullptr;
    HBITMAP old_mask_bmp_ = nullptr;
    uint32_t *bits_ = nullptr;
    uint32_t *mask_bits_ = nullptr;
    int w_ = 0;
    int h_ = 0;
};

// 切換中／英模式時的圓角毛玻璃浮動膠囊（750ms 自動隱藏，滑鼠完全穿透不搶焦點）
class ModeIndicatorWindow {
public:
    ~ModeIndicatorWindow() { destroy(); }

    static void unregister_class() {
        if (g_toastClassRegistered.exchange(false)) {
            UnregisterClassW(kToastClassName, g_hInst);
        }
    }

    void show_mode(bool english_mode, int theme_mode, const RECT *anchorOpt) {
        if (!ensure_window()) return;
        english_ = english_mode;
        dark_ = cedryu::win::resolve_dark_mode(theme_mode);
        backdrop_ = DwmHelper::instance().apply_win11_acrylic(hwnd_, dark_);
        ensure_font();

        int w = scale(74);
        int h = scale(36);

        POINT pt{};
        if (anchorOpt && (anchorOpt->right > anchorOpt->left || anchorOpt->bottom > anchorOpt->top)) {
            pt.x = anchorOpt->left;
            pt.y = anchorOpt->bottom + scale(6);
        } else if (!GetCursorPos(&pt)) {
            pt.x = 200;
            pt.y = 200;
        } else {
            pt.x += scale(14);
            pt.y += scale(18);
        }

        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            if (pt.x + w > mi.rcWork.right) pt.x = mi.rcWork.right - w - scale(8);
            if (pt.x < mi.rcWork.left) pt.x = mi.rcWork.left + scale(8);
            if (pt.y + h > mi.rcWork.bottom) pt.y = mi.rcWork.bottom - h - scale(8);
            if (pt.y < mi.rcWork.top) pt.y = mi.rcWork.top + scale(8);
        }

        SetWindowPos(hwnd_, HWND_TOPMOST, pt.x, pt.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(hwnd_, nullptr, FALSE);
        SetTimer(hwnd_, 1, 750, nullptr);
    }

    void hide() {
        if (hwnd_) {
            KillTimer(hwnd_, 1);
            if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
        }
    }

    void destroy() {
        if (hwnd_) {
            KillTimer(hwnd_, 1);
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
        if (font_) {
            DeleteObject(font_);
            font_ = nullptr;
        }
        canvas_.reset();
    }

private:
    static bool ensure_class() {
        if (g_toastClassRegistered.load()) return true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = g_hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kToastClassName;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        g_toastClassRegistered.store(true);
        return true;
    }

    bool ensure_window() {
        if (hwnd_) return true;
        if (!ensure_class()) return false;
        hwnd_ = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            kToastClassName, L"", WS_POPUP,
            0, 0, 74, 36, nullptr, nullptr, g_hInst, this);
        if (hwnd_) dpi_ = get_window_dpi_safe(hwnd_);
        return hwnd_ != nullptr;
    }

    void ensure_font() {
        UINT cur = get_window_dpi_safe(hwnd_);
        if (font_ && cur == dpi_) return;
        dpi_ = cur;
        if (font_) DeleteObject(font_);
        int h = -MulDiv(11, static_cast<int>(dpi_), 96);
        font_ = CreateFontW(h, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                            L"Microsoft JhengHei UI");
    }

    int scale(int px) const { return MulDiv(px, static_cast<int>(dpi_), 96); }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        auto *self = reinterpret_cast<ModeIndicatorWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
            case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
            case WM_ERASEBKGND: return 1;
            case WM_TIMER:
                self->hide();
                return 0;
            case WM_PAINT:
                self->on_paint(hwnd);
                return 0;
            default:
                return DefWindowProcW(hwnd, msg, wp, lp);
        }
    }

    void on_paint(HWND hwnd) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (canvas_.ensure(w, h)) {
            uint8_t bgA = backdrop_ ? (dark_ ? 168 : 185) : 255;
            if (dark_) canvas_.clear(30, 33, 40, bgA);
            else canvas_.clear(248, 250, 253, bgA);

            RECT dotRc{ scale(10), (h - scale(8)) / 2, scale(18), (h + scale(8)) / 2 };
            if (english_) {
                canvas_.fill_round_rect(dotRc, static_cast<float>(scale(4)), 148, 163, 184, 240);
            } else {
                canvas_.fill_round_rect(dotRc, static_cast<float>(scale(4)),
                                        dark_ ? 96 : 37, dark_ ? 165 : 99, dark_ ? 250 : 235, 255);
            }

            RECT txtRc{ scale(22), 0, w - scale(8), h };
            std::wstring label = english_ ? L"英文" : L"中文";
            if (dark_) canvas_.draw_text(font_, label, txtRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 243, 244, 246);
            else canvas_.draw_text(font_, label, txtRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 23, 30, 44);

            if (!backdrop_) {
                if (dark_) canvas_.stroke_border_1px(68, 75, 88, 255);
                else canvas_.stroke_border_1px(210, 216, 226, 255);
            }
            BitBlt(hdc, 0, 0, w, h, canvas_.dc(), 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
    }

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
    bool english_ = false;
    bool dark_ = false;
    bool backdrop_ = false;
    ArgbCanvas canvas_;
};

static const wchar_t *kBubbleTipClassName = L"CedryuTypeBubbleTipWnd";
std::atomic<bool> g_bubbleTipClassRegistered{false};

// 輕量圓角浮動泡泡（用於 Hover Tooltip 與動作結果 Toast，免動 ModeToastWindow）
class MiniBubbleWindow {
public:
    ~MiniBubbleWindow() { destroy(); }

    static void unregister_class() {
        if (g_bubbleTipClassRegistered.exchange(false)) {
            UnregisterClassW(kBubbleTipClassName, g_hInst);
        }
    }

    void show(const RECT &anchorScreen, const std::wstring &text, bool dark,
              bool accent, UINT durationMs, bool preferAbove) {
        if (text.empty() || !ensure_window()) return;
        text_ = text;
        dark_ = dark;
        accent_ = accent;
        if (!theme_init_ || applied_dark_ != dark_) {
            applied_dark_ = dark_;
            backdrop_ = DwmHelper::instance().apply_win11_acrylic(hwnd_, dark_);
            theme_init_ = true;
        }
        ensure_font();

        HDC hdc = GetDC(hwnd_);
        SIZE sz{};
        HFONT old = static_cast<HFONT>(SelectObject(hdc, font_));
        GetTextExtentPoint32W(hdc, text_.c_str(), static_cast<int>(text_.size()), &sz);
        SelectObject(hdc, old);
        ReleaseDC(hwnd_, hdc);

        int w = sz.cx + scale(20);
        int h = std::max(scale(26), static_cast<int>(sz.cy) + scale(10));
        int ax = (anchorScreen.left + anchorScreen.right) / 2;
        int x = ax - w / 2;
        int y = preferAbove ? (anchorScreen.top - h - scale(6)) : (anchorScreen.bottom + scale(6));

        POINT pt{ ax, anchorScreen.top };
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            if (x + w > mi.rcWork.right - scale(4)) x = mi.rcWork.right - w - scale(4);
            if (x < mi.rcWork.left + scale(4)) x = mi.rcWork.left + scale(4);
            if (preferAbove && y < mi.rcWork.top + scale(4)) y = anchorScreen.bottom + scale(6);
            if (!preferAbove && y + h > mi.rcWork.bottom - scale(4)) y = anchorScreen.top - h - scale(6);
            if (y < mi.rcWork.top + scale(4)) y = mi.rcWork.top + scale(4);
        }

        KillTimer(hwnd_, 1);
        SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(hwnd_, nullptr, FALSE);
        if (durationMs > 0) {
            SetTimer(hwnd_, 1, durationMs, nullptr);
        }
    }

    void hide() {
        if (hwnd_) {
            KillTimer(hwnd_, 1);
            if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
        }
    }

    void destroy() {
        if (hwnd_) {
            KillTimer(hwnd_, 1);
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
        if (font_) { DeleteObject(font_); font_ = nullptr; }
        canvas_.reset();
        theme_init_ = false;
    }

private:
    static bool ensure_class() {
        if (g_bubbleTipClassRegistered.load()) return true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = g_hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kBubbleTipClassName;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        g_bubbleTipClassRegistered.store(true);
        return true;
    }

    bool ensure_window() {
        if (hwnd_) return true;
        if (!ensure_class()) return false;
        hwnd_ = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            kBubbleTipClassName, L"", WS_POPUP,
            0, 0, 100, 28, nullptr, nullptr, g_hInst, this);
        if (hwnd_) dpi_ = get_window_dpi_safe(hwnd_);
        return hwnd_ != nullptr;
    }

    void ensure_font() {
        UINT curDpi = get_window_dpi_safe(hwnd_);
        if (font_ && curDpi == dpi_) return;
        dpi_ = curDpi;
        if (font_) DeleteObject(font_);
        int h = -MulDiv(9, static_cast<int>(dpi_), 96);
        font_ = CreateFontW(h, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft JhengHei UI");
    }

    int scale(int px) const { return MulDiv(px, static_cast<int>(dpi_), 96); }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        auto *self = reinterpret_cast<MiniBubbleWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        switch (msg) {
            case WM_MOUSEACTIVATE:
                return MA_NOACTIVATE;
            case WM_ERASEBKGND:
                return 1;
            case WM_TIMER:
                self->hide();
                return 0;
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC hdc = BeginPaint(hwnd, &ps);
                RECT rc{};
                GetClientRect(hwnd, &rc);
                int w = rc.right - rc.left;
                int h = rc.bottom - rc.top;
                if (self->canvas_.ensure(w, h)) {
                    uint8_t a = self->backdrop_ ? (self->dark_ ? 215 : 228) : 255;
                    if (self->dark_) self->canvas_.clear(22, 27, 36, a);
                    else self->canvas_.clear(255, 255, 255, a);
                    if (self->accent_) {
                        if (self->dark_) self->canvas_.stroke_border_1px(59, 130, 246, 175);
                        else self->canvas_.stroke_border_1px(37, 99, 235, 130);
                    } else if (!self->backdrop_) {
                        if (self->dark_) self->canvas_.stroke_border_1px(64, 72, 88, 255);
                        else self->canvas_.stroke_border_1px(203, 213, 225, 255);
                    }
                    self->canvas_.draw_text(
                        self->font_, self->text_, rc,
                        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                        self->accent_ ? (self->dark_ ? 147 : 29) : (self->dark_ ? 236 : 30),
                        self->accent_ ? (self->dark_ ? 197 : 78) : (self->dark_ ? 240 : 41),
                        self->accent_ ? (self->dark_ ? 253 : 216) : (self->dark_ ? 246 : 59));
                    BitBlt(hdc, 0, 0, w, h, self->canvas_.dc(), 0, 0, SRCCOPY);
                }
                EndPaint(hwnd, &ps);
                return 0;
            }
            default:
                return DefWindowProcW(hwnd, msg, wp, lp);
        }
    }

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
    std::wstring text_;
    bool dark_ = false;
    bool accent_ = false;
    bool applied_dark_ = false;
    bool backdrop_ = false;
    bool theme_init_ = false;
    ArgbCanvas canvas_;
};

class ICandidateClickHandler {
public:
    virtual ~ICandidateClickHandler() = default;
    virtual void on_candidate_clicked(size_t index) = 0;
    virtual void on_open_settings() = 0;
    virtual void on_toggle_assistant() = 0;
    virtual void on_select_assistant_tab(int tab_index) = 0;
};

class CandidateWindow {
public:
    CandidateWindow() = default;
    ~CandidateWindow() { destroy(); }

    static void unregister_class() {
        MiniBubbleWindow::unregister_class();
        if (g_candClassRegistered.exchange(false)) {
            UnregisterClassW(kCandClassName, g_hInst);
        }
    }

    void set_click_handler(ICandidateClickHandler *handler) { handler_ = handler; }

    void set_style(bool vertical, int theme_mode) {
        vertical_ = vertical;
        theme_mode_ = theme_mode;
    }

    void show_result_toast(const std::wstring &msg, bool accent = true) {
        bool wantDark = cedryu::win::resolve_dark_mode(theme_mode_);
        RECT ref = last_anchor_;
        if (ref.right <= ref.left && ref.bottom <= ref.top) {
            POINT pt{};
            if (!GetCursorPos(&pt)) { pt.x = 240; pt.y = 240; }
            ref = RECT{ pt.x, pt.y, pt.x + 2, pt.y + 18 };
        }
        result_toast_.show(ref, msg, wantDark, accent, 1650, false);
    }

    void show(const RECT &anchor, const std::vector<cedryu::win::CandidateItem> &items,
              int32_t cursor, const std::wstring &preedit = {}) {
        last_anchor_ = anchor;
        if (items.empty()) {
            hide();
            return;
        }
        if (!ensure_window()) return;

        bool wantDark = cedryu::win::resolve_dark_mode(theme_mode_);
        if (!theme_initialized_ || wantDark != dark_) {
            dark_ = wantDark;
            backdrop_ = DwmHelper::instance().apply_win11_acrylic(hwnd_, dark_);
            theme_initialized_ = true;
        }

        // 解析是否為「Cedryu 小助理」氣泡卡片模式與目前分頁
        assistant_mode_ = (preedit.find(L"Cedryu 小助理") != std::wstring::npos);
        assistant_tab_ = 0;
        symbol_subcat_.clear();
        if (assistant_mode_) {
            if (preedit.find(L"［工具］") != std::wstring::npos) {
                assistant_tab_ = 1;
            } else if (preedit.find(L"［潤飾］") != std::wstring::npos) {
                assistant_tab_ = 2;
            } else if (preedit.find(L"［快捷詞］") != std::wstring::npos) {
                assistant_tab_ = 3;
            } else if (auto pos = preedit.find(L"［符號·"); pos != std::wstring::npos) {
                assistant_tab_ = 4;
                size_t start = pos + 4;
                size_t end = preedit.find(L'］', start);
                if (end != std::wstring::npos && end > start) {
                    symbol_subcat_ = preedit.substr(start, end - start);
                }
            }
        }

        items_ = items;
        item_tags_.assign(items_.size(), L"");
        item_previews_.assign(items_.size(), L"");
        for (size_t i = 0; i < items_.size(); ++i) {
            if (assistant_mode_) {
                size_t sep = items_[i].comment.find(L'｜');
                if (sep != std::wstring::npos) {
                    item_tags_[i] = items_[i].comment.substr(0, sep);
                    item_previews_[i] = items_[i].comment.substr(sep + 1);
                } else {
                    item_tags_[i] = items_[i].comment;
                }
            } else {
                item_tags_[i] = items_[i].comment;
            }
        }

        cursor_ = std::max(0, std::min(static_cast<int>(cursor), static_cast<int>(items_.size()) - 1));
        if (hover_idx_ >= static_cast<int>(items_.size())) hover_idx_ = -1;
        ensure_fonts();

        HDC hdc = GetDC(hwnd_);
        int outerPadX = scale(10);
        int outerPadY = scale(8);
        int btnSize = scale(24);
        int btnGap = scale(4);
        int iconAreaW = btnSize * 2 + btnGap;
        item_rects_.assign(items_.size(), RECT{});
        for (int t = 0; t < 5; ++t) tab_rects_[t] = RECT{};

        int w = 0;
        int h = 0;

        if (assistant_mode_) {
            static const wchar_t *kTabLabels[5] = { L"常用", L"工具", L"潤飾", L"快捷詞", L"符號" };
            int headerH = scale(38);
            int tabBarH = scale(32);
            int footerH = scale(26);

            if (assistant_tab_ == 4) {
                // 符號分頁：俐落 3×3 鍵帽方格
                w = scale(388);
                int gridPadX = outerPadX;
                int gridTop = headerH + tabBarH + scale(8);
                int gap = scale(6);
                int cols = 3;
                int tileW = (w - gridPadX * 2 - gap * (cols - 1)) / cols;
                int tileH = scale(46);
                int rows = std::max(1, (static_cast<int>(items_.size()) + cols - 1) / cols);
                for (size_t i = 0; i < items_.size(); ++i) {
                    int r = static_cast<int>(i) / cols;
                    int c = static_cast<int>(i) % cols;
                    int lx = gridPadX + c * (tileW + gap);
                    int ty = gridTop + r * (tileH + gap);
                    item_rects_[i] = RECT{ lx, ty, lx + tileW, ty + tileH };
                }
                h = gridTop + rows * tileH + (rows - 1) * gap + scale(10) + footerH;
            } else {
                // 雙欄清單：動作名稱＋分類色標｜右側即時預覽
                int maxRowW = scale(376);
                int rowH = scale(34);
                int rowGap = scale(3);

                for (size_t i = 0; i < items_.size(); ++i) {
                    SIZE szLbl{}, szTag{}, szPrev{};
                    HFONT old = static_cast<HFONT>(SelectObject(hdc, font_));
                    GetTextExtentPoint32W(hdc, items_[i].text.c_str(),
                                          static_cast<int>(items_[i].text.size()), &szLbl);
                    SelectObject(hdc, small_font_);
                    if (!item_tags_[i].empty()) {
                        GetTextExtentPoint32W(hdc, item_tags_[i].c_str(),
                                              static_cast<int>(item_tags_[i].size()), &szTag);
                    }
                    if (!item_previews_[i].empty()) {
                        GetTextExtentPoint32W(hdc, item_previews_[i].c_str(),
                                              static_cast<int>(item_previews_[i].size()), &szPrev);
                    }
                    SelectObject(hdc, old);
                    int tagW = item_tags_[i].empty() ? 0 : (szTag.cx + scale(14) + scale(8));
                    int prevW = item_previews_[i].empty() ? 0 : (szPrev.cx + scale(16));
                    int rw = outerPadX * 2 + scale(32) + tagW + szLbl.cx + prevW + scale(18);
                    if (rw > maxRowW) maxRowW = rw;
                }
                w = std::clamp(maxRowW, scale(388), scale(492));
                int listTop = headerH + tabBarH + scale(7);
                for (size_t i = 0; i < items_.size(); ++i) {
                    int ty = listTop + static_cast<int>(i) * (rowH + rowGap);
                    item_rects_[i] = RECT{ outerPadX, ty, w - outerPadX, ty + rowH };
                }
                h = listTop + static_cast<int>(items_.size()) * rowH +
                    std::max(0, static_cast<int>(items_.size()) - 1) * rowGap + scale(8) + footerH;
            }

            // 標題列按鈕與 4 個分頁膠囊
            header_h_ = headerH;
            tab_bar_bottom_ = headerH + tabBarH;
            footer_top_ = h - footerH;

            gear_rect_ = RECT{ w - outerPadX - btnSize, (headerH - btnSize) / 2,
                               w - outerPadX, (headerH + btnSize) / 2 };
            bot_rect_ = RECT{ gear_rect_.left - btnGap - btnSize, gear_rect_.top,
                              gear_rect_.left - btnGap, gear_rect_.bottom };

            int tabGap = scale(5);
            int tabW = (w - outerPadX * 2 - tabGap * 4) / 5;
            int tabTop = headerH + scale(2);
            int tabBot = tab_bar_bottom_ - scale(5);
            for (int t = 0; t < 5; ++t) {
                (void)kTabLabels[t];
                int lx = outerPadX + t * (tabW + tabGap);
                tab_rects_[t] = RECT{ lx, tabTop, lx + tabW, tabBot };
            }
        } else if (vertical_) {
            int maxContentW = scale(206);
            int rowH = scale(32);
            int gapCol = scale(16);

            for (size_t i = 0; i < items_.size(); ++i) {
                SIZE szTxt{}, szCmt{};
                HFONT old = static_cast<HFONT>(SelectObject(hdc, small_font_));
                if (!item_tags_[i].empty()) {
                    GetTextExtentPoint32W(hdc, item_tags_[i].c_str(),
                                          static_cast<int>(item_tags_[i].size()), &szCmt);
                }
                SelectObject(hdc, font_);
                GetTextExtentPoint32W(hdc, items_[i].text.c_str(),
                                      static_cast<int>(items_[i].text.size()), &szTxt);
                SelectObject(hdc, old);

                int rowW = scale(28) + szTxt.cx + scale(14);
                if (!item_tags_[i].empty()) rowW += gapCol + szCmt.cx + scale(14);
                if (i == 0) rowW += iconAreaW + scale(8);
                if (szTxt.cy + scale(12) > rowH) rowH = szTxt.cy + scale(12);
                if (rowW > maxContentW) maxContentW = rowW;
            }

            int rowGap = scale(2);
            w = std::min(maxContentW + outerPadX * 2, scale(540));
            h = outerPadY * 2 + static_cast<int>(items_.size()) * rowH +
                std::max(0, static_cast<int>(items_.size()) - 1) * rowGap;

            for (size_t i = 0; i < items_.size(); ++i) {
                int top = outerPadY + static_cast<int>(i) * (rowH + rowGap);
                int rightEdge = w - outerPadX - (i == 0 ? (iconAreaW + scale(6)) : 0);
                item_rects_[i] = RECT{ outerPadX, top, rightEdge, top + rowH };
            }
            gear_rect_ = RECT{ w - outerPadX - btnSize, outerPadY + (rowH - btnSize) / 2,
                               w - outerPadX, outerPadY + (rowH + btnSize) / 2 };
            bot_rect_ = RECT{ gear_rect_.left - btnGap - btnSize, gear_rect_.top,
                              gear_rect_.left - btnGap, gear_rect_.bottom };
        } else {
            int chipH = scale(32);
            int chipGapX = scale(4);
            int chipGapY = scale(4);
            int maxBarW = scale(680);
            int curX = outerPadX;
            int curY = outerPadY;
            int maxLineRight = outerPadX;

            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring idxStr = std::to_wstring(i + 1);
                SIZE szIdx{}, szTxt{}, szCmt{};
                HFONT old = static_cast<HFONT>(SelectObject(hdc, small_font_));
                GetTextExtentPoint32W(hdc, idxStr.c_str(), static_cast<int>(idxStr.size()), &szIdx);
                if (!item_tags_[i].empty()) {
                    GetTextExtentPoint32W(hdc, item_tags_[i].c_str(),
                                          static_cast<int>(item_tags_[i].size()), &szCmt);
                }
                SelectObject(hdc, font_);
                GetTextExtentPoint32W(hdc, items_[i].text.c_str(),
                                      static_cast<int>(items_[i].text.size()), &szTxt);
                SelectObject(hdc, old);

                if (szTxt.cy + scale(12) > chipH) chipH = szTxt.cy + scale(12);
                int chipW = scale(12) + szIdx.cx + scale(6) + szTxt.cx + scale(12);
                if (!item_tags_[i].empty()) chipW += scale(6) + szCmt.cx + scale(8);

                if (i > 0 && curX + chipW + outerPadX > maxBarW) {
                    curX = outerPadX;
                    curY += chipH + chipGapY;
                }
                item_rects_[i] = RECT{ curX, curY, curX + chipW, curY + chipH };
                curX += chipW + chipGapX;
                if (curX > maxLineRight) maxLineRight = curX;
            }

            w = maxLineRight + scale(4) + iconAreaW + outerPadX;
            h = curY + chipH + outerPadY;
            gear_rect_ = RECT{ w - outerPadX - btnSize, outerPadY + (chipH - btnSize) / 2,
                               w - outerPadX, outerPadY + (chipH + btnSize) / 2 };
            bot_rect_ = RECT{ gear_rect_.left - btnGap - btnSize, gear_rect_.top,
                              gear_rect_.left - btnGap, gear_rect_.bottom };
        }

        ReleaseDC(hwnd_, hdc);

        int x = anchor.left;
        int y = anchor.bottom + scale(6);
        POINT pt{ anchor.left, anchor.bottom };
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            if (x + w > mi.rcWork.right) x = mi.rcWork.right - w - scale(6);
            if (x < mi.rcWork.left) x = mi.rcWork.left + scale(6);
            if (y + h > mi.rcWork.bottom) {
                int above = anchor.top - h - scale(6);
                y = above >= mi.rcWork.top ? above : (mi.rcWork.bottom - h - scale(6));
            }
            if (y < mi.rcWork.top) y = mi.rcWork.top + scale(6);
        }

        SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void hide() {
        hover_tip_.hide();
        if (hwnd_ && IsWindowVisible(hwnd_)) {
            ShowWindow(hwnd_, SW_HIDE);
        }
        items_.clear();
        item_tags_.clear();
        item_previews_.clear();
        item_rects_.clear();
        hover_idx_ = -1;
        hover_tab_ = -1;
        hover_gear_ = false;
        hover_bot_ = false;
        assistant_mode_ = false;
    }

    void destroy() {
        hover_tip_.destroy();
        result_toast_.destroy();
        if (hwnd_) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
        if (font_) { DeleteObject(font_); font_ = nullptr; }
        if (bold_font_) { DeleteObject(bold_font_); bold_font_ = nullptr; }
        if (small_font_) { DeleteObject(small_font_); small_font_ = nullptr; }
        if (sym_font_) { DeleteObject(sym_font_); sym_font_ = nullptr; }
        canvas_.reset();
        theme_initialized_ = false;
    }

private:
    static bool ensure_class() {
        if (g_candClassRegistered.load()) return true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = g_hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kCandClassName;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
        g_candClassRegistered.store(true);
        return true;
    }

    bool ensure_window() {
        if (hwnd_) return true;
        if (!ensure_class()) return false;
        hwnd_ = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
            kCandClassName, L"", WS_POPUP,
            0, 0, 120, 120, nullptr, nullptr, g_hInst, this);
        if (hwnd_) {
            dpi_ = get_window_dpi_safe(hwnd_);
            theme_initialized_ = false;
        }
        return hwnd_ != nullptr;
    }

    void ensure_fonts() {
        UINT curDpi = get_window_dpi_safe(hwnd_);
        if (font_ && bold_font_ && small_font_ && sym_font_ && curDpi == dpi_) return;
        dpi_ = curDpi;
        if (font_) DeleteObject(font_);
        if (bold_font_) DeleteObject(bold_font_);
        if (small_font_) DeleteObject(small_font_);
        if (sym_font_) DeleteObject(sym_font_);

        int mainH = -MulDiv(11, static_cast<int>(dpi_), 96);
        int smallH = -MulDiv(9, static_cast<int>(dpi_), 96);
        int symH = -MulDiv(16, static_cast<int>(dpi_), 96);
        font_ = CreateFontW(mainH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft JhengHei UI");
        bold_font_ = CreateFontW(mainH, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft JhengHei UI");
        small_font_ = CreateFontW(smallH, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft JhengHei UI");
        sym_font_ = CreateFontW(symH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft JhengHei UI");
    }

    int scale(int px) const { return MulDiv(px, static_cast<int>(dpi_), 96); }

    int hit_test_item(POINT pt) const {
        for (size_t i = 0; i < item_rects_.size(); ++i) {
            if (PtInRect(&item_rects_[i], pt)) return static_cast<int>(i);
        }
        return -1;
    }

    int hit_test_tab(POINT pt) const {
        if (!assistant_mode_) return -1;
        for (int t = 0; t < 5; ++t) {
            if (PtInRect(&tab_rects_[t], pt)) return t;
        }
        return -1;
    }

    RECT screen_rect_of(const RECT &clientRc) const {
        POINT p1{ clientRc.left, clientRc.top };
        POINT p2{ clientRc.right, clientRc.bottom };
        ClientToScreen(hwnd_, &p1);
        ClientToScreen(hwnd_, &p2);
        return RECT{ p1.x, p1.y, p2.x, p2.y };
    }

    void update_hover_tooltip() {
        if (hover_bot_) {
            hover_tip_.show(screen_rect_of(bot_rect_),
                            assistant_mode_ ? L"關閉小助理" : L"小助理 (Ctrl+/)",
                            dark_, assistant_mode_, 0, true);
        } else if (hover_gear_) {
            hover_tip_.show(screen_rect_of(gear_rect_), L"開啟設定", dark_, false, 0, true);
        } else {
            hover_tip_.hide();
        }
    }

    static void tag_colors(const std::wstring &tag, bool dark,
                           uint8_t &br, uint8_t &bg, uint8_t &bb, uint8_t &ba,
                           uint8_t &tr, uint8_t &tg, uint8_t &tb) {
        if (tag == L"剪貼簿") {
            br = 16; bg = 185; bb = 129; ba = dark ? 52 : 34;
            tr = dark ? 110 : 4; tg = dark ? 231 : 120; tb = dark ? 183 : 87;
        } else if (tag == L"語氣") {
            br = 236; bg = 72; bb = 153; ba = dark ? 56 : 32;
            tr = dark ? 249 : 190; tg = dark ? 168 : 24; tb = dark ? 212 : 93;
        } else if (tag == L"英文") {
            br = 6; bg = 182; bb = 212; ba = dark ? 54 : 32;
            tr = dark ? 103 : 14; tg = dark ? 232 : 116; tb = dark ? 249 : 144;
        } else if (tag == L"產生") {
            br = 168; bg = 85; bb = 247; ba = dark ? 56 : 30;
            tr = dark ? 216 : 109; tg = dark ? 180 : 40; tb = dark ? 254 : 217;
        } else if (tag == L"教學" || tag == L"設定" || tag == L"開啟資料夾") {
            br = 245; bg = 158; bb = 11; ba = dark ? 52 : 36;
            tr = dark ? 252 : 180; tg = dark ? 211 : 83; tb = dark ? 77 : 9;
        } else if (tag == L"ISO" || tag == L"日期" || tag == L"時間" ||
                   tag == L"+1天" || tag == L"+3天" || tag == L"週一" || tag == L"問候") {
            br = 59; bg = 130; bb = 246; ba = dark ? 56 : 30;
            tr = dark ? 147 : 29; tg = dark ? 197 : 78; tb = dark ? 253 : 216;
        } else {
            br = dark ? 255 : 71; bg = dark ? 255 : 85; bb = dark ? 255 : 105; ba = dark ? 24 : 22;
            tr = dark ? 190 : 71; tg = dark ? 202 : 85; tb = dark ? 220 : 105;
        }
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        auto *self = reinterpret_cast<CandidateWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
            case WM_MOUSEACTIVATE:
                return MA_NOACTIVATE;
            case WM_ERASEBKGND:
                return 1;
            case WM_MOUSEMOVE: {
                if (!self->tracking_mouse_) {
                    TRACKMOUSEEVENT tme{};
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwnd;
                    if (TrackMouseEvent(&tme)) self->tracking_mouse_ = true;
                }
                POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                int idx = self->hit_test_item(pt);
                int tab = self->hit_test_tab(pt);
                bool gear = PtInRect(&self->gear_rect_, pt) != FALSE;
                bool bot = PtInRect(&self->bot_rect_, pt) != FALSE;
                bool tipChanged = (gear != self->hover_gear_ || bot != self->hover_bot_);
                if (idx != self->hover_idx_ || tab != self->hover_tab_ || tipChanged) {
                    self->hover_idx_ = idx;
                    self->hover_tab_ = tab;
                    self->hover_gear_ = gear;
                    self->hover_bot_ = bot;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    if (tipChanged) self->update_hover_tooltip();
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                self->tracking_mouse_ = false;
                if (self->hover_idx_ != -1 || self->hover_tab_ != -1 || self->hover_gear_ || self->hover_bot_) {
                    self->hover_idx_ = -1;
                    self->hover_tab_ = -1;
                    self->hover_gear_ = false;
                    self->hover_bot_ = false;
                    self->hover_tip_.hide();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            case WM_LBUTTONDOWN: {
                POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                self->hover_tip_.hide();
                if (PtInRect(&self->bot_rect_, pt)) {
                    if (self->handler_) self->handler_->on_toggle_assistant();
                    return 0;
                }
                if (PtInRect(&self->gear_rect_, pt)) {
                    if (self->handler_) self->handler_->on_open_settings();
                    return 0;
                }
                int tab = self->hit_test_tab(pt);
                if (tab >= 0 && self->handler_) {
                    self->handler_->on_select_assistant_tab(tab);
                    return 0;
                }
                int idx = self->hit_test_item(pt);
                if (idx >= 0 && self->handler_) {
                    self->handler_->on_candidate_clicked(static_cast<size_t>(idx));
                }
                return 0;
            }
            case WM_RBUTTONUP:
                self->hover_tip_.hide();
                if (self->handler_) self->handler_->on_open_settings();
                return 0;
            case WM_PAINT:
                self->on_paint(hwnd);
                return 0;
            default:
                return DefWindowProcW(hwnd, msg, wp, lp);
        }
    }

    void draw_header_icons() {
        float btnR = static_cast<float>(scale(6));
        if (assistant_mode_) {
            canvas_.fill_round_rect(bot_rect_, btnR,
                                    dark_ ? 59 : 37, dark_ ? 130 : 99, dark_ ? 246 : 235,
                                    dark_ ? 92 : 38);
            canvas_.stroke_round_rect(bot_rect_, btnR, 1.0f,
                                      dark_ ? 96 : 37, dark_ ? 165 : 99, dark_ ? 250 : 235,
                                      dark_ ? 170 : 120);
        } else if (hover_bot_) {
            if (dark_) canvas_.fill_round_rect(bot_rect_, btnR, 255, 255, 255, 34);
            else canvas_.fill_round_rect(bot_rect_, btnR, 37, 99, 235, 26);
        }
        canvas_.draw_robot_icon(bot_rect_, dark_, assistant_mode_, hover_bot_);

        if (hover_gear_) {
            if (dark_) canvas_.fill_round_rect(gear_rect_, btnR, 255, 255, 255, 34);
            else canvas_.fill_round_rect(gear_rect_, btnR, 15, 23, 42, 22);
        }
        canvas_.draw_gear_icon(gear_rect_, dark_, hover_gear_);
    }

    void paint_assistant(int w, int h) {
        int padX = scale(10);
        // 頂部標題列微底色
        RECT hdrBg{ 0, 0, w, header_h_ };
        canvas_.fill_round_rect(hdrBg, 0.0f,
                                dark_ ? 255 : 37, dark_ ? 255 : 99, dark_ ? 255 : 235,
                                dark_ ? 10 : 12);

        // 左上角發光小機器人頭像 + 標題
        int avS = scale(22);
        RECT avRc{ padX, (header_h_ - avS) / 2, padX + avS, (header_h_ + avS) / 2 };
        canvas_.draw_robot_icon(avRc, dark_, true, false);
        std::wstring title = L"Cedryu 小助理";
        if (assistant_tab_ == 4 && !symbol_subcat_.empty()) {
            title += L" · " + symbol_subcat_;
        }
        RECT titleRc{ avRc.right + scale(7), 0, bot_rect_.left - scale(6), header_h_ };
        canvas_.draw_text(bold_font_, title, titleRc,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS,
                          dark_ ? 241 : 15, dark_ ? 245 : 23, dark_ ? 249 : 42);

        draw_header_icons();

        // 5 個可點擊分頁膠囊
        static const wchar_t *kTabLabels[5] = { L"常用", L"工具", L"潤飾", L"快捷詞", L"符號" };
        for (int t = 0; t < 5; ++t) {
            bool active = (t == assistant_tab_);
            bool hov = (t == hover_tab_);
            const RECT &tr = tab_rects_[t];
            float r = static_cast<float>(scale(6));
            if (active) {
                canvas_.fill_round_rect(tr, r, dark_ ? 59 : 37, dark_ ? 130 : 99, dark_ ? 246 : 235,
                                        dark_ ? 92 : 34);
                canvas_.stroke_round_rect(tr, r, 1.0f, dark_ ? 96 : 37, dark_ ? 165 : 99, dark_ ? 250 : 235,
                                          dark_ ? 170 : 110);
            } else if (hov) {
                canvas_.fill_round_rect(tr, r, dark_ ? 255 : 15, dark_ ? 255 : 23, dark_ ? 255 : 42,
                                        dark_ ? 28 : 16);
            } else {
                canvas_.fill_round_rect(tr, r, dark_ ? 255 : 15, dark_ ? 255 : 23, dark_ ? 255 : 42,
                                        dark_ ? 10 : 8);
            }
            canvas_.draw_text(active ? bold_font_ : small_font_, kTabLabels[t], tr,
                              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                              active ? (dark_ ? 219 : 29) : (dark_ ? 190 : 71),
                              active ? (dark_ ? 234 : 78) : (dark_ ? 202 : 85),
                              active ? (dark_ ? 254 : 216) : (dark_ ? 220 : 105));
        }

        // 分隔線（分頁列下方）
        canvas_.fill_hline(padX, w - padX, tab_bar_bottom_,
                           dark_ ? 255 : 15, dark_ ? 255 : 23, dark_ ? 255 : 42,
                           dark_ ? 28 : 22);

        if (assistant_tab_ == 4) {
            // 3×3 符號鍵帽網格
            for (size_t i = 0; i < items_.size() && i < item_rects_.size(); ++i) {
                const RECT &irc = item_rects_[i];
                bool selected = (static_cast<int>(i) == cursor_);
                bool hovered = (static_cast<int>(i) == hover_idx_);
                float r = static_cast<float>(scale(7));
                if (selected) {
                    canvas_.fill_round_rect(irc, r, dark_ ? 59 : 37, dark_ ? 130 : 99, dark_ ? 246 : 235,
                                            dark_ ? 86 : 36);
                    canvas_.stroke_round_rect(irc, r, 1.2f, dark_ ? 96 : 37, dark_ ? 165 : 99, dark_ ? 250 : 235,
                                              dark_ ? 200 : 140);
                } else if (hovered) {
                    canvas_.fill_round_rect(irc, r, dark_ ? 255 : 15, dark_ ? 255 : 23, dark_ ? 255 : 42,
                                            dark_ ? 26 : 16);
                } else {
                    canvas_.fill_round_rect(irc, r, dark_ ? 255 : 15, dark_ ? 255 : 23, dark_ ? 255 : 42,
                                            dark_ ? 10 : 8);
                }
                RECT idxRc{ irc.left + scale(6), irc.top + scale(2), irc.left + scale(20), irc.top + scale(18) };
                canvas_.draw_text(small_font_, std::to_wstring(i + 1), idxRc,
                                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                  selected ? (dark_ ? 147 : 37) : (dark_ ? 138 : 118),
                                  selected ? (dark_ ? 197 : 99) : (dark_ ? 150 : 128),
                                  selected ? (dark_ ? 253 : 235) : (dark_ ? 168 : 144));
                canvas_.draw_text(sym_font_, items_[i].text, irc,
                                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                  dark_ ? 248 : 15, dark_ ? 250 : 23, dark_ ? 252 : 42);
            }
        } else {
            // 雙欄清單：鍵帽 + 彩色分類標籤 + 動作名稱 + 右側預覽
            for (size_t i = 0; i < items_.size() && i < item_rects_.size(); ++i) {
                const RECT &irc = item_rects_[i];
                bool selected = (static_cast<int>(i) == cursor_);
                bool hovered = (static_cast<int>(i) == hover_idx_);
                float r = static_cast<float>(scale(6));
                if (selected) {
                    canvas_.fill_round_rect(irc, r, dark_ ? 59 : 37, dark_ ? 130 : 99, dark_ ? 246 : 235,
                                            dark_ ? 76 : 34);
                    RECT bar{ irc.left + scale(2), irc.top + scale(7), irc.left + scale(5), irc.bottom - scale(7) };
                    canvas_.fill_round_rect(bar, static_cast<float>(scale(2)),
                                            dark_ ? 96 : 37, dark_ ? 165 : 99, dark_ ? 250 : 235, 255);
                } else if (hovered) {
                    canvas_.fill_round_rect(irc, r, dark_ ? 255 : 15, dark_ ? 255 : 23, dark_ ? 255 : 42,
                                            dark_ ? 24 : 15);
                }

                // 迷你鍵帽數字 1..9
                int keyS = scale(18);
                RECT keyRc{ irc.left + scale(10), (irc.top + irc.bottom - keyS) / 2,
                            irc.left + scale(10) + keyS, (irc.top + irc.bottom + keyS) / 2 };
                canvas_.fill_round_rect(keyRc, static_cast<float>(scale(4)),
                                        selected ? (dark_ ? 59 : 37) : (dark_ ? 255 : 15),
                                        selected ? (dark_ ? 130 : 99) : (dark_ ? 255 : 23),
                                        selected ? (dark_ ? 246 : 235) : (dark_ ? 255 : 42),
                                        selected ? (dark_ ? 120 : 48) : (dark_ ? 18 : 14));
                canvas_.draw_text(small_font_, std::to_wstring(i + 1), keyRc,
                                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                  selected ? (dark_ ? 219 : 29) : (dark_ ? 156 : 100),
                                  selected ? (dark_ ? 234 : 78) : (dark_ ? 168 : 116),
                                  selected ? (dark_ ? 254 : 216) : (dark_ ? 186 : 139));

                int leftX = keyRc.right + scale(8);
                int rightLimit = irc.right - scale(10);

                // 彩色分類徽章
                if (!item_tags_[i].empty()) {
                    SIZE szTag{};
                    HFONT old = static_cast<HFONT>(SelectObject(canvas_.dc(), small_font_));
                    GetTextExtentPoint32W(canvas_.dc(), item_tags_[i].c_str(),
                                          static_cast<int>(item_tags_[i].size()), &szTag);
                    SelectObject(canvas_.dc(), old);
                    int bW = szTag.cx + scale(12);
                    int bH = std::min(static_cast<int>(irc.bottom - irc.top) - scale(10), static_cast<int>(szTag.cy) + scale(4));
                    RECT bRc{ leftX, (irc.top + irc.bottom - bH) / 2,
                              leftX + bW, (irc.top + irc.bottom + bH) / 2 };
                    uint8_t br, bg, bb, ba, tr, tg, tb;
                    tag_colors(item_tags_[i], dark_, br, bg, bb, ba, tr, tg, tb);
                    canvas_.fill_round_rect(bRc, static_cast<float>(scale(4)), br, bg, bb, ba);
                    canvas_.draw_text(small_font_, item_tags_[i], bRc,
                                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, tr, tg, tb);
                    leftX = bRc.right + scale(8);
                }

                // 右側淡字即時預覽
                if (!item_previews_[i].empty()) {
                    SIZE szPrev{};
                    HFONT old = static_cast<HFONT>(SelectObject(canvas_.dc(), small_font_));
                    GetTextExtentPoint32W(canvas_.dc(), item_previews_[i].c_str(),
                                          static_cast<int>(item_previews_[i].size()), &szPrev);
                    SelectObject(canvas_.dc(), old);
                    int maxPrevW = std::max(scale(48), (static_cast<int>(irc.right) - leftX) / 2 - scale(8));
                    int pW = std::min(static_cast<int>(szPrev.cx) + scale(4), maxPrevW);
                    RECT pRc{ rightLimit - pW, irc.top, rightLimit, irc.bottom };
                    canvas_.draw_text(small_font_, item_previews_[i], pRc,
                                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS,
                                      dark_ ? 148 : 100, dark_ ? 163 : 116, dark_ ? 184 : 139);
                    rightLimit = pRc.left - scale(8);
                }

                // 動作主標籤
                RECT txtRc{ leftX, irc.top, std::max(leftX, rightLimit), irc.bottom };
                canvas_.draw_text(selected ? bold_font_ : font_, items_[i].text, txtRc,
                                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS,
                                  dark_ ? (selected ? 255 : 232) : (selected ? 15 : 30),
                                  dark_ ? (selected ? 255 : 236) : (selected ? 23 : 41),
                                  dark_ ? (selected ? 255 : 244) : (selected ? 42 : 59));
            }
        }

        // 底部操作提示列
        canvas_.fill_hline(padX, w - padX, footer_top_,
                           dark_ ? 255 : 15, dark_ ? 255 : 23, dark_ ? 255 : 42,
                           dark_ ? 24 : 20);
        std::wstring hint = (assistant_tab_ == 4)
                                ? L"Tab 換符號類 · Space 快捷詞 · 1–9 選取 · Esc 返回"
                                : (assistant_tab_ == 2
                                       ? L"先複製文字再點選風格 · 100% 離線不傳雲端 · Esc 返回"
                                       : L"Tab 換分頁 · 1–9 選取 · Esc 關閉並保留組字");
        RECT fRc{ padX, footer_top_, w - padX, h };
        canvas_.draw_text(small_font_, hint, fRc,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                          dark_ ? 132 : 100, dark_ ? 146 : 116, dark_ ? 168 : 139);
    }

    void on_paint(HWND hwnd) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        if (canvas_.ensure(w, h)) {
            uint8_t bgAlpha = backdrop_ ? (dark_ ? 178 : 196) : 255;
            if (dark_) canvas_.clear(26, 30, 38, bgAlpha);
            else canvas_.clear(248, 250, 253, bgAlpha);

            if (assistant_mode_) {
                paint_assistant(w, h);
            } else {
                float pillRadius = static_cast<float>(scale(6));
                float barRadius = static_cast<float>(scale(2));
                for (size_t i = 0; i < items_.size() && i < item_rects_.size(); ++i) {
                    const RECT &irc = item_rects_[i];
                    bool selected = (static_cast<int>(i) == cursor_);
                    bool hovered = (static_cast<int>(i) == hover_idx_);

                    if (selected) {
                        if (dark_) canvas_.fill_round_rect(irc, pillRadius, 59, 130, 246, 72);
                        else canvas_.fill_round_rect(irc, pillRadius, 37, 99, 235, 36);
                        if (vertical_) {
                            RECT bar{ irc.left + scale(2), irc.top + scale(7),
                                      irc.left + scale(5), irc.bottom - scale(7) };
                            canvas_.fill_round_rect(bar, barRadius,
                                                    dark_ ? 96 : 37, dark_ ? 165 : 99, dark_ ? 250 : 235, 255);
                        } else {
                            RECT bar{ irc.left + scale(10), irc.bottom - scale(3),
                                      irc.right - scale(10), irc.bottom - scale(1) };
                            canvas_.fill_round_rect(bar, barRadius,
                                                    dark_ ? 96 : 37, dark_ ? 165 : 99, dark_ ? 250 : 235, 255);
                        }
                    } else if (hovered) {
                        if (dark_) canvas_.fill_round_rect(irc, pillRadius, 255, 255, 255, 24);
                        else canvas_.fill_round_rect(irc, pillRadius, 15, 23, 42, 16);
                    }

                    std::wstring idxStr = std::to_wstring(i + 1);
                    if (vertical_) {
                        RECT idxRc{ irc.left + scale(10), irc.top, irc.left + scale(26), irc.bottom };
                        canvas_.draw_text(small_font_, idxStr, idxRc,
                                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                          selected ? (dark_ ? 147 : 37) : (dark_ ? 148 : 115),
                                          selected ? (dark_ ? 197 : 99) : (dark_ ? 158 : 125),
                                          selected ? (dark_ ? 253 : 235) : (dark_ ? 175 : 140));
                        int rightLimit = irc.right - scale(10);
                        if (!item_tags_[i].empty()) {
                            SIZE szCmt{};
                            HFONT old = static_cast<HFONT>(SelectObject(canvas_.dc(), small_font_));
                            GetTextExtentPoint32W(canvas_.dc(), item_tags_[i].c_str(),
                                                  static_cast<int>(item_tags_[i].size()), &szCmt);
                            SelectObject(canvas_.dc(), old);
                            int badgeW = szCmt.cx + scale(12);
                            int badgeH = std::min(static_cast<int>(irc.bottom - irc.top) - scale(8), static_cast<int>(szCmt.cy) + scale(4));
                            RECT badgeRc{ rightLimit - badgeW, (irc.top + irc.bottom - badgeH) / 2,
                                          rightLimit, (irc.top + irc.bottom + badgeH) / 2 };
                            if (dark_) canvas_.fill_round_rect(badgeRc, static_cast<float>(scale(4)), 255, 255, 255, 22);
                            else canvas_.fill_round_rect(badgeRc, static_cast<float>(scale(4)), 37, 99, 235, 20);
                            canvas_.draw_text(small_font_, item_tags_[i], badgeRc,
                                              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                              dark_ ? 180 : 71, dark_ ? 192 : 85, dark_ ? 212 : 105);
                            rightLimit = badgeRc.left - scale(8);
                        }
                        RECT txtRc{ irc.left + scale(30), irc.top, rightLimit, irc.bottom };
                        canvas_.draw_text(selected ? bold_font_ : font_, items_[i].text, txtRc,
                                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                          dark_ ? (selected ? 255 : 230) : (selected ? 15 : 35),
                                          dark_ ? (selected ? 255 : 233) : (selected ? 23 : 43),
                                          dark_ ? (selected ? 255 : 240) : (selected ? 42 : 58));
                    } else {
                        RECT idxRc{ irc.left + scale(8), irc.top, irc.left + scale(22), irc.bottom };
                        canvas_.draw_text(small_font_, idxStr, idxRc,
                                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                          selected ? (dark_ ? 147 : 37) : (dark_ ? 148 : 115),
                                          selected ? (dark_ ? 197 : 99) : (dark_ ? 158 : 125),
                                          selected ? (dark_ ? 253 : 235) : (dark_ ? 175 : 140));
                        int rightLimit = irc.right - scale(8);
                        if (!item_tags_[i].empty()) {
                            RECT cmtRc{ irc.left + scale(24), irc.top, rightLimit, irc.bottom };
                            canvas_.draw_text(small_font_, item_tags_[i], cmtRc,
                                              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                              dark_ ? 160 : 100, dark_ ? 174 : 116, dark_ ? 192 : 139);
                        }
                        RECT txtRc{ irc.left + scale(24), irc.top, rightLimit, irc.bottom };
                        canvas_.draw_text(selected ? bold_font_ : font_, items_[i].text, txtRc,
                                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                          dark_ ? (selected ? 255 : 230) : (selected ? 15 : 35),
                                          dark_ ? (selected ? 255 : 233) : (selected ? 23 : 43),
                                          dark_ ? (selected ? 255 : 240) : (selected ? 42 : 58));
                    }
                }
                draw_header_icons();
            }

            if (!backdrop_) {
                if (dark_) canvas_.stroke_border_1px(64, 70, 82, 255);
                else canvas_.stroke_border_1px(203, 213, 225, 255);
            }

            BitBlt(hdc, 0, 0, w, h, canvas_.dc(), 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
    }

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT bold_font_ = nullptr;
    HFONT small_font_ = nullptr;
    HFONT sym_font_ = nullptr;
    UINT dpi_ = 96;
    int cursor_ = 0;
    int hover_idx_ = -1;
    int hover_tab_ = -1;
    bool hover_gear_ = false;
    bool hover_bot_ = false;
    bool tracking_mouse_ = false;
    bool vertical_ = true;
    int theme_mode_ = 0;
    bool dark_ = false;
    bool backdrop_ = false;
    bool theme_initialized_ = false;

    bool assistant_mode_ = false;
    int assistant_tab_ = 0;
    std::wstring symbol_subcat_;
    int header_h_ = 38;
    int tab_bar_bottom_ = 70;
    int footer_top_ = 120;
    RECT tab_rects_[5]{};
    RECT gear_rect_{};
    RECT bot_rect_{};
    RECT last_anchor_{};
    std::vector<RECT> item_rects_;
    std::vector<std::wstring> item_tags_;
    std::vector<std::wstring> item_previews_;
    ICandidateClickHandler *handler_ = nullptr;
    std::vector<cedryu::win::CandidateItem> items_;
    MiniBubbleWindow hover_tip_;
    MiniBubbleWindow result_toast_;
    ArgbCanvas canvas_;
};

class CedryuTextService final
    : public ITfTextInputProcessorEx
    , public ITfKeyEventSink
    , public ITfCompositionSink
    , public ITfThreadMgrEventSink
    , public ITfCompartmentEventSink
    , public ICandidateClickHandler {
public:
    CedryuTextService() : ref_count_(1) { g_dllRefs.fetch_add(1); }
    ~CedryuTextService() {
        cleanup();
        g_dllRefs.fetch_sub(1);
    }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        if (IsEqualIID(riid, IID_IUnknown) ||
            IsEqualIID(riid, IID_ITfTextInputProcessor) ||
            IsEqualIID(riid, IID_ITfTextInputProcessorEx)) {
            *ppvObj = static_cast<ITfTextInputProcessorEx *>(this);
        } else if (IsEqualIID(riid, IID_ITfKeyEventSink)) {
            *ppvObj = static_cast<ITfKeyEventSink *>(this);
        } else if (IsEqualIID(riid, IID_ITfCompositionSink)) {
            *ppvObj = static_cast<ITfCompositionSink *>(this);
        } else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink)) {
            *ppvObj = static_cast<ITfThreadMgrEventSink *>(this);
        } else if (IsEqualIID(riid, IID_ITfCompartmentEventSink)) {
            *ppvObj = static_cast<ITfCompartmentEventSink *>(this);
        } else {
            *ppvObj = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(ref_count_.fetch_add(1) + 1);
    }

    STDMETHODIMP_(ULONG) Release() override {
        LONG c = ref_count_.fetch_sub(1) - 1;
        if (c == 0) delete this;
        return static_cast<ULONG>(c);
    }

    // ITfTextInputProcessor / ITfTextInputProcessorEx
    STDMETHODIMP Activate(ITfThreadMgr *ptim, TfClientId tid) override {
        return ActivateEx(ptim, tid, 0);
    }

    STDMETHODIMP ActivateEx(ITfThreadMgr *ptim, TfClientId tid, DWORD /*dwFlags*/) override {
        if (!ptim) return E_INVALIDARG;
        thread_mgr_ = ptim;
        thread_mgr_->AddRef();
        client_id_ = tid;
        cand_wnd_.set_click_handler(this);

        ITfSource *src = nullptr;
        if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfSource, reinterpret_cast<void **>(&src))) && src) {
            src->AdviseSink(IID_ITfThreadMgrEventSink,
                            static_cast<ITfThreadMgrEventSink *>(this),
                            &thread_sink_cookie_);
            src->Release();
        }

        ITfKeystrokeMgr *km = nullptr;
        if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void **>(&km))) && km) {
            km->AdviseKeyEventSink(client_id_, static_cast<ITfKeyEventSink *>(this), TRUE);
            km->Release();
        }

        init_core();
        init_mode_and_compartments();
        return S_OK;
    }

    STDMETHODIMP Deactivate() override {
        cleanup();
        return S_OK;
    }

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL fForeground) override {
        if (fForeground) {
            maybe_reload_config();
            sync_focus_english_mode();
        }
        return S_OK;
    }

    STDMETHODIMP OnTestKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override {
        if (!pfEaten) return E_INVALIDARG;
        *pfEaten = FALSE;
        if (!core_.is_loaded() || !session_) return S_OK;

        maybe_reload_config();

        // 若目標為空 Context、停用鍵盤或唯讀畫面（例如 3D/全螢幕/網頁遊戲操作畫面），完全不攔截任何鍵（100% 放行 WASD）
        if (is_input_context_bypassed(pic)) {
            shift_tap_armed_ = false;
            return S_OK;
        }

        // 追蹤單按 Shift 切換中/英（絕不攔截 Shift 本身，不影響遊戲衝刺/大寫）
        if (wParam == VK_SHIFT || wParam == VK_LSHIFT || wParam == VK_RSHIFT) {
            on_shift_key_down(wParam, lParam);
            return S_OK;
        }
        shift_tap_armed_ = false;

        if (english_mode_) {
            return S_OK;
        }

        uint32_t kind = 0, cp = 0;
        bool ctrl = false;
        if (classify_key(wParam, lParam, true, kind, cp, ctrl)) {
            *pfEaten = TRUE;
        }
        return S_OK;
    }

    STDMETHODIMP OnKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override {
        if (!pfEaten) return E_INVALIDARG;
        *pfEaten = FALSE;
        if (!pic || !core_.is_loaded() || !session_) return S_OK;

        if (is_input_context_bypassed(pic) || english_mode_) {
            return S_OK;
        }

        uint32_t kind = 0, cp = 0;
        bool ctrl = false;
        if (!classify_key(wParam, lParam, false, kind, cp, ctrl)) {
            return S_OK;
        }

        if (!ctrl && !composing_ && core_.has_surrounding_api()) {
            sync_surrounding_text(pic);
        }

        cedryu::win::KeyResult res = core_.process_key(session_, kind, cp, ctrl);
        if (!res.handled) {
            return S_OK;
        }
        *pfEaten = TRUE;
        apply_result(pic, std::move(res));
        return S_OK;
    }

    STDMETHODIMP OnTestKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override {
        if (pfEaten) *pfEaten = FALSE;
        if (wParam == VK_SHIFT || wParam == VK_LSHIFT || wParam == VK_RSHIFT) {
            on_shift_key_up(pic, wParam, lParam);
        }
        return S_OK;
    }

    STDMETHODIMP OnKeyUp(ITfContext * /*pic*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL *pfEaten) override {
        if (pfEaten) *pfEaten = FALSE;
        return S_OK;
    }

    STDMETHODIMP OnPreservedKey(ITfContext * /*pic*/, REFGUID /*rguid*/, BOOL *pfEaten) override {
        if (pfEaten) *pfEaten = FALSE;
        return S_OK;
    }

    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie /*ecWrite*/, ITfComposition *pComposition) override {
        if (composition_ && composition_ == pComposition) {
            composition_->Release();
            composition_ = nullptr;
        }
        composing_ = false;
        cand_wnd_.hide();
        if (core_.is_loaded() && session_) {
            core_.reset_session(session_);
        }
        return S_OK;
    }

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr * /*pdim*/) override { return S_OK; }
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr * /*pdim*/) override { return S_OK; }
    STDMETHODIMP OnPushContext(ITfContext * /*pic*/) override { return S_OK; }
    STDMETHODIMP OnPopContext(ITfContext * /*pic*/) override { return S_OK; }

    STDMETHODIMP OnSetFocus(ITfDocumentMgr *pdimFocus, ITfDocumentMgr *pdimPrevFocus) override {
        if (pdimPrevFocus && composing_) {
            cand_wnd_.hide();
            if (core_.is_loaded() && session_) {
                core_.reset_session(session_);
            }
            composing_ = false;
        }
        if (pdimFocus) {
            maybe_reload_config();
            sync_focus_english_mode();
        }
        return S_OK;
    }

    // ITfCompartmentEventSink（雙向同步 Windows 工作列右下角「中 / 英」按鈕）
    STDMETHODIMP OnChange(REFGUID rguid) override {
        if (updating_compartment_) return S_OK;
        if (IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_OPENCLOSE)) {
            DWORD openVal = 1;
            if (read_compartment_dword(thread_mgr_, GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, openVal)) {
                bool wantEng = (openVal == 0);
                if (wantEng != english_mode_) {
                    english_mode_ = wantEng;
                    if (wcfg_.remember_mode_across_apps) {
                        shared_state_.set_english_mode(english_mode_);
                    }
                    if (english_mode_ && composing_) {
                        flush_composition_on_mode_switch(get_top_context());
                    }
                }
            }
        }
        return S_OK;
    }

    // ICandidateClickHandler
    void on_candidate_clicked(size_t index) override {
        if (!thread_mgr_ || !core_.is_loaded() || !session_) return;
        ITfContext *pic = get_top_context();
        if (pic) {
            cedryu::win::KeyResult res = core_.select_candidate(session_, index);
            if (res.handled) {
                apply_result(pic, std::move(res));
            }
            pic->Release();
        }
    }

    static void open_settings_app(bool openGuide) {
        std::wstring exe = get_module_dir() + L"\\cedryu-settings.exe";
        if (GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES) {
            ShellExecuteW(nullptr, L"open", exe.c_str(), openGuide ? L"--guide" : nullptr, nullptr, SW_SHOWNORMAL);
        }
    }

    void on_open_settings() override {
        open_settings_app(false);
    }

    void on_toggle_assistant() override {
        if (!thread_mgr_ || !core_.is_loaded() || !session_) return;
        ITfContext *pic = get_top_context();
        if (pic) {
            cedryu::win::KeyResult res = core_.process_key(session_, CEDRYU_KEY_ASSISTANT, 0, false);
            if (res.handled) apply_result(pic, std::move(res));
            pic->Release();
        }
    }

    void on_select_assistant_tab(int tab_index) override {
        if (!thread_mgr_ || !core_.is_loaded() || !session_) return;
        int clamped = std::clamp(tab_index, 0, 4);
        uint32_t kind = static_cast<uint32_t>(CEDRYU_KEY_ASSISTANT_TAB_0 + clamped);
        ITfContext *pic = get_top_context();
        if (pic) {
            cedryu::win::KeyResult res = core_.process_key(session_, kind, 0, false);
            if (res.handled) apply_result(pic, std::move(res));
            pic->Release();
        }
    }

private:
    class EditSession final : public ITfEditSession {
    public:
        EditSession(CedryuTextService *owner, ITfContext *ctx, cedryu::win::KeyResult res)
            : ref_count_(1), owner_(owner), ctx_(ctx), res_(std::move(res)) {
            owner_->AddRef();
            ctx_->AddRef();
        }

        ~EditSession() {
            ctx_->Release();
            owner_->Release();
        }

        STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
            if (!ppvObj) return E_INVALIDARG;
            if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
                *ppvObj = static_cast<ITfEditSession *>(this);
                AddRef();
                return S_OK;
            }
            *ppvObj = nullptr;
            return E_NOINTERFACE;
        }

        STDMETHODIMP_(ULONG) AddRef() override {
            return static_cast<ULONG>(ref_count_.fetch_add(1) + 1);
        }

        STDMETHODIMP_(ULONG) Release() override {
            LONG c = ref_count_.fetch_sub(1) - 1;
            if (c == 0) delete this;
            return static_cast<ULONG>(c);
        }

        STDMETHODIMP DoEditSession(TfEditCookie ec) override {
            owner_->do_edit_session(ec, ctx_, res_);
            return S_OK;
        }

    private:
        std::atomic<LONG> ref_count_;
        CedryuTextService *owner_;
        ITfContext *ctx_;
        cedryu::win::KeyResult res_;
    };

    ITfContext *get_top_context() const {
        if (!thread_mgr_) return nullptr;
        ITfDocumentMgr *dm = nullptr;
        if (FAILED(thread_mgr_->GetFocus(&dm)) || !dm) return nullptr;
        ITfContext *pic = nullptr;
        dm->GetTop(&pic);
        dm->Release();
        return pic; // caller Releases
    }

    static bool read_compartment_dword(IUnknown *punk, REFGUID guid, DWORD &outVal) {
        if (!punk) return false;
        ITfCompartmentMgr *cm = nullptr;
        if (FAILED(punk->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void **>(&cm))) || !cm) {
            return false;
        }
        ITfCompartment *comp = nullptr;
        bool ok = false;
        if (SUCCEEDED(cm->GetCompartment(guid, &comp)) && comp) {
            VARIANT var{};
            VariantInit(&var);
            if (SUCCEEDED(comp->GetValue(&var)) && var.vt == VT_I4) {
                outVal = static_cast<DWORD>(var.lVal);
                ok = true;
            }
            VariantClear(&var);
            comp->Release();
        }
        cm->Release();
        return ok;
    }

    void write_compartment_dword(REFGUID guid, DWORD val) {
        if (!thread_mgr_ || client_id_ == TF_CLIENTID_NULL) return;
        ITfCompartmentMgr *cm = nullptr;
        if (FAILED(thread_mgr_->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void **>(&cm))) || !cm) {
            return;
        }
        ITfCompartment *comp = nullptr;
        if (SUCCEEDED(cm->GetCompartment(guid, &comp)) && comp) {
            VARIANT var{};
            VariantInit(&var);
            var.vt = VT_I4;
            var.lVal = static_cast<LONG>(val);
            updating_compartment_ = true;
            comp->SetValue(client_id_, &var);
            updating_compartment_ = false;
            comp->Release();
        }
        cm->Release();
    }

    bool is_input_context_bypassed(ITfContext *pic) const {
        if (!pic) return true;

        TF_STATUS st{};
        if (SUCCEEDED(pic->GetStatus(&st)) && (st.dwDynamicFlags & TF_SD_READONLY) != 0) {
            return true;
        }

        DWORD val = 0;
        if (read_compartment_dword(pic, GUID_COMPARTMENT_EMPTYCONTEXT, val) && val != 0) {
            return true;
        }
        if (read_compartment_dword(pic, GUID_COMPARTMENT_KEYBOARD_DISABLED, val) && val != 0) {
            return true;
        }
        if (read_compartment_dword(thread_mgr_, GUID_COMPARTMENT_KEYBOARD_DISABLED, val) && val != 0) {
            return true;
        }
        return false;
    }

    void init_core() {
        std::wstring dir = get_module_dir();
        if (dir.empty()) return;

        wchar_t existing[2]{};
        if (GetEnvironmentVariableW(L"CHEWING_PATH", existing, 2) == 0 &&
            GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
            std::wstring dataDir = dir + L"\\chewing_data";
            DWORD attr = GetFileAttributesW(dataDir.c_str());
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                SetEnvironmentVariableW(L"CHEWING_PATH", dataDir.c_str());
            }
        }

        std::wstring corePath = dir + L"\\cedryu_core.dll";
        if (!core_.load(corePath)) return;

        apply_loaded_config(true);
        session_ = core_.new_session();
        if (session_) {
            wchar_t exePath[MAX_PATH] = {};
            DWORD n = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
            if (n > 0 && n < MAX_PATH) {
                core_.set_app(session_, cedryu::win::utf16_to_utf8(exePath, static_cast<int>(n)));
            }
        }
    }

    void apply_loaded_config(bool force) {
        LONG curGen = shared_state_.config_gen();
        ULONGLONG now = GetTickCount64();
        if (!force) {
            if (curGen > 0 && curGen == last_config_gen_ && (now - last_mtime_check_ms_) < 1500) {
                return;
            }
            if (curGen == 0 && (now - last_mtime_check_ms_) < 1000) {
                return;
            }
            last_mtime_check_ms_ = now;
            uint64_t mtime = cedryu::win::get_config_mtime();
            if (curGen == last_config_gen_ && mtime == last_config_mtime_) {
                return;
            }
            last_config_mtime_ = mtime;
        } else {
            last_config_mtime_ = cedryu::win::get_config_mtime();
            last_mtime_check_ms_ = now;
        }
        last_config_gen_ = curGen;

        wcfg_ = cedryu::win::load_win_config();
        cand_wnd_.set_style(wcfg_.vertical_candidate_list, wcfg_.theme_mode);

        if (core_.is_loaded()) {
            CedryuRuntimeConfig cfg{};
            cfg.vertical_candidate_list = wcfg_.vertical_candidate_list;
            cfg.auto_switch_english = wcfg_.auto_switch_english;
            cfg.enable_autocomplete = wcfg_.enable_autocomplete;
            cfg.enable_typo_correction = wcfg_.enable_typo_correction;
            cfg.smart_punctuation = wcfg_.smart_punctuation;
            cfg.smart_helpers = wcfg_.smart_helpers;
            cfg.auto_space_zh_en = wcfg_.auto_space_zh_en;
            cfg.enable_quick_punctuation = wcfg_.enable_quick_punctuation;
            cfg.candidate_page_size = static_cast<decltype(cfg.candidate_page_size)>(wcfg_.candidate_page_size);
            cfg.feedback_threshold = static_cast<decltype(cfg.feedback_threshold)>(wcfg_.feedback_threshold);
            cfg.enable_japanese = wcfg_.enable_japanese;
            core_.set_config(cfg);
        }
    }

    void maybe_reload_config() {
        apply_loaded_config(false);
    }

    void init_mode_and_compartments() {
        bool startEng = wcfg_.default_english_mode;
        if (wcfg_.remember_mode_across_apps) {
            startEng = shared_state_.get_english_mode(startEng);
        }
        HWND fg = nullptr;
        if (wcfg_.game_fullscreen_english && is_foreground_fullscreen_app(&fg)) {
            startEng = true;
            last_fullscreen_hwnd_ = fg;
        }

        english_mode_ = startEng;
        write_compartment_dword(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, TF_CONVERSIONMODE_NATIVE);
        write_compartment_dword(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, english_mode_ ? 0u : 1u);

        if (thread_mgr_) {
            ITfCompartmentMgr *cm = nullptr;
            if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void **>(&cm))) && cm) {
                ITfCompartment *comp = nullptr;
                if (SUCCEEDED(cm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &comp)) && comp) {
                    ITfSource *src = nullptr;
                    if (SUCCEEDED(comp->QueryInterface(IID_ITfSource, reinterpret_cast<void **>(&src))) && src) {
                        src->AdviseSink(IID_ITfCompartmentEventSink,
                                        static_cast<ITfCompartmentEventSink *>(this),
                                        &openclose_sink_cookie_);
                        src->Release();
                    }
                    comp->Release();
                }
                cm->Release();
            }
        }
    }

    void sync_focus_english_mode() {
        HWND fg = nullptr;
        bool isFull = is_foreground_fullscreen_app(&fg);
        if (wcfg_.game_fullscreen_english && isFull && fg != last_fullscreen_hwnd_) {
            last_fullscreen_hwnd_ = fg;
            set_english_mode(true, false, false, nullptr);
            return;
        }
        if (!isFull) {
            last_fullscreen_hwnd_ = nullptr;
        }
        if (wcfg_.remember_mode_across_apps) {
            bool globalEng = shared_state_.get_english_mode(english_mode_);
            if (globalEng != english_mode_) {
                set_english_mode(globalEng, false, false, nullptr);
            }
        }
    }

    void flush_composition_on_mode_switch(ITfContext *picOwned) {
        cand_wnd_.hide();
        if (core_.is_loaded() && session_) {
            core_.reset_session(session_);
        }
        if (picOwned && composition_) {
            cedryu::win::KeyResult emptyRes{};
            emptyRes.handled = true;
            auto *es = new EditSession(this, picOwned, std::move(emptyRes));
            HRESULT hr = S_OK;
            picOwned->RequestEditSession(client_id_, es, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
            es->Release();
        }
        if (picOwned) picOwned->Release();
        composing_ = false;
    }

    void set_english_mode(bool eng, bool updateShared, bool showToast, ITfContext *picRef) {
        english_mode_ = eng;
        write_compartment_dword(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, english_mode_ ? 0u : 1u);
        if (updateShared && wcfg_.remember_mode_across_apps) {
            shared_state_.set_english_mode(english_mode_);
        }
        if (english_mode_ && composing_) {
            if (picRef) picRef->AddRef();
            flush_composition_on_mode_switch(picRef ? picRef : get_top_context());
        }
        if (showToast && wcfg_.show_mode_toast) {
            mode_wnd_.show_mode(english_mode_, wcfg_.theme_mode, has_last_anchor_ ? &last_anchor_ : nullptr);
        }
    }

    void on_shift_key_down(WPARAM wParam, LPARAM lParam) {
        if (wcfg_.shift_toggle_mode == 0) {
            shift_tap_armed_ = false;
            return;
        }
        // 忽略長按自動重複事件
        if ((lParam & 0x40000000) != 0) return;

        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        bool win = ((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0);
        bool mouse = ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) ||
                     ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0) ||
                     ((GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0);
        if (ctrl || alt || win || mouse) {
            shift_tap_armed_ = false;
            return;
        }

        UINT sc = static_cast<UINT>((lParam >> 16) & 0xFF);
        UINT extVk = (wParam == VK_LSHIFT || wParam == VK_RSHIFT)
            ? static_cast<UINT>(wParam)
            : MapVirtualKeyW(sc, MAPVK_VSC_TO_VK_EX);

        if (wcfg_.shift_toggle_mode == 2 && extVk != VK_LSHIFT) {
            shift_tap_armed_ = false;
            return;
        }
        if (wcfg_.shift_toggle_mode == 3 && extVk != VK_RSHIFT) {
            shift_tap_armed_ = false;
            return;
        }

        shift_tap_armed_ = true;
        shift_tap_vk_ = extVk;
        shift_down_ms_ = GetTickCount64();
    }

    void on_shift_key_up(ITfContext *pic, WPARAM wParam, LPARAM lParam) {
        if (!shift_tap_armed_) return;
        shift_tap_armed_ = false;

        if (wcfg_.shift_toggle_mode == 0 || is_input_context_bypassed(pic)) return;

        ULONGLONG elapsed = GetTickCount64() - shift_down_ms_;
        if (elapsed > 420) return; // 長按 Shift（如遊戲內衝刺跑動）放開時絕不誤切換

        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        bool win = ((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0);
        bool mouse = ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) ||
                     ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0) ||
                     ((GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0);
        if (ctrl || alt || win || mouse) return;

        UINT sc = static_cast<UINT>((lParam >> 16) & 0xFF);
        UINT extVk = (wParam == VK_LSHIFT || wParam == VK_RSHIFT)
            ? static_cast<UINT>(wParam)
            : MapVirtualKeyW(sc, MAPVK_VSC_TO_VK_EX);
        if (shift_tap_vk_ != 0 && extVk != 0 && extVk != shift_tap_vk_) return;

        set_english_mode(!english_mode_, true, true, pic);
    }

    void cleanup() {
        mode_wnd_.hide();
        mode_wnd_.destroy();
        cand_wnd_.hide();
        cand_wnd_.destroy();

        if (composition_) {
            composition_->Release();
            composition_ = nullptr;
        }
        composing_ = false;

        if (thread_mgr_) {
            if (openclose_sink_cookie_ != TF_INVALID_COOKIE) {
                ITfCompartmentMgr *cm = nullptr;
                if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void **>(&cm))) && cm) {
                    ITfCompartment *comp = nullptr;
                    if (SUCCEEDED(cm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &comp)) && comp) {
                        ITfSource *src = nullptr;
                        if (SUCCEEDED(comp->QueryInterface(IID_ITfSource, reinterpret_cast<void **>(&src))) && src) {
                            src->UnadviseSink(openclose_sink_cookie_);
                            src->Release();
                        }
                        comp->Release();
                    }
                    cm->Release();
                }
                openclose_sink_cookie_ = TF_INVALID_COOKIE;
            }
            if (thread_sink_cookie_ != TF_INVALID_COOKIE) {
                ITfSource *src = nullptr;
                if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfSource, reinterpret_cast<void **>(&src))) && src) {
                    src->UnadviseSink(thread_sink_cookie_);
                    src->Release();
                }
                thread_sink_cookie_ = TF_INVALID_COOKIE;
            }
            ITfKeystrokeMgr *km = nullptr;
            if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void **>(&km))) && km) {
                km->UnadviseKeyEventSink(client_id_);
                km->Release();
            }
            thread_mgr_->Release();
            thread_mgr_ = nullptr;
        }
        client_id_ = TF_CLIENTID_NULL;

        if (session_) {
            core_.free_session(session_);
            session_ = nullptr;
        }
        core_.unload();
    }

    bool classify_key(WPARAM vk, LPARAM lParam, bool is_test,
                      uint32_t &out_kind, uint32_t &out_cp, bool &out_ctrl) const {
        bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        bool win = ((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0);
        if (alt || win) return false;

        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        out_ctrl = ctrl;

        // 保留 Ctrl+Space、Ctrl+字母快捷鍵；無 Shift 時也保留 Ctrl+數字（保留 Ctrl+Shift+1/9/0 給 ! ( )）
        if (ctrl && (vk == VK_SPACE || (vk >= 'A' && vk <= 'Z') || (!shift && vk >= '0' && vk <= '9'))) {
            return false;
        }

        // 忽略純修飾鍵與功能鍵
        if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
            vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
            vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL ||
            (vk >= VK_F1 && vk <= VK_F24)) {
            return false;
        }

        uint32_t mapped = cedryu::win::map_win_vk(vk);
        if (mapped != CEDRYU_KEY_CHAR) {
            if (ctrl || !composing_) return false;
            out_kind = mapped;
            out_cp = 0;
            return true;
        }

        BYTE ks[256]{};
        if (!GetKeyboardState(ks)) return false;
        if (ctrl) {
            // 清除 Ctrl 狀態再呼叫 ToUnicode，否則標點鍵會回傳 0 或控制碼（如 0x1B）
            ks[VK_CONTROL] = 0;
            ks[VK_LCONTROL] = 0;
            ks[VK_RCONTROL] = 0;
        }
        wchar_t buf[4]{};
        UINT sc = static_cast<UINT>((lParam >> 16) & 0xFF);
        UINT flags = is_test ? 4u : 0u;
        int rc = ToUnicode(static_cast<UINT>(vk), sc, ks, buf, 4, flags);
        if (rc == 1 && buf[0] >= 0x20 && buf[0] != 0x7F) {
            if (ctrl) {
                switch (buf[0]) {
                    case L',': case L'.': case L';': case L':':
                    case L'?': case L'!': case L'\'': case L'[':
                    case L']': case L'{': case L'}': case L'(':
                    case L')': case L'`':
                        break;
                    default:
                        return false;
                }
            }
            out_kind = CEDRYU_KEY_CHAR;
            out_cp = static_cast<uint32_t>(buf[0]);
            return true;
        }
        return false;
    }

    class ReadSurroundingSession final : public ITfEditSession {
    public:
        ReadSurroundingSession(ITfContext *ctx, std::wstring *outText, bool *outOk)
            : ref_count_(1), ctx_(ctx), outText_(outText), outOk_(outOk) { ctx_->AddRef(); }
        ~ReadSurroundingSession() { ctx_->Release(); }

        STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
            if (!ppvObj) return E_INVALIDARG;
            if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
                *ppvObj = static_cast<ITfEditSession *>(this);
                AddRef();
                return S_OK;
            }
            *ppvObj = nullptr;
            return E_NOINTERFACE;
        }
        STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(ref_count_.fetch_add(1) + 1); }
        STDMETHODIMP_(ULONG) Release() override {
            LONG c = ref_count_.fetch_sub(1) - 1;
            if (c == 0) delete this;
            return static_cast<ULONG>(c);
        }
        STDMETHODIMP DoEditSession(TfEditCookie ec) override {
            TF_SELECTION sel{};
            ULONG fetched = 0;
            if (FAILED(ctx_->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) || fetched != 1 || !sel.range)
                return S_OK;
            ITfRange *before = nullptr;
            if (SUCCEEDED(sel.range->Clone(&before)) && before) {
                before->Collapse(ec, TF_ANCHOR_START);
                LONG shifted = 0;
                before->ShiftStart(ec, -16, &shifted, nullptr);
                wchar_t buf[32]{};
                ULONG cch = 0;
                if (SUCCEEDED(before->GetText(ec, 0, buf, 31, &cch))) {
                    size_t start = (cch > 0 && buf[0] >= 0xDC00 && buf[0] <= 0xDFFF) ? 1 : 0;
                    if (cch > start) outText_->assign(buf + start, cch - start);
                    else outText_->clear();
                    *outOk_ = true;
                }
                before->Release();
            }
            sel.range->Release();
            return S_OK;
        }
    private:
        std::atomic<LONG> ref_count_;
        ITfContext *ctx_;
        std::wstring *outText_;
        bool *outOk_;
    };

    void sync_surrounding_text(ITfContext *pic) {
        if (!pic || !session_ || !core_.has_surrounding_api()) return;
        std::wstring before;
        bool ok = false;
        auto *es = new (std::nothrow) ReadSurroundingSession(pic, &before, &ok);
        if (!es) return;
        HRESULT hrSession = S_OK;
        HRESULT hr = pic->RequestEditSession(client_id_, es, TF_ES_SYNC | TF_ES_READ, &hrSession);
        es->Release();
        if (SUCCEEDED(hr) && SUCCEEDED(hrSession) && ok) {
            std::string utf8 = cedryu::win::utf16_to_utf8(before.c_str(), static_cast<int>(before.size()));
            core_.set_surrounding(session_, utf8);
        }
    }

    struct UrlCleanResult {
        bool is_url = false;
        int removed = 0;
        std::wstring cleaned;
    };

    static std::wstring trim_ws(const std::wstring &input) {
        size_t start = 0, end = input.size();
        while (start < end && (input[start] == L' ' || input[start] == L'\t' || input[start] == L'\r' || input[start] == L'\n')) ++start;
        while (end > start && (input[end - 1] == L' ' || input[end - 1] == L'\t' || input[end - 1] == L'\r' || input[end - 1] == L'\n')) --end;
        return input.substr(start, end - start);
    }

    static bool ascii_starts_with_ci(const std::wstring &s, const wchar_t *prefix) {
        size_t i = 0;
        while (prefix[i] != L'\0') {
            if (i >= s.size()) return false;
            wchar_t a = s[i];
            if (a >= L'A' && a <= L'Z') a = static_cast<wchar_t>(a - L'A' + L'a');
            if (a != prefix[i]) return false;
            ++i;
        }
        return true;
    }

    static UrlCleanResult clean_url_tracking_params_safe(const std::wstring &input) {
        UrlCleanResult out;
        std::wstring s = trim_ws(input);
        if (s.empty() || s.size() > 4096) return out;
        if (!ascii_starts_with_ci(s, L"http://") && !ascii_starts_with_ci(s, L"https://")) return out;
        for (wchar_t ch : s) {
            if (ch <= 0x20 || ch == 0x7F) return out;
        }
        out.is_url = true;
        size_t hash = s.find(L'#');
        size_t q = s.find(L'?');
        if (q == std::wstring::npos || (hash != std::wstring::npos && q > hash)) {
            out.cleaned = s;
            return out;
        }
        std::wstring base = s.substr(0, q);
        std::wstring query = (hash == std::wstring::npos) ? s.substr(q + 1) : s.substr(q + 1, hash - q - 1);
        std::wstring frag = (hash == std::wstring::npos) ? L"" : s.substr(hash);

        auto is_tracking = [](const std::wstring &kv) -> bool {
            size_t eq = kv.find(L'=');
            std::wstring key = (eq == std::wstring::npos) ? kv : kv.substr(0, eq);
            for (auto &ch : key) {
                if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
            }
            if (key.rfind(L"utm_", 0) == 0) return true;
            return key == L"fbclid" || key == L"gclid" || key == L"dclid" ||
                   key == L"gbraid" || key == L"wbraid" || key == L"msclkid" ||
                   key == L"yclid" || key == L"igshid" || key == L"si" ||
                   key == L"mc_cid" || key == L"mc_eid" || key == L"spm" ||
                   key == L"ref_src" || key == L"ref_url" || key == L"mkt_tok" ||
                   key == L"_hsenc" || key == L"_hsmi" || key == L"oly_enc_id" ||
                   key == L"oly_anon_id" || key == L"vero_id" || key == L"s_kwcid";
        };

        std::wstring kept;
        size_t pos = 0;
        while (pos <= query.size()) {
            size_t amp = query.find(L'&', pos);
            std::wstring part = (amp == std::wstring::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
            if (!part.empty()) {
                if (is_tracking(part)) {
                    ++out.removed;
                } else {
                    if (!kept.empty()) kept.push_back(L'&');
                    kept += part;
                }
            }
            if (amp == std::wstring::npos) break;
            pos = amp + 1;
        }
        out.cleaned = kept.empty() ? (base + frag) : (base + L"?" + kept + frag);
        return out;
    }

    static std::wstring normalize_clipboard_whitespace(const std::wstring &raw) {
        std::wstring s = raw;
        // 統一換行並去掉每行尾端空白與過多連續空行
        std::vector<std::wstring> lines;
        std::wstring cur;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == L'\r') {
                if (i + 1 < s.size() && s[i + 1] == L'\n') ++i;
                while (!cur.empty() && (cur.back() == L' ' || cur.back() == L'\t')) cur.pop_back();
                lines.push_back(cur);
                cur.clear();
            } else if (s[i] == L'\n') {
                while (!cur.empty() && (cur.back() == L' ' || cur.back() == L'\t')) cur.pop_back();
                lines.push_back(cur);
                cur.clear();
            } else {
                cur.push_back(s[i]);
            }
        }
        while (!cur.empty() && (cur.back() == L' ' || cur.back() == L'\t')) cur.pop_back();
        lines.push_back(cur);

        size_t first = 0, last = lines.size();
        while (first < last && lines[first].empty()) ++first;
        while (last > first && lines[last - 1].empty()) --last;

        std::wstring out;
        int blankRun = 0;
        for (size_t i = first; i < last; ++i) {
            if (lines[i].empty()) {
                if (++blankRun > 1) continue;
            } else {
                blankRun = 0;
            }
            if (!out.empty()) out.push_back(L'\n');
            out += lines[i];
        }
        return trim_ws(out);
    }

    static std::wstring wrap_inline_or_block_code(const std::wstring &raw) {
        std::wstring s = trim_ws(raw);
        if (s.empty()) return L"";
        if (s.find(L'\n') != std::wstring::npos || s.find(L'\r') != std::wstring::npos) {
            return L"```\n" + s + L"\n```";
        }
        if (s.find(L'`') != std::wstring::npos) {
            return L"`` " + s + L" ``";
        }
        return L"`" + s + L"`";
    }

    static bool read_clipboard_text(std::wstring &out) {
        out.clear();
        if (!OpenClipboard(nullptr)) return false;
        HANDLE hData = GetClipboardData(CF_UNICODETEXT);
        bool ok = false;
        if (hData) {
            const wchar_t *psz = static_cast<const wchar_t *>(GlobalLock(hData));
            if (psz) {
                size_t maxLen = 8192;
                size_t len = 0;
                while (len < maxLen && psz[len] != L'\0') ++len;
                out.assign(psz, len);
                ok = true;
                GlobalUnlock(hData);
            }
        }
        CloseClipboard();
        return ok;
    }

    void apply_result(ITfContext *pic, cedryu::win::KeyResult res) {
        std::wstring toastMsg;
        bool toastAccent = true;

        if (!res.commit_text.empty() && res.commit_text.find(L'\x01') != std::wstring::npos) {
            const std::wstring kOpenSettings = L"\x01@OPEN_SETTINGS";
            const std::wstring kOpenGuide = L"\x01@OPEN_GUIDE";
            const std::wstring kOpenDir = L"\x01@OPEN_CONFIG_DIR";
            const std::wstring kClipClean = L"\x01@CLIP_CLEAN_URL";
            const std::wstring kClipMd = L"\x01@CLIP_MD_LINK";
            const std::wstring kClipTrim = L"\x01@CLIP_TRIM";
            const std::wstring kClipCode = L"\x01@CLIP_CODE";
            const std::wstring kClipTpl = L"\x01@CLIP_TPL:";

            if (auto pos = res.commit_text.find(kOpenGuide); pos != std::wstring::npos) {
                res.commit_text.erase(pos, kOpenGuide.size());
                open_settings_app(true);
                toastMsg = L"正在開啟互動教學";
            } else if (auto pos = res.commit_text.find(kOpenSettings); pos != std::wstring::npos) {
                res.commit_text.erase(pos, kOpenSettings.size());
                open_settings_app(false);
                toastMsg = L"正在開啟設定視窗";
            } else if (auto pos = res.commit_text.find(kOpenDir); pos != std::wstring::npos) {
                res.commit_text.erase(pos, kOpenDir.size());
                std::wstring dir = cedryu::win::get_config_dir();
                cedryu::win::ensure_directory_recursive(dir);
                ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                toastMsg = L"已開啟設定資料夾";
            } else if (auto pos = res.commit_text.find(kClipClean); pos != std::wstring::npos) {
                std::wstring clip;
                if (!read_clipboard_text(clip) || trim_ws(clip).empty()) {
                    res.commit_text.erase(pos, kClipClean.size());
                    toastMsg = L"剪貼簿是空的";
                    toastAccent = false;
                } else {
                    UrlCleanResult cr = clean_url_tracking_params_safe(clip);
                    if (!cr.is_url) {
                        res.commit_text.erase(pos, kClipClean.size());
                        toastMsg = L"剪貼簿不是 http(s) 網址";
                        toastAccent = false;
                    } else {
                        res.commit_text.replace(pos, kClipClean.size(), cr.cleaned);
                        toastMsg = (cr.removed > 0)
                                       ? (L"已清理 " + std::to_wstring(cr.removed) + L" 個追蹤碼")
                                       : L"網址乾淨，已貼上";
                    }
                }
            } else if (auto pos = res.commit_text.find(kClipMd); pos != std::wstring::npos) {
                std::wstring clip;
                UrlCleanResult cr;
                if (read_clipboard_text(clip)) cr = clean_url_tracking_params_safe(clip);
                if (!cr.is_url) {
                    res.commit_text.erase(pos, kClipMd.size());
                    toastMsg = L"剪貼簿不是 http(s) 網址";
                    toastAccent = false;
                } else {
                    res.commit_text.replace(pos, kClipMd.size(), L"[](" + cr.cleaned + L")");
                    toastMsg = (cr.removed > 0)
                                   ? (L"已清 " + std::to_wstring(cr.removed) + L" 個參數並轉 MD 連結")
                                   : L"已插入 Markdown 連結";
                }
            } else if (auto pos = res.commit_text.find(kClipTrim); pos != std::wstring::npos) {
                std::wstring clip;
                if (!read_clipboard_text(clip) || trim_ws(clip).empty()) {
                    res.commit_text.erase(pos, kClipTrim.size());
                    toastMsg = L"剪貼簿是空的";
                    toastAccent = false;
                } else {
                    res.commit_text.replace(pos, kClipTrim.size(), normalize_clipboard_whitespace(clip));
                    toastMsg = L"已整理剪貼簿空白";
                }
            } else if (auto pos = res.commit_text.find(kClipCode); pos != std::wstring::npos) {
                std::wstring clip;
                if (!read_clipboard_text(clip) || trim_ws(clip).empty()) {
                    res.commit_text.erase(pos, kClipCode.size());
                    toastMsg = L"剪貼簿是空的";
                    toastAccent = false;
                } else {
                    res.commit_text.replace(pos, kClipCode.size(), wrap_inline_or_block_code(clip));
                    toastMsg = L"已包成程式碼格式";
                }
            } else if (auto pos = res.commit_text.find(kClipTpl); pos != std::wstring::npos) {
                std::wstring tpl = res.commit_text.substr(pos + kClipTpl.size());
                std::wstring clip;
                bool hasClip = read_clipboard_text(clip) && !clip.empty();
                size_t p = 0;
                const std::wstring ph = L"{clipboard}";
                while ((p = tpl.find(ph, p)) != std::wstring::npos) {
                    tpl.replace(p, ph.size(), clip);
                    p += clip.size();
                }
                res.commit_text.replace(pos, res.commit_text.size() - pos, tpl);
                toastMsg = hasClip ? L"已代入剪貼簿內容" : L"剪貼簿是空的，已保留空位";
                toastAccent = hasClip;
            } else {
                struct StyleTok { const wchar_t *tok; uint32_t mode; };
                static const StyleTok kStyleToks[] = {
                    { L"@STYLE_MIMIC", 0 },
                    { L"@STYLE_BUSINESS", 1 },
                    { L"@STYLE_WARM", 2 },
                    { L"@STYLE_BULLETS", 3 },
                    { L"@STYLE_CASUAL", 4 },
                    { L"@STYLE_EN_PRO", 5 },
                };
                for (const auto &st : kStyleToks) {
                    std::wstring tok(st.tok);
                    if (auto pos = res.commit_text.find(tok); pos != std::wstring::npos) {
                        std::wstring clip;
                        if (!read_clipboard_text(clip) || trim_ws(clip).empty()) {
                            res.commit_text.erase(pos, tok.size());
                            toastMsg = L"剪貼簿是空的，請先複製要潤飾的文字";
                            toastAccent = false;
                        } else {
                            cedryu::win::RewriteOutput rw = core_.rewrite_text(session_, st.mode, clip);
                            if (rw.ok) {
                                res.commit_text.replace(pos, tok.size(), rw.output);
                                toastMsg = rw.status;
                                toastAccent = true;
                            } else {
                                res.commit_text.erase(pos, tok.size());
                                toastMsg = rw.status.empty() ? L"未能套用語氣潤飾" : rw.status;
                                toastAccent = false;
                            }
                        }
                        break;
                    }
                }
            }
        }

        auto *session = new EditSession(this, pic, std::move(res));
        HRESULT hrSession = S_OK;
        pic->RequestEditSession(client_id_, session, TF_ES_SYNC | TF_ES_READWRITE, &hrSession);
        session->Release();

        if (!toastMsg.empty()) {
            cand_wnd_.show_result_toast(toastMsg, toastAccent);
        }
    }

    void do_edit_session(TfEditCookie ec, ITfContext *pic, const cedryu::win::KeyResult &res) {
        if (!res.commit_text.empty()) {
            if (composition_) {
                ITfRange *compRange = nullptr;
                if (SUCCEEDED(composition_->GetRange(&compRange)) && compRange) {
                    compRange->SetText(ec, 0, res.commit_text.c_str(),
                                       static_cast<LONG>(res.commit_text.size()));
                    compRange->Collapse(ec, TF_ANCHOR_END);
                    TF_SELECTION sel{};
                    sel.range = compRange;
                    sel.style.ase = TF_AE_NONE;
                    sel.style.fInterimChar = FALSE;
                    pic->SetSelection(ec, 1, &sel);
                    compRange->Release();
                }
                composition_->EndComposition(ec);
                composition_->Release();
                composition_ = nullptr;
            } else {
                TF_SELECTION sel{};
                ULONG fetched = 0;
                if (SUCCEEDED(pic->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) &&
                    fetched == 1 && sel.range) {
                    sel.range->SetText(ec, 0, res.commit_text.c_str(),
                                       static_cast<LONG>(res.commit_text.size()));
                    sel.range->Collapse(ec, TF_ANCHOR_END);
                    pic->SetSelection(ec, 1, &sel);
                    sel.range->Release();
                }
            }
        }

        RECT anchor{};
        bool hasAnchor = false;
        ITfContextView *view = nullptr;
        pic->GetActiveView(&view);

        if (!res.preedit_text.empty()) {
            if (!composition_) {
                ITfContextComposition *cc = nullptr;
                if (SUCCEEDED(pic->QueryInterface(IID_ITfContextComposition,
                                                  reinterpret_cast<void **>(&cc))) && cc) {
                    TF_SELECTION sel{};
                    ULONG fetched = 0;
                    if (SUCCEEDED(pic->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) &&
                        fetched == 1 && sel.range) {
                        cc->StartComposition(ec, sel.range,
                                             static_cast<ITfCompositionSink *>(this),
                                             &composition_);
                        sel.range->Release();
                    }
                    cc->Release();
                }
            }
            if (composition_) {
                ITfRange *compRange = nullptr;
                if (SUCCEEDED(composition_->GetRange(&compRange)) && compRange) {
                    compRange->SetText(ec, 0, res.preedit_text.c_str(),
                                       static_cast<LONG>(res.preedit_text.size()));
                    if (view) {
                        BOOL clipped = FALSE;
                        if (SUCCEEDED(view->GetTextExt(ec, compRange, &anchor, &clipped))) {
                            hasAnchor = true;
                        }
                    }
                    ITfRange *caret = nullptr;
                    if (SUCCEEDED(compRange->Clone(&caret)) && caret) {
                        caret->Collapse(ec, TF_ANCHOR_START);
                        LONG pos = res.cursor_pos >= 0
                            ? std::min(static_cast<LONG>(res.cursor_pos),
                                       static_cast<LONG>(res.preedit_text.size()))
                            : static_cast<LONG>(res.preedit_text.size());
                        if (pos > 0) {
                            LONG shifted = 0;
                            caret->ShiftEnd(ec, pos, &shifted, nullptr);
                            caret->Collapse(ec, TF_ANCHOR_END);
                        }
                        TF_SELECTION sel{};
                        sel.range = caret;
                        sel.style.ase = TF_AE_NONE;
                        sel.style.fInterimChar = FALSE;
                        pic->SetSelection(ec, 1, &sel);
                        caret->Release();
                    }
                    compRange->Release();
                }
            }
        } else if (composition_) {
            ITfRange *compRange = nullptr;
            if (SUCCEEDED(composition_->GetRange(&compRange)) && compRange) {
                compRange->SetText(ec, 0, L"", 0);
                compRange->Release();
            }
            composition_->EndComposition(ec);
            composition_->Release();
            composition_ = nullptr;
        }

        if (!hasAnchor && view) {
            TF_SELECTION sel{};
            ULONG fetched = 0;
            if (SUCCEEDED(pic->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) &&
                fetched == 1 && sel.range) {
                BOOL clipped = FALSE;
                if (SUCCEEDED(view->GetTextExt(ec, sel.range, &anchor, &clipped))) {
                    hasAnchor = true;
                }
                sel.range->Release();
            }
        }

        if (hasAnchor) {
            last_anchor_ = anchor;
            has_last_anchor_ = true;
        }

        if (!res.candidates.empty()) {
            if (hasAnchor) {
                cand_wnd_.show(anchor, res.candidates, res.candidate_cursor, res.preedit_text);
            }
        } else {
            cand_wnd_.hide();
        }

        if (view) view->Release();
        composing_ = !res.preedit_text.empty() || !res.candidates.empty() || composition_ != nullptr;
    }

    std::atomic<LONG> ref_count_;
    ITfThreadMgr *thread_mgr_ = nullptr;
    TfClientId client_id_ = TF_CLIENTID_NULL;
    DWORD thread_sink_cookie_ = TF_INVALID_COOKIE;
    DWORD openclose_sink_cookie_ = TF_INVALID_COOKIE;
    ITfComposition *composition_ = nullptr;
    bool composing_ = false;
    bool english_mode_ = false;
    bool updating_compartment_ = false;

    bool shift_tap_armed_ = false;
    UINT shift_tap_vk_ = 0;
    ULONGLONG shift_down_ms_ = 0;
    HWND last_fullscreen_hwnd_ = nullptr;

    RECT last_anchor_{};
    bool has_last_anchor_ = false;

    cedryu::win::WinConfig wcfg_{};
    cedryu::win::SharedState shared_state_;
    LONG last_config_gen_ = -1;
    uint64_t last_config_mtime_ = 0;
    ULONGLONG last_mtime_check_ms_ = 0;

    cedryu::win::CoreDll core_;
    CedryuSession *session_ = nullptr;
    CandidateWindow cand_wnd_;
    ModeIndicatorWindow mode_wnd_;
};

class CedryuClassFactory final : public IClassFactory {
public:
    CedryuClassFactory() : ref_count_(1) { g_dllRefs.fetch_add(1); }
    ~CedryuClassFactory() { g_dllRefs.fetch_sub(1); }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppvObj = static_cast<IClassFactory *>(this);
            AddRef();
            return S_OK;
        }
        *ppvObj = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(ref_count_.fetch_add(1) + 1);
    }

    STDMETHODIMP_(ULONG) Release() override {
        LONG c = ref_count_.fetch_sub(1) - 1;
        if (c == 0) delete this;
        return static_cast<ULONG>(c);
    }

    STDMETHODIMP CreateInstance(IUnknown *pUnkOuter, REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        *ppvObj = nullptr;
        if (pUnkOuter) return CLASS_E_NOAGGREGATION;
        auto *svc = new (std::nothrow) CedryuTextService();
        if (!svc) return E_OUTOFMEMORY;
        HRESULT hr = svc->QueryInterface(riid, ppvObj);
        svc->Release();
        return hr;
    }

    STDMETHODIMP LockServer(BOOL fLock) override {
        if (fLock) g_dllRefs.fetch_add(1);
        else g_dllRefs.fetch_sub(1);
        return S_OK;
    }

private:
    std::atomic<LONG> ref_count_;
};

void invoke_install_layout_or_tip(bool install) {
    HMODULE hInput = LoadLibraryW(L"input.dll");
    if (!hInput) return;
    using FnInstallLayoutOrTip = BOOL(WINAPI *)(LPCWSTR, DWORD);
    auto fn = reinterpret_cast<FnInstallLayoutOrTip>(GetProcAddress(hInput, "InstallLayoutOrTip"));
    if (fn) {
        fn(kLayoutTipStr, install ? 0u : 1u);
    }
    FreeLibrary(hInput);
}

std::wstring clsid_key_path() {
    wchar_t guidStr[64]{};
    StringFromGUID2(kClsidCedryuType, guidStr, 64);
    return std::wstring(L"CLSID\\") + guidStr;
}

HRESULT register_com_server() {
    std::wstring dllPath = get_module_path();
    if (dllPath.empty()) return E_FAIL;

    std::wstring keyPath = clsid_key_path();
    HKEY hKey = nullptr;
    LONG rc = RegCreateKeyExW(HKEY_CLASSES_ROOT, keyPath.c_str(), 0, nullptr,
                              REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr);
    if (rc != ERROR_SUCCESS) return HRESULT_FROM_WIN32(rc);
    RegSetValueExW(hKey, nullptr, 0, REG_SZ,
                   reinterpret_cast<const BYTE *>(kImeDisplayName),
                   static_cast<DWORD>((std::wcslen(kImeDisplayName) + 1) * sizeof(wchar_t)));

    HKEY hInproc = nullptr;
    rc = RegCreateKeyExW(hKey, L"InprocServer32", 0, nullptr,
                         REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hInproc, nullptr);
    if (rc == ERROR_SUCCESS) {
        RegSetValueExW(hInproc, nullptr, 0, REG_SZ,
                       reinterpret_cast<const BYTE *>(dllPath.c_str()),
                       static_cast<DWORD>((dllPath.size() + 1) * sizeof(wchar_t)));
        const wchar_t *model = L"Apartment";
        RegSetValueExW(hInproc, L"ThreadingModel", 0, REG_SZ,
                       reinterpret_cast<const BYTE *>(model),
                       static_cast<DWORD>((std::wcslen(model) + 1) * sizeof(wchar_t)));
        RegCloseKey(hInproc);
    }
    RegCloseKey(hKey);
    return HRESULT_FROM_WIN32(rc);
}

HRESULT register_tsf_profile(bool reg) {
    ITfInputProcessorProfileMgr *mgr = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_ITfInputProcessorProfileMgr, reinterpret_cast<void **>(&mgr));
    if (SUCCEEDED(hr) && mgr) {
        if (reg) {
            std::wstring dllPath = get_module_path();
            hr = mgr->RegisterProfile(
                kClsidCedryuType,
                kLangZhTw,
                kGuidProfileZhTw,
                kImeDisplayName,
                static_cast<ULONG>(std::wcslen(kImeDisplayName)),
                dllPath.c_str(),
                static_cast<ULONG>(dllPath.size()),
                0,
                nullptr,
                0,
                TRUE,
                0);
        } else {
            hr = mgr->UnregisterProfile(kClsidCedryuType, kLangZhTw, kGuidProfileZhTw, 0);
        }
        mgr->Release();
    }

    ITfCategoryMgr *cat = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_ITfCategoryMgr, reinterpret_cast<void **>(&cat))) && cat) {
        const GUID *cats[] = {
            &GUID_TFCAT_TIP_KEYBOARD,
            &GUID_TFCAT_TIPCAP_UIELEMENTENABLED,
            &GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT,
            &kCatImmersiveSupport,
            &kCatSystraySupport,
        };
        for (const GUID *g : cats) {
            if (reg) cat->RegisterCategory(kClsidCedryuType, *g, kClsidCedryuType);
            else cat->UnregisterCategory(kClsidCedryuType, *g, kClsidCedryuType);
        }
        cat->Release();
    }
    return hr;
}

} // namespace

BOOL APIENTRY DllMain(HINSTANCE hInstance, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hInstance;
        DisableThreadLibraryCalls(hInstance);
    } else if (reason == DLL_PROCESS_DETACH && reserved == nullptr) {
        CandidateWindow::unregister_class();
        ModeIndicatorWindow::unregister_class();
    }
    return TRUE;
}

STDAPI DllCanUnloadNow() {
    return g_dllRefs.load() == 0 ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void **ppvObj) {
    if (!ppvObj) return E_INVALIDARG;
    *ppvObj = nullptr;
    if (!IsEqualCLSID(rclsid, kClsidCedryuType)) return CLASS_E_CLASSNOTAVAILABLE;
    auto *factory = new (std::nothrow) CedryuClassFactory();
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(riid, ppvObj);
    factory->Release();
    return hr;
}

STDAPI DllRegisterServer() {
    HRESULT hr = register_com_server();
    if (FAILED(hr)) return hr;
    hr = register_tsf_profile(true);
    if (FAILED(hr)) return hr;
    invoke_install_layout_or_tip(true);
    return S_OK;
}

STDAPI DllUnregisterServer() {
    invoke_install_layout_or_tip(false);
    register_tsf_profile(false);
    RegDeleteTreeW(HKEY_CLASSES_ROOT, clsid_key_path().c_str());
    return S_OK;
}
