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

class ICandidateClickHandler {
public:
    virtual ~ICandidateClickHandler() = default;
    virtual void on_candidate_clicked(size_t index) = 0;
    virtual void on_open_settings() = 0;
};

class CandidateWindow {
public:
    CandidateWindow() = default;
    ~CandidateWindow() { destroy(); }

    static void unregister_class() {
        if (g_candClassRegistered.exchange(false)) {
            UnregisterClassW(kCandClassName, g_hInst);
        }
    }

    void set_click_handler(ICandidateClickHandler *handler) { handler_ = handler; }

    void set_style(bool vertical, int theme_mode) {
        vertical_ = vertical;
        theme_mode_ = theme_mode;
    }

    void show(const RECT &anchor, const std::vector<cedryu::win::CandidateItem> &items, int32_t cursor) {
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

        items_ = items;
        cursor_ = std::max(0, std::min(static_cast<int>(cursor), static_cast<int>(items_.size()) - 1));
        if (hover_idx_ >= static_cast<int>(items_.size())) hover_idx_ = -1;
        ensure_fonts();

        HDC hdc = GetDC(hwnd_);
        int outerPadX = scale(8);
        int outerPadY = scale(7);
        int gearSize = scale(22);

        item_rects_.assign(items_.size(), RECT{});
        int w = 0;
        int h = 0;

        if (vertical_) {
            int maxContentW = scale(176);
            int rowH = scale(32);
            int gapCol = scale(16);

            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring idxStr = std::to_wstring(i + 1);
                SIZE szIdx{}, szTxt{}, szCmt{};
                HFONT old = static_cast<HFONT>(SelectObject(hdc, small_font_));
                GetTextExtentPoint32W(hdc, idxStr.c_str(), static_cast<int>(idxStr.size()), &szIdx);
                if (!items_[i].comment.empty()) {
                    GetTextExtentPoint32W(hdc, items_[i].comment.c_str(),
                                          static_cast<int>(items_[i].comment.size()), &szCmt);
                }
                SelectObject(hdc, font_);
                GetTextExtentPoint32W(hdc, items_[i].text.c_str(),
                                      static_cast<int>(items_[i].text.size()), &szTxt);
                SelectObject(hdc, old);

                int rowW = scale(28) + szTxt.cx + scale(14);
                if (!items_[i].comment.empty()) {
                    rowW += gapCol + szCmt.cx + scale(14);
                }
                if (i == 0) rowW += gearSize + scale(4);
                if (szTxt.cy + scale(12) > rowH) rowH = szTxt.cy + scale(12);
                if (rowW > maxContentW) maxContentW = rowW;
            }

            int rowGap = scale(2);
            w = std::min(maxContentW + outerPadX * 2, scale(540));
            h = outerPadY * 2 + static_cast<int>(items_.size()) * rowH +
                std::max(0, static_cast<int>(items_.size()) - 1) * rowGap;

            for (size_t i = 0; i < items_.size(); ++i) {
                int top = outerPadY + static_cast<int>(i) * (rowH + rowGap);
                int rightEdge = w - outerPadX - (i == 0 ? (gearSize + scale(4)) : 0);
                item_rects_[i] = RECT{ outerPadX, top, rightEdge, top + rowH };
            }
            gear_rect_ = RECT{ w - outerPadX - gearSize, outerPadY + (rowH - gearSize) / 2,
                               w - outerPadX, outerPadY + (rowH + gearSize) / 2 };
        } else {
            // 橫式排列（超長時自動換行）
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
                if (!items_[i].comment.empty()) {
                    GetTextExtentPoint32W(hdc, items_[i].comment.c_str(),
                                          static_cast<int>(items_[i].comment.size()), &szCmt);
                }
                SelectObject(hdc, font_);
                GetTextExtentPoint32W(hdc, items_[i].text.c_str(),
                                      static_cast<int>(items_[i].text.size()), &szTxt);
                SelectObject(hdc, old);

                if (szTxt.cy + scale(12) > chipH) chipH = szTxt.cy + scale(12);
                int chipW = scale(12) + szIdx.cx + scale(6) + szTxt.cx + scale(12);
                if (!items_[i].comment.empty()) chipW += scale(6) + szCmt.cx + scale(8);

                if (i > 0 && curX + chipW + outerPadX > maxBarW) {
                    curX = outerPadX;
                    curY += chipH + chipGapY;
                }
                item_rects_[i] = RECT{ curX, curY, curX + chipW, curY + chipH };
                curX += chipW + chipGapX;
                if (curX > maxLineRight) maxLineRight = curX;
            }

