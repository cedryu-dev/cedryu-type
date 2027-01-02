// Copyright 2026 Cedryu Type Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Modern native Win32 Settings, Personal Style Profile, Interactive Guide & Updater GUI
 * for Cedryu Type (cedryu-settings.exe).
 *   - Windows 11 Fluent-inspired left sidebar navigation + rounded card canvas
 *   - Double-buffered GDI rendering + owner-drawn rounded buttons (full Dark/Light sync)
 *   - Per-Monitor DPI v2 scaling
 *   - Pure WinHTTP + BCrypt SHA-256 updater (never linked into cedryu_tsf.dll)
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

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#pragma comment(lib, "comctl32.lib")

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>

#include "cedryu_win_config.hpp"
#include "cedryu_updater.hpp"

namespace {

static const wchar_t *kSettingsWndClass = L"CedryuTypeSettingsWindow";
static constexpr UINT kMsgOpenGuide = WM_APP + 101;
static constexpr UINT kMsgUpdateCheckDone = WM_APP + 102;
static constexpr UINT kMsgUpdateDlProgress = WM_APP + 103;
static constexpr UINT kMsgUpdateDlDone = WM_APP + 104;

enum CtrlId : int {
    ID_CB_ORIENTATION = 101,
    ID_CB_THEME = 102,
    ID_CB_PAGESIZE = 103,
    ID_CHK_TOAST = 104,

    ID_CB_SHIFT_MODE = 201,
    ID_CHK_GAME_FULLSCREEN = 202,
    ID_CHK_REMEMBER_MODE = 203,
    ID_CHK_DEFAULT_ENG = 204,

    ID_CHK_QUICK_PUNCT = 301,
    ID_CHK_SMART_PUNCT = 302,
    ID_CHK_AUTOCOMPLETE = 303,
    ID_CHK_TYPO = 304,
    ID_CHK_AUTO_ENG = 305,
    ID_CHK_AUTO_SPACE = 306,
    ID_CHK_SMART_HELPERS = 307,
    ID_CB_LANG_MODE = 308,
    ID_LBL_STYLE_SUMMARY = 310,
    ID_LBL_STYLE_PRIVACY = 311,
    ID_BTN_RESET_STYLE = 312,

    ID_EDT_SANDBOX = 350,
    ID_BTN_CLEAR_SANDBOX = 351,

    ID_BTN_RESET = 401,
    ID_BTN_APPLY = 402,
    ID_BTN_SAVE_CLOSE = 403,
    ID_BTN_OPEN_DIR = 404,
    ID_LBL_STATUS = 405,

    ID_LBL_CUR_VER = 501,
    ID_CHK_AUTO_CHECK_UPDATE = 502,
    ID_BTN_CHECK_UPDATE = 503,
    ID_BTN_DOWNLOAD_INSTALL = 504,
    ID_BTN_OPEN_RELEASES = 505,
    ID_PROG_UPDATE = 506,
    ID_LBL_UPDATE_DETAIL = 507,
    ID_EDT_RELEASE_NOTES = 508,
    ID_LBL_ABOUT_INFO = 509,
};

struct UiPalette {
    bool dark = false;
    COLORREF bg = RGB(244, 247, 252);
    COLORREF sidebar = RGB(236, 241, 249);
    COLORREF card = RGB(255, 255, 255);
    COLORREF border = RGB(218, 226, 238);
    COLORREF accent = RGB(37, 99, 235);
    COLORREF accentHover = RGB(29, 78, 216);
    COLORREF accentSoft = RGB(224, 236, 255);
    COLORREF navHover = RGB(226, 233, 245);
    COLORREF text = RGB(15, 23, 42);
    COLORREF muted = RGB(100, 116, 139);
    COLORREF badgeBg = RGB(232, 241, 255);
    COLORREF btnBg = RGB(248, 250, 252);
    COLORREF btnDown = RGB(226, 232, 240);
    COLORREF editBg = RGB(255, 255, 255);
};

UiPalette build_palette(int theme_mode) {
    UiPalette p{};
    p.dark = cedryu::win::resolve_dark_mode(theme_mode);
    if (p.dark) {
        p.bg = RGB(20, 24, 31);
        p.sidebar = RGB(25, 30, 40);
        p.card = RGB(31, 37, 49);
        p.border = RGB(52, 62, 80);
        p.accent = RGB(59, 130, 246);
        p.accentHover = RGB(96, 165, 250);
        p.accentSoft = RGB(37, 56, 88);
        p.navHover = RGB(38, 46, 61);
        p.text = RGB(241, 245, 249);
        p.muted = RGB(148, 163, 184);
        p.badgeBg = RGB(36, 54, 84);
        p.btnBg = RGB(42, 50, 66);
        p.btnDown = RGB(54, 64, 84);
        p.editBg = RGB(24, 29, 39);
    }
    return p;
}

void enable_per_monitor_dpi() {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (!u32) return;
    using FnSetDpiCtx = BOOL(WINAPI *)(DPI_AWARENESS_CONTEXT);
    auto fn = reinterpret_cast<FnSetDpiCtx>(GetProcAddress(u32, "SetProcessDpiAwarenessContext"));
    if (fn) {
        fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        return;
    }
    using FnSetDpiAware = BOOL(WINAPI *)();
    auto fnLegacy = reinterpret_cast<FnSetDpiAware>(GetProcAddress(u32, "SetProcessDPIAware"));
    if (fnLegacy) fnLegacy();
}

UINT get_dpi(HWND hwnd) {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32 && hwnd) {
        using FnGetDpi = UINT(WINAPI *)(HWND);
        auto fn = reinterpret_cast<FnGetDpi>(GetProcAddress(u32, "GetDpiForWindow"));
        if (fn) {
            UINT d = fn(hwnd);
            if (d >= 72 && d <= 480) return d;
        }
    }
    HDC hdc = GetDC(hwnd);
    UINT d = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX)) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);
    return d >= 72 ? d : 96;
}

void apply_dwm_attrs(HWND hwnd, bool dark) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    using FnSetAttr = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    auto setAttr = reinterpret_cast<FnSetAttr>(GetProcAddress(dwm, "DwmSetWindowAttribute"));
    if (setAttr) {
        BOOL val = dark ? TRUE : FALSE;
        setAttr(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &val, sizeof(val));
        setAttr(hwnd, 19 /* Win10 1809 fallback */, &val, sizeof(val));
        DWORD corner = 2; /* DWMWCP_ROUND */
        setAttr(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
    }
    FreeLibrary(dwm);
}

void set_window_theme_safe(HWND hwnd, const wchar_t *subApp, const wchar_t *subId) {
    if (!hwnd) return;
    static HMODULE hUx = LoadLibraryW(L"uxtheme.dll");
    if (!hUx) return;
    using FnSetTheme = HRESULT(WINAPI *)(HWND, LPCWSTR, LPCWSTR);
    static auto fn = reinterpret_cast<FnSetTheme>(GetProcAddress(hUx, "SetWindowTheme"));
    if (fn) fn(hwnd, subApp, subId);
}

struct GuideCard {
    const wchar_t *badge;
    const wchar_t *title;
    const wchar_t *desc;
};

static const GuideCard kGuideCards[4] = {
    {
        L"免按 Shift",
        L"中 / 英 / 日三語無縫混打",
        L"直接連打注音、英文單字或日文羅馬字（如 watashi），並自動拆解 vu.bug、d9api 與漏按一聲的連打詞。"
    },
    {
        L"小助理氣泡",
        L"一鍵語氣潤飾與剪貼簿工具（Ctrl + /）",
        L"點選候選列右上角機器人圖示，可展開「常用｜工具｜潤飾｜快捷詞｜符號」5 分頁，100% 離線潤飾文字或清網址追蹤碼。"
    },
    {
        L"遊戲保護",
        L"全螢幕遊戲自動切換英文、防吃 WASD",
        L"偵測全螢幕遊戲時自動切英；平時輕按 Shift 可快切中英，並在游標旁顯示圓角毛玻璃提示。"
    },
    {
        L"智慧學習",
        L"Tab 補全、錯字糾錯與語氣指紋",
        L"Tab 可補全英文單字與快捷詞，退格重打自動記憶偏好，本機匿名統計語氣指紋絕不存原文。"
    },
};

struct StyleStatsView {
    uint32_t total = 0;
    uint32_t tilde = 0;
    uint32_t exclaim = 0;
    uint32_t period = 0;
    uint32_t bare = 0;
    uint32_t pO = 0;
    uint32_t pLa = 0;
    uint32_t pNe = 0;
    uint32_t thanks = 0;
    uint32_t hardwork = 0;
    uint32_t panguSpaced = 0;
    uint32_t panguTight = 0;
};

std::wstring get_style_profile_path() {
    return cedryu::win::get_config_dir() + L"\\user_style.tsv";
}