            int gearX = maxLineRight + scale(2);
            w = gearX + gearSize + outerPadX;
            h = curY + chipH + outerPadY;
            gear_rect_ = RECT{ w - outerPadX - gearSize, outerPadY + (chipH - gearSize) / 2,
                               w - outerPadX, outerPadY + (chipH + gearSize) / 2 };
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
        if (hwnd_ && IsWindowVisible(hwnd_)) {
            ShowWindow(hwnd_, SW_HIDE);
        }
        items_.clear();
        item_rects_.clear();
        hover_idx_ = -1;
        hover_gear_ = false;
    }

    void destroy() {
        if (hwnd_) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
        if (font_) { DeleteObject(font_); font_ = nullptr; }
        if (bold_font_) { DeleteObject(bold_font_); bold_font_ = nullptr; }
        if (small_font_) { DeleteObject(small_font_); small_font_ = nullptr; }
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
            kCandClassName,
            L"",
            WS_POPUP,
            0, 0, 120, 120,
            nullptr, nullptr, g_hInst, this);
        if (hwnd_) {
            dpi_ = get_window_dpi_safe(hwnd_);
            theme_initialized_ = false;
        }
        return hwnd_ != nullptr;
    }

    void ensure_fonts() {
        UINT curDpi = get_window_dpi_safe(hwnd_);
        if (font_ && bold_font_ && small_font_ && curDpi == dpi_) return;
        dpi_ = curDpi;
        if (font_) DeleteObject(font_);
        if (bold_font_) DeleteObject(bold_font_);
        if (small_font_) DeleteObject(small_font_);

        int mainH = -MulDiv(11, static_cast<int>(dpi_), 96);
        int smallH = -MulDiv(9, static_cast<int>(dpi_), 96);
        font_ = CreateFontW(mainH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                            L"Microsoft JhengHei UI");
        bold_font_ = CreateFontW(mainH, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                                 L"Microsoft JhengHei UI");
        small_font_ = CreateFontW(smallH, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                                  L"Segoe UI");
    }

    int scale(int px) const {
        return MulDiv(px, static_cast<int>(dpi_), 96);
    }

    int hit_test_item(POINT pt) const {
        for (size_t i = 0; i < item_rects_.size(); ++i) {
            if (PtInRect(&item_rects_[i], pt)) return static_cast<int>(i);
        }
        return -1;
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
                bool gear = PtInRect(&self->gear_rect_, pt) != FALSE;
                if (idx != self->hover_idx_ || gear != self->hover_gear_) {
                    self->hover_idx_ = idx;
                    self->hover_gear_ = gear;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                self->tracking_mouse_ = false;
                if (self->hover_idx_ != -1 || self->hover_gear_) {
                    self->hover_idx_ = -1;
                    self->hover_gear_ = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            case WM_LBUTTONDOWN: {
                POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                if (PtInRect(&self->gear_rect_, pt)) {
                    if (self->handler_) self->handler_->on_open_settings();
                    return 0;
                }
                int idx = self->hit_test_item(pt);
                if (idx >= 0 && self->handler_) {
                    self->handler_->on_candidate_clicked(static_cast<size_t>(idx));
                }
                return 0;
            }
            case WM_RBUTTONUP: {
                if (self->handler_) self->handler_->on_open_settings();
                return 0;
            }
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
            // Windows 11 Acrylic 半透明霧面底色（Win10 無 Acrylic 時自動切換為 255 不透明卡片）
            uint8_t bgAlpha = backdrop_ ? (dark_ ? 168 : 182) : 255;
            if (dark_) canvas_.clear(28, 31, 38, bgAlpha);
            else canvas_.clear(247, 249, 252, bgAlpha);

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
                    if (selected) {
                        canvas_.draw_text(small_font_, idxStr, idxRc,
                                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                          dark_ ? 147 : 37, dark_ ? 197 : 99, dark_ ? 253 : 235);
                    } else {
                        canvas_.draw_text(small_font_, idxStr, idxRc,
                                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                          dark_ ? 148 : 115, dark_ ? 158 : 125, dark_ ? 175 : 140);
                    }

                    int rightLimit = irc.right - scale(10);
                    if (!items_[i].comment.empty()) {
                        SIZE szCmt{};
                        HFONT old = static_cast<HFONT>(SelectObject(canvas_.dc(), small_font_));
                        GetTextExtentPoint32W(canvas_.dc(), items_[i].comment.c_str(),
                                              static_cast<int>(items_[i].comment.size()), &szCmt);
                        SelectObject(canvas_.dc(), old);

                        int badgeW = szCmt.cx + scale(12);
                        int badgeH = std::min(irc.bottom - irc.top - scale(8), szCmt.cy + scale(4));
                        RECT badgeRc{ rightLimit - badgeW,
                                      (irc.top + irc.bottom - badgeH) / 2,
                                      rightLimit,
                                      (irc.top + irc.bottom + badgeH) / 2 };
                        if (dark_) canvas_.fill_round_rect(badgeRc, static_cast<float>(scale(4)), 255, 255, 255, 22);
                        else canvas_.fill_round_rect(badgeRc, static_cast<float>(scale(4)), 37, 99, 235, 20);

                        canvas_.draw_text(small_font_, items_[i].comment, badgeRc,
                                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                          dark_ ? 180 : 71, dark_ ? 192 : 85, dark_ ? 212 : 105);
                        rightLimit = badgeRc.left - scale(8);
                    }

                    RECT txtRc{ irc.left + scale(30), irc.top, rightLimit, irc.bottom };
                    if (dark_) {
                        canvas_.draw_text(selected ? bold_font_ : font_, items_[i].text, txtRc,
                                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                          selected ? 255 : 230, selected ? 255 : 233, selected ? 255 : 240);
                    } else {
                        canvas_.draw_text(selected ? bold_font_ : font_, items_[i].text, txtRc,
                                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                          selected ? 15 : 35, selected ? 23 : 43, selected ? 42 : 58);
                    }
                } else {
                    // 橫式膠囊渲染
                    RECT idxRc{ irc.left + scale(8), irc.top, irc.left + scale(22), irc.bottom };
                    canvas_.draw_text(small_font_, idxStr, idxRc,
                                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                                      selected ? (dark_ ? 147 : 37) : (dark_ ? 148 : 115),
                                      selected ? (dark_ ? 197 : 99) : (dark_ ? 158 : 125),
                                      selected ? (dark_ ? 253 : 235) : (dark_ ? 175 : 140));

                    int rightLimit = irc.right - scale(8);
                    if (!items_[i].comment.empty()) {
                        RECT cmtRc{ irc.left + scale(24), irc.top, rightLimit, irc.bottom };
                        canvas_.draw_text(small_font_, items_[i].comment, cmtRc,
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

            // 右上角齒輪快捷按鈕（點擊直接開啟設定視窗）
            if (hover_gear_) {
                if (dark_) canvas_.fill_round_rect(gear_rect_, static_cast<float>(scale(5)), 255, 255, 255, 34);
                else canvas_.fill_round_rect(gear_rect_, static_cast<float>(scale(5)), 15, 23, 42, 22);
            }
            canvas_.draw_text(small_font_, L"\u2699", gear_rect_,
                              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                              hover_gear_ ? (dark_ ? 240 : 37) : (dark_ ? 140 : 145),
                              hover_gear_ ? (dark_ ? 244 : 99) : (dark_ ? 150 : 155),
                              hover_gear_ ? (dark_ ? 250 : 235) : (dark_ ? 165 : 170));

            if (!backdrop_) {
                if (dark_) canvas_.stroke_border_1px(64, 70, 82, 255);
                else canvas_.stroke_border_1px(210, 216, 226, 255);
            }

            BitBlt(hdc, 0, 0, w, h, canvas_.dc(), 0, 0, SRCCOPY);
        }

        EndPaint(hwnd, &ps);
    }

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT bold_font_ = nullptr;
    HFONT small_font_ = nullptr;
    UINT dpi_ = 96;
    int cursor_ = 0;
    int hover_idx_ = -1;
    bool hover_gear_ = false;
    bool tracking_mouse_ = false;
    bool vertical_ = true;
    int theme_mode_ = 0;
    bool dark_ = false;
    bool backdrop_ = false;
    bool theme_initialized_ = false;
    RECT gear_rect_{};
    std::vector<RECT> item_rects_;
    ICandidateClickHandler *handler_ = nullptr;
    std::vector<cedryu::win::CandidateItem> items_;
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

    void on_open_settings() override {
        std::wstring exe = get_module_dir() + L"\\cedryu-settings.exe";
        if (GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES) {
            ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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

    void apply_result(ITfContext *pic, cedryu::win::KeyResult res) {
        auto *session = new EditSession(this, pic, std::move(res));
        HRESULT hrSession = S_OK;
        pic->RequestEditSession(client_id_, session, TF_ES_SYNC | TF_ES_READWRITE, &hrSession);
        session->Release();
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
                cand_wnd_.show(anchor, res.candidates, res.candidate_cursor);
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