StyleStatsView load_style_stats() {
    StyleStatsView st{};
    std::wstring path = get_style_profile_path();
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return st;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(hf, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 16384) {
        CloseHandle(hf);
        return st;
    }
    std::string raw(static_cast<size_t>(sz.QuadPart), '\0');
    DWORD got = 0;
    bool ok = ReadFile(hf, raw.data(), static_cast<DWORD>(raw.size()), &got, nullptr) != FALSE;
    CloseHandle(hf);
    if (!ok) return st;
    raw.resize(got);

    size_t pos = 0;
    while (pos < raw.size()) {
        size_t nl = raw.find('\n', pos);
        std::string line = cedryu::win::trim_ascii(
            raw.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
        pos = (nl == std::string::npos) ? raw.size() : nl + 1;
        size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        std::string k = cedryu::win::trim_ascii(line.substr(0, tab));
        uint32_t v = static_cast<uint32_t>(std::strtoul(line.substr(tab + 1).c_str(), nullptr, 10));
        if (k == "total_zh_sentences") st.total = v;
        else if (k == "ending_tilde") st.tilde = v;
        else if (k == "ending_exclaim") st.exclaim = v;
        else if (k == "ending_period") st.period = v;
        else if (k == "ending_bare") st.bare = v;
        else if (k == "particle_o") st.pO = v;
        else if (k == "particle_la") st.pLa = v;
        else if (k == "particle_ne") st.pNe = v;
        else if (k == "polite_thanks") st.thanks = v;
        else if (k == "polite_hardwork") st.hardwork = v;
        else if (k == "pangu_spaced") st.panguSpaced = v;
        else if (k == "pangu_tight") st.panguTight = v;
    }
    return st;
}

std::wstring summarize_style_stats(const StyleStatsView &st) {
    if (st.total < 5) {
        return L"目前累積學習 " + std::to_wstring(st.total) +
               L" 句（滿 5 句後「模仿我的語氣」將自動套用您的結尾與口癖習慣）。";
    }
    std::wstring endDesc = L"偏好「～」結尾";
    uint32_t bestEnd = st.tilde;
    if (st.exclaim > bestEnd) { bestEnd = st.exclaim; endDesc = L"偏好「！」結尾"; }
    if (st.period > bestEnd) { bestEnd = st.period; endDesc = L"偏好「。」結尾"; }
    if (st.bare > bestEnd) { endDesc = L"偏好無標點留白"; }

    std::wstring out = L"已學習 " + std::to_wstring(st.total) + L" 句 · " + endDesc;

    uint32_t bestP = 0;
    const wchar_t *pName = nullptr;
    if (st.pO > bestP) { bestP = st.pO; pName = L"喔"; }
    if (st.pLa > bestP) { bestP = st.pLa; pName = L"啦"; }
    if (st.pNe > bestP) { bestP = st.pNe; pName = L"呢"; }
    if (pName && bestP >= 2 && bestP * 4 >= st.total) {
        out += std::wstring(L" · 常用「") + pName + L"」";
    }
    if (st.hardwork > st.thanks && st.hardwork >= 2) {
        out += L" · 常說「辛苦了」";
    } else if (st.thanks >= 2) {
        out += L" · 常說「感謝」";
    }
    if (st.panguSpaced > st.panguTight) {
        out += L" · 中英留白";
    }
    return out;
}

class SettingsApp {
public:
    explicit SettingsApp(HINSTANCE hInst) : hInst_(hInst) {
        cfg_ = cedryu::win::load_win_config();
        palette_ = build_palette(cfg_.theme_mode);
    }

    ~SettingsApp() {
        free_gdi();
    }

    int run(int nCmdShow, bool startGuide = false) {
        active_tab_ = startGuide ? 2 : 0;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kSettingsWndClass;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return 1;
        }

        dpi_ = get_dpi(nullptr);
        int winW = S(820);
        int winH = S(640);
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        int x = work.left + (static_cast<int>(work.right - work.left) - winW) / 2;
        int y = work.top + (static_cast<int>(work.bottom - work.top) - winH) / 2;

        hwnd_ = CreateWindowExW(
            0, kSettingsWndClass, L"Cedryu Type 設定中心",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
            x, y, winW, winH, nullptr, nullptr, hInst_, this);
        if (!hwnd_) return 1;

        apply_dwm_attrs(hwnd_, palette_.dark);
        ShowWindow(hwnd_, nCmdShow);
        UpdateWindow(hwnd_);

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(hwnd_, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        return static_cast<int>(msg.wParam);
    }

private:
    static constexpr int kNavCount = 4;

    int S(int px) const {
        return MulDiv(px, static_cast<int>(dpi_), 96);
    }

    void free_gdi() {
        if (fontTitle_) { DeleteObject(fontTitle_); fontTitle_ = nullptr; }
        if (fontBrand_) { DeleteObject(fontBrand_); fontBrand_ = nullptr; }
        if (fontSection_) { DeleteObject(fontSection_); fontSection_ = nullptr; }
        if (fontBody_) { DeleteObject(fontBody_); fontBody_ = nullptr; }
        if (fontBadge_) { DeleteObject(fontBadge_); fontBadge_ = nullptr; }
        if (bgBrush_) { DeleteObject(bgBrush_); bgBrush_ = nullptr; }
        if (sidebarBrush_) { DeleteObject(sidebarBrush_); sidebarBrush_ = nullptr; }
        if (cardBrush_) { DeleteObject(cardBrush_); cardBrush_ = nullptr; }
        if (badgeBrush_) { DeleteObject(badgeBrush_); badgeBrush_ = nullptr; }
        if (editBrush_) { DeleteObject(editBrush_); editBrush_ = nullptr; }
        if (borderPen_) { DeleteObject(borderPen_); borderPen_ = nullptr; }
    }

    void rebuild_brushes() {
        if (bgBrush_) DeleteObject(bgBrush_);
        if (sidebarBrush_) DeleteObject(sidebarBrush_);
        if (cardBrush_) DeleteObject(cardBrush_);
        if (badgeBrush_) DeleteObject(badgeBrush_);
        if (editBrush_) DeleteObject(editBrush_);
        if (borderPen_) DeleteObject(borderPen_);
        bgBrush_ = CreateSolidBrush(palette_.bg);
        sidebarBrush_ = CreateSolidBrush(palette_.sidebar);
        cardBrush_ = CreateSolidBrush(palette_.card);
        badgeBrush_ = CreateSolidBrush(palette_.badgeBg);
        editBrush_ = CreateSolidBrush(palette_.editBg);
        borderPen_ = CreatePen(PS_SOLID, 1, palette_.border);
    }

    void build_fonts() {
        if (fontTitle_) DeleteObject(fontTitle_);
        if (fontBrand_) DeleteObject(fontBrand_);
        if (fontSection_) DeleteObject(fontSection_);
        if (fontBody_) DeleteObject(fontBody_);
        if (fontBadge_) DeleteObject(fontBadge_);

        auto mk = [&](int pt, int weight) -> HFONT {
            int h = -MulDiv(pt, static_cast<int>(dpi_), 96);
            return CreateFontW(h, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                               L"Microsoft JhengHei UI");
        };
        fontTitle_ = mk(15, FW_BOLD);
        fontBrand_ = mk(13, FW_BOLD);
        fontSection_ = mk(10, FW_SEMIBOLD);
        fontBody_ = mk(9, FW_NORMAL);
        fontBadge_ = mk(8, FW_SEMIBOLD);
        rebuild_brushes();
    }

    void destroy_child_controls() {
        std::vector<HWND> children;
        EnumChildWindows(hwnd_, [](HWND h, LPARAM lp) -> BOOL {
            reinterpret_cast<std::vector<HWND> *>(lp)->push_back(h);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&children));
        for (HWND h : children) DestroyWindow(h);

        cbOrientation_ = cbTheme_ = cbPageSize_ = chkToast_ = nullptr;
        cbShiftMode_ = chkGameFull_ = chkRememberMode_ = chkDefaultEng_ = nullptr;
        chkQuickPunct_ = chkSmartPunct_ = chkAutoComplete_ = chkTypo_ = nullptr;
        chkAutoEng_ = chkAutoSpace_ = chkSmartHelpers_ = cbLangMode_ = nullptr;
        lblStyleSummary_ = lblStylePrivacy_ = btnResetStyle_ = nullptr;
        edtSandbox_ = btnClearSandbox_ = nullptr;
        lblCurVer_ = chkAutoCheckUpdate_ = nullptr;
        btnCheckUpdate_ = btnDownloadInstall_ = btnOpenReleases_ = nullptr;
        progUpdate_ = lblUpdateDetail_ = edtReleaseNotes_ = lblAboutInfo_ = nullptr;
        lblStatus_ = nullptr;
    }

    HWND make_label(const wchar_t *txt, int x, int y, int w, int h, HFONT f, int id = 0) {
        HWND hw = CreateWindowExW(0, L"STATIC", txt, WS_CHILD | WS_VISIBLE,
                                  x, y, w, h, hwnd_,
                                  id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
                                  hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
        return hw;
    }

    HWND make_check(const wchar_t *txt, int id, int x, int y, int w, int h) {
        HWND hw = CreateWindowExW(0, L"BUTTON", txt,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                  x, y, w, h, hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                  hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        if (palette_.dark) {
            set_window_theme_safe(hw, L"", L"");
        }
        return hw;
    }

    HWND make_combo(int id, int x, int y, int w, std::initializer_list<const wchar_t *> items) {
        HWND hw = CreateWindowExW(0, L"COMBOBOX", L"",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                  x, y, w, S(180), hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                  hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        for (const wchar_t *it : items) {
            SendMessageW(hw, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(it));
        }
        return hw;
    }

    HWND make_button(const wchar_t *txt, int id, int x, int y, int w, int h) {
        HWND hw = CreateWindowExW(0, L"BUTTON", txt,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                  x, y, w, h, hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                  hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        return hw;
    }

    void snapshot_current_tab() {
        if (active_tab_ == 0 && cbOrientation_) {
            cfg_.vertical_candidate_list = (SendMessageW(cbOrientation_, CB_GETCURSEL, 0, 0) != 1);
            int th = static_cast<int>(SendMessageW(cbTheme_, CB_GETCURSEL, 0, 0));
            cfg_.theme_mode = std::clamp(th, 0, 2);
            int ps = static_cast<int>(SendMessageW(cbPageSize_, CB_GETCURSEL, 0, 0));
            cfg_.candidate_page_size = static_cast<uint32_t>(std::clamp(ps + 5, 5, 9));
            cfg_.show_mode_toast = (SendMessageW(chkToast_, BM_GETCHECK, 0, 0) == BST_CHECKED);

            int sm = static_cast<int>(SendMessageW(cbShiftMode_, CB_GETCURSEL, 0, 0));
            cfg_.shift_toggle_mode = std::clamp(sm, 0, 3);
            cfg_.game_fullscreen_english = (SendMessageW(chkGameFull_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            cfg_.remember_mode_across_apps = (SendMessageW(chkRememberMode_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            cfg_.default_english_mode = (SendMessageW(chkDefaultEng_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        } else if (active_tab_ == 1 && chkQuickPunct_) {
            if (cbLangMode_) {
                cfg_.enable_japanese = (SendMessageW(cbLangMode_, CB_GETCURSEL, 0, 0) != 1);
            }
            cfg_.enable_quick_punctuation = (SendMessageW(chkQuickPunct_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            cfg_.smart_punctuation = (SendMessageW(chkSmartPunct_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            cfg_.enable_autocomplete = (SendMessageW(chkAutoComplete_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            cfg_.enable_typo_correction = (SendMessageW(chkTypo_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            cfg_.auto_switch_english = (SendMessageW(chkAutoEng_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            cfg_.auto_space_zh_en = (SendMessageW(chkAutoSpace_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            cfg_.smart_helpers = (SendMessageW(chkSmartHelpers_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        } else if (active_tab_ == 3 && chkAutoCheckUpdate_) {
            cfg_.auto_check_updates = (SendMessageW(chkAutoCheckUpdate_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        }
    }

    void layout_controls() {
        snapshot_current_tab();

        if (edtSandbox_) {
            int len = GetWindowTextLengthW(edtSandbox_);
            sandboxText_.resize(static_cast<size_t>(std::max(0, len)));
            if (len > 0) GetWindowTextW(edtSandbox_, sandboxText_.data(), len + 1);
        }

        destroy_child_controls();
        build_fonts();

        RECT rc{};
        GetClientRect(hwnd_, &rc);
        int cw = static_cast<int>(rc.right - rc.left);
        int ch = static_cast<int>(rc.bottom - rc.top);

        sidebarW_ = S(196);
        int navPadX = S(14);
        int navY = S(96);
        int navH = S(38);
        int navGap = S(6);
        for (int i = 0; i < kNavCount; ++i) {
            navRects_[i] = RECT{ navPadX, navY + i * (navH + navGap),
                                 sidebarW_ - navPadX, navY + i * (navH + navGap) + navH };
        }

        // 左側底部快捷按鈕
        int sideBtnW = sidebarW_ - navPadX * 2;
        make_button(L"開啟設定資料夾", ID_BTN_OPEN_DIR, navPadX, ch - S(88), sideBtnW, S(30));
        make_button(L"恢復預設值", ID_BTN_RESET, navPadX, ch - S(50), sideBtnW, S(30));

        // 右側內容區域
        int pad = S(22);
        int contentL = sidebarW_ + pad;
        int contentR = cw - pad;
        int contentW = std::max(S(320), contentR - contentL);
        int bodyTop = S(78);
        int footerY = ch - S(62);
        int innerPad = S(18);
        int labelW = S(156);
        int comboX = contentL + innerPad + labelW;
        int comboW = contentW - innerPad * 2 - labelW;

        if (active_tab_ == 0) {
            // 卡片 1：外觀與候選字
            card1_ = RECT{ contentL, bodyTop, contentR, bodyTop + S(186) };
            int y = card1_.top + S(40);
            make_label(L"候選字排列方向", contentL + innerPad, y + S(4), labelW, S(22), fontBody_);
            cbOrientation_ = make_combo(ID_CB_ORIENTATION, comboX, y, comboW,
                                        { L"直式排列（推薦）", L"橫式排列" });
            y += S(34);
            make_label(L"視窗外觀主題", contentL + innerPad, y + S(4), labelW, S(22), fontBody_);
            cbTheme_ = make_combo(ID_CB_THEME, comboX, y, comboW,
                                  { L"跟隨 Windows 系統主題", L"淺色毛玻璃", L"深色毛玻璃" });
            y += S(34);
            make_label(L"每頁候選字數", contentL + innerPad, y + S(4), labelW, S(22), fontBody_);
            cbPageSize_ = make_combo(ID_CB_PAGESIZE, comboX, y, comboW,
                                     { L"5 個", L"6 個", L"7 個", L"8 個", L"9 個（預設）" });
            y += S(36);
            chkToast_ = make_check(L"切換中／英文模式時顯示圓角毛玻璃浮動提示", ID_CHK_TOAST,
                                   contentL + innerPad, y, contentW - innerPad * 2, S(22));

            // 卡片 2：中英切換與遊戲防吃鍵
            card2_ = RECT{ contentL, card1_.bottom + S(14), contentR, footerY - S(16) };
            y = card2_.top + S(40);
            make_label(L"Shift 輕按快切", contentL + innerPad, y + S(4), labelW, S(22), fontBody_);
            cbShiftMode_ = make_combo(ID_CB_SHIFT_MODE, comboX, y, comboW,
                                      { L"停用 Shift 切換", L"左右 Shift 皆可（推薦）",
                                        L"僅單按左 Shift", L"僅單按右 Shift" });
            y += S(38);
            chkGameFull_ = make_check(L"全螢幕遊戲自動切英文（防吃 WASD 方向鍵）", ID_CHK_GAME_FULLSCREEN,
                                      contentL + innerPad, y, contentW - innerPad * 2, S(24));
            y += S(30);
            chkRememberMode_ = make_check(L"跨視窗同步記住中／英文輸入狀態", ID_CHK_REMEMBER_MODE,
                                          contentL + innerPad, y, contentW - innerPad * 2, S(24));
            y += S(30);
            chkDefaultEng_ = make_check(L"新開啟的應用程式預設為英文模式", ID_CHK_DEFAULT_ENG,
                                        contentL + innerPad, y, contentW - innerPad * 2, S(24));

            SendMessageW(cbOrientation_, CB_SETCURSEL, cfg_.vertical_candidate_list ? 0 : 1, 0);
            SendMessageW(cbTheme_, CB_SETCURSEL, std::clamp(cfg_.theme_mode, 0, 2), 0);
            SendMessageW(cbPageSize_, CB_SETCURSEL,
                         std::clamp(static_cast<int>(cfg_.candidate_page_size) - 5, 0, 4), 0);
            SendMessageW(chkToast_, BM_SETCHECK, cfg_.show_mode_toast ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(cbShiftMode_, CB_SETCURSEL, std::clamp(cfg_.shift_toggle_mode, 0, 3), 0);
            SendMessageW(chkGameFull_, BM_SETCHECK, cfg_.game_fullscreen_english ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(chkRememberMode_, BM_SETCHECK, cfg_.remember_mode_across_apps ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(chkDefaultEng_, BM_SETCHECK, cfg_.default_english_mode ? BST_CHECKED : BST_UNCHECKED, 0);
        } else if (active_tab_ == 1) {
            // 卡片 1：智慧輸入與語言模式
            card1_ = RECT{ contentL, bodyTop, contentR, bodyTop + S(218) };
            int y = card1_.top + S(40);
            int halfW = (contentW - innerPad * 2 - S(14)) / 2;
            make_label(L"語言模式", contentL + innerPad, y + S(4), labelW, S(22), fontBody_);
            cbLangMode_ = make_combo(ID_CB_LANG_MODE, comboX, y, comboW,
                                     { L"三語（中／英／日）", L"雙語（中／英）" });
            y += S(34);
            chkAutoEng_ = make_check(L"免按 Shift 自動切換語言", ID_CHK_AUTO_ENG,
                                     contentL + innerPad, y, halfW, S(24));
            chkAutoComplete_ = make_check(L"Tab 英文自動補全與快捷詞", ID_CHK_AUTOCOMPLETE,
                                          contentL + innerPad + halfW + S(14), y, halfW, S(24));
            y += S(34);
            chkTypo_ = make_check(L"英文拼字鄰近按鍵糾錯", ID_CHK_TYPO,
                                  contentL + innerPad, y, halfW, S(24));
            chkSmartPunct_ = make_check(L"中文語境自動全形標點", ID_CHK_SMART_PUNCT,
                                        contentL + innerPad + halfW + S(14), y, halfW, S(24));
            y += S(34);
            chkQuickPunct_ = make_check(L"Ctrl + 符號快速全形標點", ID_CHK_QUICK_PUNCT,
                                        contentL + innerPad, y, halfW, S(24));
            chkSmartHelpers_ = make_check(L"智慧日期時間與 = 算式計算", ID_CHK_SMART_HELPERS,
                                          contentL + innerPad + halfW + S(14), y, halfW, S(24));
            y += S(34);
            chkAutoSpace_ = make_check(L"中英混排自動補空白（盤古之白）", ID_CHK_AUTO_SPACE,
                                       contentL + innerPad, y, contentW - innerPad * 2, S(24));

            SendMessageW(chkAutoEng_, BM_SETCHECK, cfg_.auto_switch_english ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(chkAutoComplete_, BM_SETCHECK, cfg_.enable_autocomplete ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(chkTypo_, BM_SETCHECK, cfg_.enable_typo_correction ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(chkSmartPunct_, BM_SETCHECK, cfg_.smart_punctuation ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(chkQuickPunct_, BM_SETCHECK, cfg_.enable_quick_punctuation ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(chkSmartHelpers_, BM_SETCHECK, cfg_.smart_helpers ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(cbLangMode_, CB_SETCURSEL, cfg_.enable_japanese ? 0 : 1, 0);
            SendMessageW(chkAutoSpace_, BM_SETCHECK, cfg_.auto_space_zh_en ? BST_CHECKED : BST_UNCHECKED, 0);

            // 卡片 2：個人語氣指紋（小助理「潤飾」分頁使用）
            card2_ = RECT{ contentL, card1_.bottom + S(14), contentR, footerY - S(16) };
            StyleStatsView st = load_style_stats();
            std::wstring summary = summarize_style_stats(st);
            int sy = card2_.top + S(42);
            lblStyleSummary_ = make_label(summary.c_str(), contentL + innerPad, sy,
                                          contentW - innerPad * 2, S(44), fontSection_, ID_LBL_STYLE_SUMMARY);
            sy += S(50);
            lblStylePrivacy_ = make_label(
                L"使用方式：先複製一段文字 → 按 Ctrl + /（或點候選列小機器人）→ 切換「潤飾」分頁選擇風格。\n"
                L"隱私保證：本機僅記錄標點與語氣詞次數於 user_style.tsv，絕不保存您的原文，亦不上傳雲端。",
                contentL + innerPad, sy, contentW - innerPad * 2, S(46), fontBody_, ID_LBL_STYLE_PRIVACY);
            btnResetStyle_ = make_button(L"重置個人語氣學習", ID_BTN_RESET_STYLE,
                                         contentL + innerPad, card2_.bottom - S(42), S(142), S(28));
        } else if (active_tab_ == 2) {
            // 教學與試打分頁
            int cardH = S(68);
            int gap = S(8);
            int y = bodyTop;
            for (int i = 0; i < 4; ++i) {
                guideRects_[i] = RECT{ contentL, y, contentR, y + cardH };
                y += cardH + gap;
            }
            sandboxCard_ = RECT{ contentL, y, contentR, footerY - S(16) };
            int editTop = sandboxCard_.top + S(36);
            int editH = std::max(S(64), static_cast<int>(sandboxCard_.bottom) - editTop - S(42));
            edtSandbox_ = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", sandboxText_.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
                contentL + innerPad, editTop, contentW - innerPad * 2, editH, hwnd_,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_EDT_SANDBOX)), hInst_, nullptr);
            SendMessageW(edtSandbox_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
            btnClearSandbox_ = make_button(L"清空試打區", ID_BTN_CLEAR_SANDBOX,
                                           contentR - innerPad - S(104),
                                           sandboxCard_.bottom - S(34), S(104), S(26));
        } else {
            // 更新與關於分頁
            updateCard_ = RECT{ contentL, bodyTop, contentR, bodyTop + S(202) };
            int innerW = contentW - innerPad * 2;
            int y = updateCard_.top + S(40);
            lblCurVer_ = make_label(L"", contentL + innerPad, y, innerW, S(22), fontSection_, ID_LBL_CUR_VER);
            y += S(28);
            chkAutoCheckUpdate_ = make_check(
                L"開啟設定視窗時自動檢查更新（每 24 小時最多一次，純 HTTPS、零遙測）",
                ID_CHK_AUTO_CHECK_UPDATE, contentL + innerPad, y, innerW, S(24));
            SendMessageW(chkAutoCheckUpdate_, BM_SETCHECK,
                         cfg_.auto_check_updates ? BST_CHECKED : BST_UNCHECKED, 0);
            y += S(34);
            btnCheckUpdate_ = make_button(L"立即檢查更新", ID_BTN_CHECK_UPDATE,
                                          contentL + innerPad, y, S(122), S(30));
            btnDownloadInstall_ = make_button(L"下載並安裝更新", ID_BTN_DOWNLOAD_INSTALL,
                                              contentL + innerPad + S(130), y, S(138), S(30));
            btnOpenReleases_ = make_button(L"前往 Release 頁面", ID_BTN_OPEN_RELEASES,
                                           contentL + innerPad + S(276), y, S(136), S(30));
            y += S(40);
            progUpdate_ = CreateWindowExW(
                0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                contentL + innerPad, y, innerW, S(14), hwnd_,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_PROG_UPDATE)), hInst_, nullptr);
            SendMessageW(progUpdate_, PBM_SETRANGE32, 0, 100);
            y += S(22);
            lblUpdateDetail_ = make_label(L"", contentL + innerPad, y, innerW, S(22), fontBody_, ID_LBL_UPDATE_DETAIL);

            notesCard_ = RECT{ contentL, updateCard_.bottom + S(14), contentR, footerY - S(16) };
            int notesTop = notesCard_.top + S(36);
            int notesH = std::max(S(76), static_cast<int>(notesCard_.bottom) - notesTop - S(38));
            edtReleaseNotes_ = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
                contentL + innerPad, notesTop, innerW, notesH, hwnd_,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_EDT_RELEASE_NOTES)), hInst_, nullptr);
            SendMessageW(edtReleaseNotes_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
            lblAboutInfo_ = make_label(
                L"GPL-3.0 開源 · 純 Rust 核心 + 原生 Win32 TSF · Winget：winget upgrade Cedryu.CedryuType",
                contentL + innerPad, notesCard_.bottom - S(28), innerW, S(20), fontBody_, ID_LBL_ABOUT_INFO);
            refresh_update_ui();
        }

        // 右側底部操作列（狀態文字 + 套用 + 儲存並關閉）
        int btnApplyW = S(82);
        int btnSaveW = S(106);
        int btnH = S(32);
        int btnY = footerY + S(12);
        int statusW = std::max(S(120), contentW - btnApplyW - btnSaveW - S(22));
        lblStatus_ = make_label(
            statusText_.empty() ? L"儲存後將即時套用至所有已開啟視窗。" : statusText_.c_str(),
            contentL, btnY + S(6), statusW, S(22), fontBody_, ID_LBL_STATUS);
        make_button(L"套用", ID_BTN_APPLY, contentR - btnSaveW - S(10) - btnApplyW, btnY, btnApplyW, btnH);
        make_button(L"儲存並關閉", ID_BTN_SAVE_CLOSE, contentR - btnSaveW, btnY, btnSaveW, btnH);

        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void set_status(const wchar_t *msg) {
        statusText_ = msg;
        if (lblStatus_) SetWindowTextW(lblStatus_, msg);
    }

    bool save_and_notify() {
        snapshot_current_tab();
        if (!cedryu::win::save_win_config(cfg_)) {
            set_status(L"儲存失敗：無法寫入 %APPDATA%\\CedryuType\\config.ini");
            return false;
        }
        shared_.bump_config_gen();
        bool prevDark = palette_.dark;
        palette_ = build_palette(cfg_.theme_mode);
        apply_dwm_attrs(hwnd_, palette_.dark);
        if (prevDark != palette_.dark) {
            layout_controls();
        } else {
            rebuild_brushes();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        set_status(L"已儲存設定並即時同步至所有輸入視窗。");
        return true;
    }

    static std::wstring format_bytes(uint64_t bytes) {
        char buf[64]{};
        if (bytes >= 1024ULL * 1024ULL) {
            std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
        } else if (bytes >= 1024ULL) {
            std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
        } else {
            std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
        }
        return cedryu::updater::utf8_to_wide(buf);
    }

    void persist_update_prefs(bool setAutoCheck, bool autoCheckVal,
                              bool setLastCheck, int64_t lastCheckVal) {
        cedryu::win::WinConfig disk = cedryu::win::load_win_config();
        if (setAutoCheck) {
            disk.auto_check_updates = autoCheckVal;
            cfg_.auto_check_updates = autoCheckVal;
        }
        if (setLastCheck) {
            disk.last_update_check_unix = lastCheckVal;
            cfg_.last_update_check_unix = lastCheckVal;
        }
        cedryu::win::save_win_config(disk);
    }

    void refresh_update_ui() {
        if (active_tab_ != 3 || !lblCurVer_) return;

        std::wstring curStr = cedryu::updater::format_version(cedryu::updater::current_version());
        std::wstring stateStr;
        std::wstring detailStr;
        std::wstring notesStr;
        bool canDownload = false;
        bool canInstallReady = (!downloadedExePath_.empty() &&
                                GetFileAttributesW(downloadedExePath_.c_str()) != INVALID_FILE_ATTRIBUTES);

        if (updater_.is_downloading()) {
            uint64_t done = 0, total = 0;
            updater_.get_progress(done, total);
            stateStr = L"正在下載 " + cedryu::updater::format_version(latestCheck_.latest_ver);
            if (total > 0) {
                int pct = static_cast<int>(std::min<uint64_t>(100ULL, (done * 100ULL) / total));
                SendMessageW(progUpdate_, PBM_SETPOS, static_cast<WPARAM>(pct), 0);
                detailStr = L"下載進度：" + format_bytes(done) + L" / " + format_bytes(total) +
                            L"（" + std::to_wstring(pct) + L"%）";
            } else {
                SendMessageW(progUpdate_, PBM_SETPOS, 50, 0);
                detailStr = L"已下載：" + format_bytes(done) + L"...";
            }
            notesStr = latestCheck_.notes.empty()
                           ? L"正在下載並準備進行 SHA-256 完整性驗證..."
                           : latestCheck_.notes;
        } else if (updater_.is_checking()) {
            stateStr = L"檢查中...";
            detailStr = L"正在連線 api.github.com 查詢最新正式版本...";
            SendMessageW(progUpdate_, PBM_SETPOS, 0, 0);
            notesStr = L"正在查詢 GitHub Releases，請稍候...";
        } else if (canInstallReady) {
            stateStr = L"準備安裝 " + cedryu::updater::format_version(latestCheck_.latest_ver);
            std::wstring shortSha = cedryu::updater::utf8_to_wide(downloadedSha256_.substr(0, 16));
            detailStr = L"SHA-256 驗證通過（" + shortSha + L"...），點擊「立即安裝更新」開始升級。";
            SendMessageW(progUpdate_, PBM_SETPOS, 100, 0);
            notesStr = latestCheck_.notes.empty()
                           ? L"已通過雜湊驗證，點擊上方按鈕即可啟動安裝程式。"
                           : latestCheck_.notes;
        } else if (latestCheck_.ok) {
            SendMessageW(progUpdate_, PBM_SETPOS, 0, 0);
            if (latestCheck_.update_available) {
                std::wstring latStr = cedryu::updater::format_version(latestCheck_.latest_ver);
                stateStr = L"發現新版本 " + latStr;
                canDownload = !latestCheck_.installer_url.empty();
                detailStr = canDownload
                                ? L"點擊「下載並安裝更新」後會自動驗證 SHA-256 再啟動安裝程式。"
                                : L"此版本未附上 Windows 安裝檔，請改由 Release 頁面查看。";
                notesStr = latestCheck_.notes.empty()
                               ? (L"新版本 " + latStr + L" 已發布，完整說明請見 Release 頁面。")
                               : latestCheck_.notes;
            } else {
                stateStr = L"已是最新版本";
                detailStr = L"更新來源僅限 GitHub Releases（HTTPS + BCrypt SHA-256 強制驗證）。";
                notesStr = L"目前安裝的 " + curStr + L" 已是最新正式版本。\r\n\r\n"
                           L"安全性說明：\r\n"
                           L"• 僅本設定視窗會連線至 GitHub API，cedryu_tsf.dll 永遠不會聯網。\r\n"
                           L"• 亦可由套件管理員升級：winget upgrade Cedryu.CedryuType";
            }
        } else {
            SendMessageW(progUpdate_, PBM_SETPOS, 0, 0);
            if (!lastUpdateError_.empty()) {
                stateStr = L"上次操作未完成";
                detailStr = lastUpdateError_;
            } else {
                stateStr = L"尚未檢查";
                detailStr = L"僅本設定程式會連線檢查更新；cedryu_tsf.dll 永遠保持 100% 離線。";
            }
            notesStr = L"點選「立即檢查更新」查詢最新 GitHub Release。\r\n\r\n"
                       L"安全性說明：\r\n"
                       L"• 僅連線至 api.github.com / github.com / *.githubusercontent.com（強制 HTTPS）。\r\n"
                       L"• 下載後強制使用 Windows BCrypt 驗證 SHA-256，通過才會啟動安裝檔。\r\n"
                       L"• 亦可透過 Winget 升級：winget upgrade Cedryu.CedryuType";
        }

        SetWindowTextW(lblCurVer_, (L"目前版本：" + curStr + L" ｜ 狀態：" + stateStr).c_str());
        SetWindowTextW(lblUpdateDetail_, detailStr.c_str());
        SetWindowTextW(edtReleaseNotes_, notesStr.c_str());

        if (updater_.is_downloading()) {
            EnableWindow(btnCheckUpdate_, FALSE);
            SetWindowTextW(btnCheckUpdate_, L"立即檢查更新");
            EnableWindow(btnDownloadInstall_, TRUE);
            SetWindowTextW(btnDownloadInstall_, L"取消下載");
        } else if (updater_.is_checking()) {
            EnableWindow(btnCheckUpdate_, FALSE);
            SetWindowTextW(btnCheckUpdate_, L"檢查中...");
            EnableWindow(btnDownloadInstall_, FALSE);
            SetWindowTextW(btnDownloadInstall_, L"下載並安裝更新");
        } else {
            EnableWindow(btnCheckUpdate_, TRUE);
            SetWindowTextW(btnCheckUpdate_, L"立即檢查更新");
            if (canInstallReady) {
                EnableWindow(btnDownloadInstall_, TRUE);
                SetWindowTextW(btnDownloadInstall_, L"立即安裝更新");
            } else {
                EnableWindow(btnDownloadInstall_, canDownload ? TRUE : FALSE);
                SetWindowTextW(btnDownloadInstall_, L"下載並安裝更新");
            }
        }
        InvalidateRect(btnCheckUpdate_, nullptr, FALSE);
        InvalidateRect(btnDownloadInstall_, nullptr, FALSE);
    }

    void launch_verified_installer() {
        if (downloadedExePath_.empty() ||
            GetFileAttributesW(downloadedExePath_.c_str()) == INVALID_FILE_ATTRIBUTES) {
            downloadedExePath_.clear();
            downloadedSha256_.clear();
            lastUpdateError_ = L"找不到已下載的安裝檔，請重新下載。";
            set_status(lastUpdateError_.c_str());
            refresh_update_ui();
            return;
        }
        std::wstring err;
        if (cedryu::updater::launch_installer_elevated(downloadedExePath_, err)) {
            DestroyWindow(hwnd_);
        } else {
            lastUpdateError_ = err;
            set_status(err.c_str());
            refresh_update_ui();
        }
    }

    void on_update_check_done() {
        cedryu::updater::UpdateCheckResult res = updater_.take_check_result();
        if (res.ok) {
            lastUpdateError_.clear();
            latestCheck_ = res;
            downloadedExePath_.clear();
            downloadedSha256_.clear();
            persist_update_prefs(false, false, true, cedryu::updater::current_unix_seconds());
            if (res.update_available) {
                std::wstring msg = L"發現新版本 " + cedryu::updater::format_version(res.latest_ver) +
                                   L"，可至左側「更新與關於」下載安裝。";
                set_status(msg.c_str());
            } else if (!res.silent) {
                std::wstring msg = L"目前已是最新版本（" +
                                   cedryu::updater::format_version(cedryu::updater::current_version()) + L"）。";
                set_status(msg.c_str());
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (!res.silent) {
            lastUpdateError_ = res.error.empty() ? L"檢查更新失敗。" : res.error;
            set_status((L"檢查更新失敗：" + lastUpdateError_).c_str());
        }
        refresh_update_ui();
    }

    void on_update_dl_progress() {
        if (active_tab_ != 3 || !progUpdate_) return;
        uint64_t done = 0, total = 0;
        updater_.get_progress(done, total);
        if (total > 0) {
            int pct = static_cast<int>(std::min<uint64_t>(100ULL, (done * 100ULL) / total));
            SendMessageW(progUpdate_, PBM_SETPOS, static_cast<WPARAM>(pct), 0);
            std::wstring txt = L"下載進度：" + format_bytes(done) + L" / " + format_bytes(total) +
                               L"（" + std::to_wstring(pct) + L"%）";
            SetWindowTextW(lblUpdateDetail_, txt.c_str());
        } else {
            SendMessageW(progUpdate_, PBM_SETPOS, 50, 0);
            std::wstring txt = L"已下載：" + format_bytes(done) + L"...";
            SetWindowTextW(lblUpdateDetail_, txt.c_str());
        }
    }

    void on_update_dl_done() {
        cedryu::updater::UpdateDownloadResult res = updater_.take_download_result();
        if (res.ok) {
            lastUpdateError_.clear();
            downloadedExePath_ = res.file_path;
            downloadedSha256_ = res.sha256_hex;
            set_status(L"更新檔下載並通過 SHA-256 驗證！");
            refresh_update_ui();
            std::wstring prompt = L"Cedryu Type " +
                                  cedryu::updater::format_version(latestCheck_.latest_ver) +
                                  L" 已下載完成並通過 SHA-256 雜湊驗證。\n\n"
                                  L"是否立即關閉設定視窗並以系統管理員權限啟動安裝程式？\n"
                                  L"（安裝不會強制關閉其他程式，替換被佔用的 DLL 將於重開程式或登出後生效）";
            int ans = MessageBoxW(hwnd_, prompt.c_str(), L"Cedryu Type 更新準備就緒",
                                  MB_YESNO | MB_ICONINFORMATION | MB_SETFOREGROUND);
            if (ans == IDYES) {
                launch_verified_installer();
            }
        } else {
            lastUpdateError_ = res.cancelled ? L"已取消下載。"
                                             : (res.error.empty() ? L"下載失敗。" : res.error);
            set_status(lastUpdateError_.c_str());
            refresh_update_ui();
        }
    }

    void draw_card(HDC hdc, const RECT &r, const wchar_t *title) {
        HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, borderPen_));
        HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, cardBrush_));
        RoundRect(hdc, r.left, r.top, r.right, r.bottom, S(12), S(12));
        SelectObject(hdc, oldBrush);
        SelectObject(hdc, oldPen);

        if (title && title[0] != L'\0') {
            HFONT oldF = static_cast<HFONT>(SelectObject(hdc, fontSection_));
            SetTextColor(hdc, palette_.text);
            RECT tRc{ r.left + S(18), r.top + S(10), r.right - S(16), r.top + S(32) };
            DrawTextW(hdc, title, -1, &tRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(hdc, oldF);
        }
    }

    void draw_owner_button(const DRAWITEMSTRUCT *dis) {
        if (!dis) return;
        HDC hdc = dis->hDC;
        RECT rc = dis->rcItem;
        int id = static_cast<int>(dis->CtlID);
        bool primary = (id == ID_BTN_SAVE_CLOSE ||
                        (id == ID_BTN_DOWNLOAD_INSTALL && !(dis->itemState & ODS_DISABLED)));
        bool disabled = (dis->itemState & ODS_DISABLED) != 0;
        bool pressed = (dis->itemState & ODS_SELECTED) != 0;
        bool focused = (dis->itemState & ODS_FOCUS) != 0;

        // 先鋪母背景色避免圓角外緣殘影
        bool inSidebar = (id == ID_BTN_OPEN_DIR || id == ID_BTN_RESET);
        bool inFooter = (id == ID_BTN_APPLY || id == ID_BTN_SAVE_CLOSE);
        FillRect(hdc, &rc, inSidebar ? sidebarBrush_ : (inFooter ? bgBrush_ : cardBrush_));

        COLORREF fillCol = palette_.btnBg;
        COLORREF borderCol = palette_.border;
        COLORREF textCol = palette_.text;
        if (disabled) {
            fillCol = palette_.dark ? RGB(36, 42, 54) : RGB(238, 242, 248);
            borderCol = palette_.border;
            textCol = palette_.muted;
        } else if (primary) {
            fillCol = pressed ? palette_.accentHover : palette_.accent;
            borderCol = fillCol;
            textCol = RGB(255, 255, 255);
        } else if (pressed) {
            fillCol = palette_.btnDown;
        } else if (focused) {
            borderCol = palette_.accent;
        }

        HPEN pen = CreatePen(PS_SOLID, 1, borderCol);
        HBRUSH br = CreateSolidBrush(fillCol);
        HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
        HBRUSH oldBr = static_cast<HBRUSH>(SelectObject(hdc, br));
        RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, S(8), S(8));
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPen);
        DeleteObject(br);
        DeleteObject(pen);

        wchar_t text[128]{};
        GetWindowTextW(dis->hwndItem, text, static_cast<int>(std::size(text)));
        SetBkMode(hdc, TRANSPARENT);
        HFONT oldF = static_cast<HFONT>(SelectObject(hdc, primary ? fontSection_ : fontBody_));
        SetTextColor(hdc, textCol);
        DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(hdc, oldF);
    }

    int hit_test_nav(POINT pt) const {
        for (int i = 0; i < kNavCount; ++i) {
            if (PtInRect(&navRects_[i], pt)) return i;
        }
        return -1;
    }

    void on_paint(HWND hwnd) {
        PAINTSTRUCT ps{};
        HDC screenDc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int cw = static_cast<int>(rc.right - rc.left);
        int ch = static_cast<int>(rc.bottom - rc.top);
        if (cw <= 0 || ch <= 0) {
            EndPaint(hwnd, &ps);
            return;
        }

        HDC hdc = CreateCompatibleDC(screenDc);
        HBITMAP bmp = CreateCompatibleBitmap(screenDc, cw, ch);
        HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(hdc, bmp));

        // 1) 主畫布底色＋左側導覽列背景＋1px 垂直分隔線
        FillRect(hdc, &rc, bgBrush_);
        RECT sideRc{ 0, 0, sidebarW_, ch };
        FillRect(hdc, &sideRc, sidebarBrush_);
        HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, borderPen_));
        MoveToEx(hdc, sidebarW_ - 1, 0, nullptr);
        LineTo(hdc, sidebarW_ - 1, ch);
        SelectObject(hdc, oldPen);

        SetBkMode(hdc, TRANSPARENT);
        HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, fontBrand_));

        // 2) 左側品牌標頭＋版本膠囊
        SetTextColor(hdc, palette_.text);
        RECT brandRc{ S(18), S(18), sidebarW_ - S(14), S(42) };
        DrawTextW(hdc, L"Cedryu Type", -1, &brandRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        std::wstring verStr = cedryu::updater::format_version(cedryu::updater::current_version());
        RECT verBadge{ S(18), S(46), S(74), S(66) };
        HPEN pOld = static_cast<HPEN>(SelectObject(hdc, borderPen_));
        HBRUSH bOld = static_cast<HBRUSH>(SelectObject(hdc, badgeBrush_));
        RoundRect(hdc, verBadge.left, verBadge.top, verBadge.right, verBadge.bottom, S(6), S(6));
        SelectObject(hdc, bOld);
        SelectObject(hdc, pOld);
        SelectObject(hdc, fontBadge_);
        SetTextColor(hdc, palette_.accent);
        DrawTextW(hdc, verStr.c_str(), -1, &verBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdc, fontBody_);
        SetTextColor(hdc, palette_.muted);
        RECT subBrandRc{ S(80), S(46), sidebarW_ - S(10), S(66) };
        DrawTextW(hdc, L"離線三語輸入", -1, &subBrandRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        // 3) 左側 4 項導覽膠囊
        static const wchar_t *kNavLabels[kNavCount] = {
            L"一般與外觀",
            L"智慧與語氣",
            L"教學與試打",
            L"更新與關於",
        };
        for (int i = 0; i < kNavCount; ++i) {
            const RECT &nr = navRects_[i];
            bool active = (i == active_tab_);
            bool hov = (i == hover_nav_);
            if (active || hov) {
                HBRUSH nb = CreateSolidBrush(active ? palette_.accentSoft : palette_.navHover);
                HPEN np = CreatePen(PS_SOLID, 1, active ? palette_.accentSoft : palette_.navHover);
                HBRUSH ob = static_cast<HBRUSH>(SelectObject(hdc, nb));
                HPEN op = static_cast<HPEN>(SelectObject(hdc, np));
                RoundRect(hdc, nr.left, nr.top, nr.right, nr.bottom, S(8), S(8));
                SelectObject(hdc, op);
                SelectObject(hdc, ob);
                DeleteObject(nb);
                DeleteObject(np);
            }
            if (active) {
                HBRUSH ab = CreateSolidBrush(palette_.accent);
                HPEN ap = CreatePen(PS_SOLID, 1, palette_.accent);
                HBRUSH ob = static_cast<HBRUSH>(SelectObject(hdc, ab));
                HPEN op = static_cast<HPEN>(SelectObject(hdc, ap));
                RoundRect(hdc, nr.left + S(4), nr.top + S(9), nr.left + S(8), nr.bottom - S(9), S(4), S(4));
                SelectObject(hdc, op);
                SelectObject(hdc, ob);
                DeleteObject(ab);
                DeleteObject(ap);
            }
            SelectObject(hdc, active ? fontSection_ : fontBody_);
            SetTextColor(hdc, active ? palette_.accent : palette_.text);
            RECT tRc{ nr.left + S(18), nr.top, nr.right - S(22), nr.bottom };
            DrawTextW(hdc, kNavLabels[i], -1, &tRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            // 若偵測到新版，於「更新與關於」右側畫提示藍點
            if (i == 3 && latestCheck_.ok && latestCheck_.update_available) {
                int dotS = S(8);
                int cx = nr.right - S(14);
                int cy = (nr.top + nr.bottom) / 2;
                HBRUSH db = CreateSolidBrush(palette_.accent);
                HPEN dp = CreatePen(PS_SOLID, 1, palette_.accent);
                HBRUSH ob = static_cast<HBRUSH>(SelectObject(hdc, db));
                HPEN op = static_cast<HPEN>(SelectObject(hdc, dp));
                Ellipse(hdc, cx - dotS / 2, cy - dotS / 2, cx + dotS / 2, cy + dotS / 2);
                SelectObject(hdc, op);
                SelectObject(hdc, ob);
                DeleteObject(db);
                DeleteObject(dp);
            }
        }

        // 4) 右側頁面主標＋副標
        static const wchar_t *kPageTitles[kNavCount] = {
            L"一般與外觀設定",
            L"智慧輸入與個人語氣",
            L"使用教學與互動試打",
            L"軟體更新與關於",
        };
        static const wchar_t *kPageSubs[kNavCount] = {
            L"調整候選字外觀、深淺色主題、Shift 快切與全螢幕遊戲保護",
            L"管理三語判斷輔助、標點工具與本機匿名語氣指紋",
            L"快速認識核心手勢並於下方練習區直接試打體驗",
            L"透過純 HTTPS 與 BCrypt SHA-256 驗證安全升級最新版本",
        };
        int contentL = sidebarW_ + S(22);
        SelectObject(hdc, fontTitle_);
        SetTextColor(hdc, palette_.text);
        RECT pTitleRc{ contentL, S(14), cw - S(20), S(42) };
        DrawTextW(hdc, kPageTitles[active_tab_], -1, &pTitleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdc, fontBody_);
        SetTextColor(hdc, palette_.muted);
        RECT pSubRc{ contentL, S(42), cw - S(20), S(64) };
        DrawTextW(hdc, kPageSubs[active_tab_], -1, &pSubRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        // 5) 繪製目前分頁卡片
        if (active_tab_ == 0) {
            draw_card(hdc, card1_, L"外觀與候選字介面");
            draw_card(hdc, card2_, L"中英切換與遊戲防吃鍵（WASD 保護）");
        } else if (active_tab_ == 1) {
            draw_card(hdc, card1_, L"智慧輸入與標點輔助");
            draw_card(hdc, card2_, L"個人語氣指紋（小助理「潤飾」分頁）");
        } else if (active_tab_ == 2) {
            for (int i = 0; i < 4; ++i) {
                const RECT &r = guideRects_[i];
                const GuideCard &g = kGuideCards[i];
                draw_card(hdc, r, nullptr);

                RECT badgeRc{ r.left + S(14), r.top + S(12), r.left + S(92), r.top + S(32) };
                HPEN op = static_cast<HPEN>(SelectObject(hdc, borderPen_));
                HBRUSH ob = static_cast<HBRUSH>(SelectObject(hdc, badgeBrush_));
                RoundRect(hdc, badgeRc.left, badgeRc.top, badgeRc.right, badgeRc.bottom, S(6), S(6));
                SelectObject(hdc, ob);
                SelectObject(hdc, op);

                SelectObject(hdc, fontBadge_);
                SetTextColor(hdc, palette_.accent);
                DrawTextW(hdc, g.badge, -1, &badgeRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                SelectObject(hdc, fontSection_);
                SetTextColor(hdc, palette_.text);
                RECT grTitle{ r.left + S(102), r.top + S(10), r.right - S(14), r.top + S(32) };
                DrawTextW(hdc, g.title, -1, &grTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

                SelectObject(hdc, fontBody_);
                SetTextColor(hdc, palette_.muted);
                RECT grDesc{ r.left + S(14), r.top + S(34), r.right - S(14), r.top + S(64) };
                DrawTextW(hdc, g.desc, -1, &grDesc, DT_LEFT | DT_TOP | DT_WORDBREAK);
            }
            draw_card(hdc, sandboxCard_, L"立即試打練習區（點此切換為 Cedryu Type 實際測試）");
        } else {
            draw_card(hdc, updateCard_, L"軟體版本與自動更新");
            draw_card(hdc, notesCard_, L"版本更新說明與關於");
        }

        // 右側底部操作列上方分隔線
        int footerLineY = ch - S(62);
        HPEN fPen = static_cast<HPEN>(SelectObject(hdc, borderPen_));
        MoveToEx(hdc, sidebarW_, footerLineY, nullptr);
        LineTo(hdc, cw, footerLineY);
        SelectObject(hdc, fPen);

        SelectObject(hdc, oldFont);
        BitBlt(screenDc, 0, 0, cw, ch, hdc, 0, 0, SRCCOPY);
        SelectObject(hdc, oldBmp);
        DeleteObject(bmp);
        DeleteDC(hdc);
        EndPaint(hwnd, &ps);
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        auto *self = reinterpret_cast<SettingsApp *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
            case WM_CREATE: {
                self->hwnd_ = hwnd;
                self->dpi_ = get_dpi(hwnd);
                self->updater_.attach_window(hwnd, kMsgUpdateCheckDone, kMsgUpdateDlProgress, kMsgUpdateDlDone);
                self->layout_controls();
                if (self->active_tab_ == 2 && self->edtSandbox_) SetFocus(self->edtSandbox_);
                int64_t nowSec = cedryu::updater::current_unix_seconds();
                if (self->cfg_.auto_check_updates &&
                    (self->cfg_.last_update_check_unix <= 0 ||
                     nowSec < self->cfg_.last_update_check_unix ||
                     (nowSec - self->cfg_.last_update_check_unix) >= 86400)) {
                    self->updater_.start_check(true);
                }
                return 0;
            }
            case kMsgOpenGuide:
                self->active_tab_ = 2;
                self->layout_controls();
                if (self->edtSandbox_) SetFocus(self->edtSandbox_);
                return 0;
            case kMsgUpdateCheckDone:
                self->on_update_check_done();
                return 0;
            case kMsgUpdateDlProgress:
                self->on_update_dl_progress();
                return 0;
            case kMsgUpdateDlDone:
                self->on_update_dl_done();
                return 0;
            case WM_DPICHANGED: {
                self->dpi_ = HIWORD(wp);
                auto *rc = reinterpret_cast<RECT *>(lp);
                SetWindowPos(hwnd, nullptr, rc->left, rc->top,
                             static_cast<int>(rc->right - rc->left),
                             static_cast<int>(rc->bottom - rc->top),
                             SWP_NOZORDER | SWP_NOACTIVATE);
                self->layout_controls();
                return 0;
            }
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
                int nav = self->hit_test_nav(pt);
                if (nav != self->hover_nav_) {
                    self->hover_nav_ = nav;
                    RECT sideRc{ 0, 0, self->sidebarW_, 2000 };
                    InvalidateRect(hwnd, &sideRc, FALSE);
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                self->tracking_mouse_ = false;
                if (self->hover_nav_ != -1) {
                    self->hover_nav_ = -1;
                    RECT sideRc{ 0, 0, self->sidebarW_, 2000 };
                    InvalidateRect(hwnd, &sideRc, FALSE);
                }
                return 0;
            case WM_SETCURSOR: {
                if (LOWORD(lp) == HTCLIENT) {
                    POINT pt{};
                    GetCursorPos(&pt);
                    ScreenToClient(hwnd, &pt);
                    if (self->hit_test_nav(pt) >= 0) {
                        SetCursor(LoadCursorW(nullptr, IDC_HAND));
                        return TRUE;
                    }
                }
                return DefWindowProcW(hwnd, msg, wp, lp);
            }
            case WM_LBUTTONDOWN: {
                POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                int nav = self->hit_test_nav(pt);
                if (nav >= 0 && nav != self->active_tab_) {
                    self->active_tab_ = nav;
                    self->layout_controls();
                }
                return 0;
            }
            case WM_DRAWITEM:
                self->draw_owner_button(reinterpret_cast<const DRAWITEMSTRUCT *>(lp));
                return TRUE;
            case WM_PAINT:
                self->on_paint(hwnd);
                return 0;
            case WM_CTLCOLOREDIT:
            case WM_CTLCOLORLISTBOX: {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetBkMode(hdc, OPAQUE);
                SetBkColor(hdc, self->palette_.editBg);
                SetTextColor(hdc, self->palette_.text);
                return reinterpret_cast<LRESULT>(self->editBrush_);
            }
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLORBTN: {
                HDC hdc = reinterpret_cast<HDC>(wp);
                HWND hCtl = reinterpret_cast<HWND>(lp);
                if (hCtl == self->edtReleaseNotes_) {
                    SetBkMode(hdc, OPAQUE);
                    SetBkColor(hdc, self->palette_.editBg);
                    SetTextColor(hdc, self->palette_.text);
                    return reinterpret_cast<LRESULT>(self->editBrush_);
                }
                SetBkMode(hdc, TRANSPARENT);
                bool isMuted = (hCtl == self->lblStatus_ ||
                                hCtl == self->lblUpdateDetail_ ||
                                hCtl == self->lblAboutInfo_ ||
                                hCtl == self->lblStylePrivacy_);
                SetTextColor(hdc, isMuted ? self->palette_.muted : self->palette_.text);
                bool inCard = (hCtl != self->lblStatus_);
                return reinterpret_cast<LRESULT>(inCard ? self->cardBrush_ : self->bgBrush_);
            }
            case WM_COMMAND: {
                int id = LOWORD(wp);
                if (id == ID_BTN_CLEAR_SANDBOX && self->edtSandbox_) {
                    self->sandboxText_.clear();
                    SetWindowTextW(self->edtSandbox_, L"");
                    SetFocus(self->edtSandbox_);
                } else if (id == ID_BTN_RESET_STYLE) {
                    int ans = MessageBoxW(hwnd,
                                          L"確定要清除本機累積的個人語氣統計（user_style.tsv）嗎？\n清除後會從零開始重新學習您的說話習慣。",
                                          L"重置個人語氣學習", MB_YESNO | MB_ICONQUESTION);
                    if (ans == IDYES) {
                        DeleteFileW(get_style_profile_path().c_str());
                        if (self->lblStyleSummary_) {
                            StyleStatsView empty{};
                            SetWindowTextW(self->lblStyleSummary_, summarize_style_stats(empty).c_str());
                        }
                        self->set_status(L"已重置個人語氣指紋（user_style.tsv）。");
                    }
                } else if (id == ID_CHK_AUTO_CHECK_UPDATE && self->chkAutoCheckUpdate_) {
                    bool checked = (SendMessageW(self->chkAutoCheckUpdate_, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    self->persist_update_prefs(true, checked, false, 0);
                    self->set_status(checked ? L"已開啟自動檢查更新（每 24 小時最多一次）。"
                                             : L"已關閉自動檢查更新，仍可隨時手動檢查。");
                } else if (id == ID_BTN_CHECK_UPDATE) {
                    if (self->updater_.start_check(false)) {
                        self->lastUpdateError_.clear();
                        self->set_status(L"正在連線 GitHub 檢查最新版本...");
                        self->refresh_update_ui();
                    }
                } else if (id == ID_BTN_DOWNLOAD_INSTALL) {
                    if (self->updater_.is_downloading()) {
                        self->updater_.cancel_download();
                        if (self->btnDownloadInstall_) EnableWindow(self->btnDownloadInstall_, FALSE);
                        if (self->lblUpdateDetail_) SetWindowTextW(self->lblUpdateDetail_, L"正在取消下載...");
                    } else if (!self->downloadedExePath_.empty()) {
                        self->launch_verified_installer();
                    } else if (self->latestCheck_.ok && self->latestCheck_.update_available) {
                        if (self->updater_.start_download(self->latestCheck_)) {
                            self->lastUpdateError_.clear();
                            self->set_status(L"正在下載更新並準備驗證 SHA-256...");
                            self->refresh_update_ui();
                        }
                    }
                } else if (id == ID_BTN_OPEN_RELEASES) {
                    const wchar_t *url = (!self->latestCheck_.html_url.empty())
                                             ? self->latestCheck_.html_url.c_str()
                                             : cedryu::updater::kRepoReleasesPageUrl;
                    ShellExecuteW(hwnd, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
                } else if (id == ID_BTN_RESET) {
                    cedryu::win::WinConfig def{};
                    def.last_update_check_unix = self->cfg_.last_update_check_unix;
                    self->cfg_ = def;
                    self->layout_controls();
                    self->set_status(L"已還原為預設值，請按「套用」或「儲存並關閉」生效。");
                } else if (id == ID_BTN_OPEN_DIR) {
                    std::wstring dir = cedryu::win::get_config_dir();
                    cedryu::win::ensure_directory_recursive(dir);
                    ShellExecuteW(hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                } else if (id == ID_BTN_APPLY) {
                    self->save_and_notify();
                } else if (id == ID_BTN_SAVE_CLOSE) {
                    if (self->save_and_notify()) {
                        DestroyWindow(hwnd);
                    }
                } else if (id == IDCANCEL) {
                    DestroyWindow(hwnd);
                }
                return 0;
            }
            case WM_DESTROY:
                self->updater_.detach_window();
                PostQuitMessage(0);
                return 0;
            default:
                return DefWindowProcW(hwnd, msg, wp, lp);
        }
    }

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    int active_tab_ = 0;
    int hover_nav_ = -1;
    bool tracking_mouse_ = false;
    int sidebarW_ = 196;

    UiPalette palette_{};
    HFONT fontTitle_ = nullptr;
    HFONT fontBrand_ = nullptr;
    HFONT fontSection_ = nullptr;
    HFONT fontBody_ = nullptr;
    HFONT fontBadge_ = nullptr;
    HBRUSH bgBrush_ = nullptr;
    HBRUSH sidebarBrush_ = nullptr;
    HBRUSH cardBrush_ = nullptr;
    HBRUSH badgeBrush_ = nullptr;
    HBRUSH editBrush_ = nullptr;
    HPEN borderPen_ = nullptr;

    RECT navRects_[kNavCount]{};
    RECT card1_{}, card2_{};
    RECT guideRects_[4]{};
    RECT sandboxCard_{};
    RECT updateCard_{}, notesCard_{};

    HWND cbOrientation_ = nullptr;
    HWND cbTheme_ = nullptr;
    HWND cbPageSize_ = nullptr;
    HWND chkToast_ = nullptr;

    HWND cbShiftMode_ = nullptr;
    HWND chkGameFull_ = nullptr;
    HWND chkRememberMode_ = nullptr;
    HWND chkDefaultEng_ = nullptr;

    HWND chkQuickPunct_ = nullptr;
    HWND chkSmartPunct_ = nullptr;
    HWND chkAutoComplete_ = nullptr;
    HWND chkTypo_ = nullptr;
    HWND chkAutoEng_ = nullptr;
    HWND chkAutoSpace_ = nullptr;
    HWND chkSmartHelpers_ = nullptr;
    HWND cbLangMode_ = nullptr;
    HWND lblStyleSummary_ = nullptr;
    HWND lblStylePrivacy_ = nullptr;
    HWND btnResetStyle_ = nullptr;

    HWND edtSandbox_ = nullptr;
    HWND btnClearSandbox_ = nullptr;

    HWND lblCurVer_ = nullptr;
    HWND chkAutoCheckUpdate_ = nullptr;
    HWND btnCheckUpdate_ = nullptr;
    HWND btnDownloadInstall_ = nullptr;
    HWND btnOpenReleases_ = nullptr;
    HWND progUpdate_ = nullptr;
    HWND lblUpdateDetail_ = nullptr;
    HWND edtReleaseNotes_ = nullptr;
    HWND lblAboutInfo_ = nullptr;
    HWND lblStatus_ = nullptr;

    std::wstring sandboxText_;
    std::wstring statusText_;
    cedryu::win::WinConfig cfg_{};
    cedryu::win::SharedState shared_;

    cedryu::updater::UpdateManager updater_;
    cedryu::updater::UpdateCheckResult latestCheck_;
    std::wstring downloadedExePath_;
    std::string downloadedSha256_;
    std::wstring lastUpdateError_;
};

} // namespace

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
    std::wstring cmdLine = GetCommandLineW();
    bool startGuide = (cmdLine.find(L"--guide") != std::wstring::npos);

    if (HWND existing = FindWindowW(kSettingsWndClass, nullptr)) {
        if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
        SetForegroundWindow(existing);
        if (startGuide) PostMessageW(existing, kMsgOpenGuide, 0, 0);
        return 0;
    }

    enable_per_monitor_dpi();
    INITCOMMONCONTROLSEX icex{};
    icex.dwSize = sizeof(icex);
    icex.dwICC = ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&icex);

    SettingsApp app(hInst);
    return app.run(nCmdShow, startGuide);
}
