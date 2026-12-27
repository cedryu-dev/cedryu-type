// Copyright 2026 Cedryu Type Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Standalone native Win32 Settings & Interactive Guide GUI for Cedryu Type
 * (cedryu-settings.exe).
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
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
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
    ID_TAB_MAIN = 50,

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
    COLORREF bg = RGB(243, 246, 251);
    COLORREF card = RGB(255, 255, 255);
    COLORREF border = RGB(214, 222, 235);
    COLORREF accent = RGB(37, 99, 235);
    COLORREF text = RGB(15, 23, 42);
    COLORREF muted = RGB(100, 116, 139);
    COLORREF badgeBg = RGB(239, 246, 255);
};

struct GuideCard {
    const wchar_t *badge;
    const wchar_t *title;
    const wchar_t *desc;
};

static const GuideCard kGuideCards[] = {
    { L"三語混打", L"免按 Shift 自動辨識注音／英文／日文",
      L"標準美式鍵盤直接打字：英文單字、日文羅馬字（watashiwagakuseidesu → 私は学生です）與注音自動分流。" },
    { L"斷詞糾錯", L"漏打一聲與雙向黏連自動拆解",
      L"快打漏按空白鍵（如 rupwu0、d9g3）或中英黏連（vu.bug、d9api、hellosu）會自動拆開並提供候選。" },
    { L"自我學習", L"App 感知 ＋ 退格重打無感記憶",
      L"在 VS Code / Terminal 偏向英文短碼；5 秒內退格刪掉剛送出的詞並改用另一語言重打，會自動記住偏好。" },
    { L"快捷操作", L"Tab 補全／翻轉、計算機與快速標點",
      L"打 =128*4 即時算式、today/time 展開；按 Ctrl + , . ; : ? ! ' [ ] 快速標點；方向鍵與 1–9 選字。" },
};

void enable_per_monitor_dpi() {
    using FnSetDpiCtx = BOOL(WINAPI *)(HANDLE);
    auto fn = reinterpret_cast<FnSetDpiCtx>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
    if (fn) {
        fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)));
    }
}

UINT get_dpi(HWND hwnd) {
    using FnGetDpi = UINT(WINAPI *)(HWND);
    static auto fn = reinterpret_cast<FnGetDpi>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (fn && hwnd) {
        UINT d = fn(hwnd);
        if (d > 0) return d;
    }
    HDC hdc = GetDC(hwnd);
    UINT d = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSY)) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);
    return d > 0 ? d : 96;
}

bool is_windows_dark_theme() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = 1, sz = sizeof(val);
    LONG r = RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr,
                              reinterpret_cast<LPBYTE>(&val), &sz);
    RegCloseKey(hKey);
    return (r == ERROR_SUCCESS && val == 0);
}

void apply_dwm_attrs(HWND hwnd, bool dark) {
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) return;
    using FnSetAttr = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    auto setAttr = reinterpret_cast<FnSetAttr>(GetProcAddress(hDwm, "DwmSetWindowAttribute"));
    if (setAttr) {
        DWORD corner = 2; // DWMWCP_ROUND
        setAttr(hwnd, 33, &corner, sizeof(corner));
        BOOL darkBool = dark ? TRUE : FALSE;
        setAttr(hwnd, 20, &darkBool, sizeof(darkBool)); // DWMWA_USE_IMMERSIVE_DARK_MODE
    }
    FreeLibrary(hDwm);
}

class SettingsApp {
public:
    explicit SettingsApp(HINSTANCE hInst) : hInst_(hInst) {}

    ~SettingsApp() { destroy_gdi(); }

    int run(int nCmdShow, bool startGuide = false) {
        active_tab_ = startGuide ? 1 : 0;
        cfg_ = cedryu::win::load_win_config();
        palette_ = build_palette(cfg_.theme_mode);
        rebuild_brushes();

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wc.hbrBackground = bgBrush_;
        wc.lpszClassName = kSettingsWndClass;
        RegisterClassExW(&wc);

        UINT screenDpi = get_dpi(nullptr);
        int winW = MulDiv(620, static_cast<int>(screenDpi), 96);
        int winH = MulDiv(680, static_cast<int>(screenDpi), 96);
        int sx = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
        int sy = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

        hwnd_ = CreateWindowExW(
            0, kSettingsWndClass, L"Cedryu Type 設定與使用教學",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            std::max(0, sx), std::max(0, sy), winW, winH,
            nullptr, nullptr, hInst_, this);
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
    static UiPalette build_palette(int themeMode) {
        bool dark = (themeMode == 2) || (themeMode == 0 && is_windows_dark_theme());
        UiPalette p;
        p.dark = dark;
        if (dark) {
            p.bg = RGB(24, 28, 36);
            p.card = RGB(35, 41, 52);
            p.border = RGB(58, 68, 86);
            p.accent = RGB(96, 165, 250);
            p.text = RGB(241, 245, 249);
            p.muted = RGB(148, 163, 184);
            p.badgeBg = RGB(30, 58, 95);
        }
        return p;
    }

    int S(int px) const { return MulDiv(px, static_cast<int>(dpi_), 96); }

    void destroy_gdi() {
        if (fontTitle_) { DeleteObject(fontTitle_); fontTitle_ = nullptr; }
        if (fontSection_) { DeleteObject(fontSection_); fontSection_ = nullptr; }
        if (fontBody_) { DeleteObject(fontBody_); fontBody_ = nullptr; }
        if (fontBadge_) { DeleteObject(fontBadge_); fontBadge_ = nullptr; }
        if (bgBrush_) { DeleteObject(bgBrush_); bgBrush_ = nullptr; }
        if (cardBrush_) { DeleteObject(cardBrush_); cardBrush_ = nullptr; }
        if (badgeBrush_) { DeleteObject(badgeBrush_); badgeBrush_ = nullptr; }
        if (borderPen_) { DeleteObject(borderPen_); borderPen_ = nullptr; }
    }

    void rebuild_brushes() {
        if (bgBrush_) DeleteObject(bgBrush_);
        if (cardBrush_) DeleteObject(cardBrush_);
        if (badgeBrush_) DeleteObject(badgeBrush_);
        if (borderPen_) DeleteObject(borderPen_);
        bgBrush_ = CreateSolidBrush(palette_.bg);
        cardBrush_ = CreateSolidBrush(palette_.card);
        badgeBrush_ = CreateSolidBrush(palette_.badgeBg);
        borderPen_ = CreatePen(PS_SOLID, 1, palette_.border);
    }

    void build_fonts() {
        if (fontTitle_) DeleteObject(fontTitle_);
        if (fontSection_) DeleteObject(fontSection_);
        if (fontBody_) DeleteObject(fontBody_);
        if (fontBadge_) DeleteObject(fontBadge_);

        const wchar_t *face = L"Microsoft JhengHei UI";
        fontTitle_ = CreateFontW(-S(18), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
        fontSection_ = CreateFontW(-S(12), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
        fontBody_ = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
        fontBadge_ = CreateFontW(-S(10), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    }

    void destroy_child_controls() {
        std::vector<HWND> children;
        EnumChildWindows(hwnd_, [](HWND h, LPARAM lp) -> BOOL {
            reinterpret_cast<std::vector<HWND> *>(lp)->push_back(h);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&children));
        for (HWND h : children) {
            DestroyWindow(h);
        }
        tabCtrl_ = nullptr;
        cbOrientation_ = cbTheme_ = cbPageSize_ = chkToast_ = nullptr;
        cbShiftMode_ = chkGameFull_ = chkRememberMode_ = chkDefaultEng_ = nullptr;
        chkQuickPunct_ = chkSmartPunct_ = chkAutoComplete_ = chkTypo_ = nullptr;
        chkAutoEng_ = chkAutoSpace_ = nullptr;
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
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        return hw;
    }

    HWND make_combo(int id, int x, int y, int w, std::initializer_list<const wchar_t *> items) {
        HWND hw = CreateWindowExW(0, L"COMBOBOX", L"",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                  x, y, w, S(240), hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        for (const wchar_t *it : items) {
            SendMessageW(hw, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(it));
        }
        return hw;
    }

    HWND make_button(const wchar_t *txt, int id, int x, int y, int w, int h, bool defBtn = false) {
        DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (defBtn ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
        HWND hw = CreateWindowExW(0, L"BUTTON", txt, style, x, y, w, h, hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        return hw;
    }

    void layout_controls() {
        cedryu::win::WinConfig snapshot = active_tab_ == 0 && cbOrientation_ ? collect_controls() : cfg_;
        if (active_tab_ == 2 && chkAutoCheckUpdate_) {
            cfg_.auto_check_updates = (SendMessageW(chkAutoCheckUpdate_, BM_GETCHECK, 0, 0) == BST_CHECKED);
            snapshot.auto_check_updates = cfg_.auto_check_updates;
        }
        std::wstring sandboxText;
        if (edtSandbox_) {
            int len = GetWindowTextLengthW(edtSandbox_);
            sandboxText.resize(static_cast<size_t>(std::max(0, len)));
            if (len > 0) GetWindowTextW(edtSandbox_, sandboxText.data(), len + 1);
        }

        destroy_child_controls();
        build_fonts();

        RECT rc{};
        GetClientRect(hwnd_, &rc);
        int cw = rc.right - rc.left;
        int ch = rc.bottom - rc.top;
        int pad = S(20);
        int contentW = cw - pad * 2;

        // 分頁列
        int tabY = S(76);
        tabCtrl_ = CreateWindowExW(0, WC_TABCONTROLW, L"",
                                   WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP,
                                   pad, tabY, contentW, S(34), hwnd_,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TAB_MAIN)),
                                   hInst_, nullptr);
        SendMessageW(tabCtrl_, WM_SETFONT, reinterpret_cast<WPARAM>(fontSection_), TRUE);
        TCITEMW ti{};
        ti.mask = TCIF_TEXT;
        wchar_t t0[] = L"一般設定";
        ti.pszText = t0;
        TabCtrl_InsertItem(tabCtrl_, 0, &ti);
        wchar_t t1[] = L"使用教學與試打";
        ti.pszText = t1;
        TabCtrl_InsertItem(tabCtrl_, 1, &ti);
        std::wstring t2 = update_tab_title();
        ti.pszText = const_cast<wchar_t *>(t2.c_str());
        TabCtrl_InsertItem(tabCtrl_, 2, &ti);
        TabCtrl_SetCurSel(tabCtrl_, active_tab_);

        int bodyTop = tabY + S(46);
        int footerY = ch - S(72);
        int innerPad = S(16);
        int labelW = S(172);
        int comboX = pad + innerPad + labelW;
        int comboW = contentW - innerPad * 2 - labelW;

        if (active_tab_ == 0) {
            // 卡片 1：外觀與候選字
            card1_ = RECT{ pad, bodyTop, pad + contentW, bodyTop + S(168) };
            int y = card1_.top + S(36);
            make_label(L"候選字排列方向：", pad + innerPad, y + S(4), labelW, S(22), fontBody_);
            cbOrientation_ = make_combo(ID_CB_ORIENTATION, comboX, y, comboW,
                                        { L"直式排列（推薦）", L"橫式排列" });
            y += S(32);
            make_label(L"色彩主題與毛玻璃：", pad + innerPad, y + S(4), labelW, S(22), fontBody_);
            cbTheme_ = make_combo(ID_CB_THEME, comboX, y, comboW,
                                  { L"跟隨 Windows 系統深淺色", L"淺色圓角毛玻璃", L"深色圓角毛玻璃" });
            y += S(32);
            make_label(L"每頁候選字數量：", pad + innerPad, y + S(4), labelW, S(22), fontBody_);
            cbPageSize_ = make_combo(ID_CB_PAGESIZE, comboX, y, S(128),
                                     { L"5 個", L"6 個", L"7 個", L"8 個", L"9 個" });
            y += S(30);
            chkToast_ = make_check(L"切換中／英模式時顯示圓角浮動提示膠囊", ID_CHK_TOAST,
                                   pad + innerPad, y, contentW - innerPad * 2, S(24));

            // 卡片 2：中英切換與遊戲防吃鍵
            card2_ = RECT{ pad, card1_.bottom + S(12), pad + contentW, card1_.bottom + S(182) };
            y = card2_.top + S(36);
            make_label(L"中／英切換熱鍵：", pad + innerPad, y + S(4), labelW, S(22), fontBody_);
            cbShiftMode_ = make_combo(ID_CB_SHIFT_MODE, comboX, y, comboW,
                                      { L"停用 Shift 切換（僅用工作列按鈕）",
                                        L"單按 Shift（左／右皆可）",
                                        L"僅單按左 Shift",
                                        L"僅單按右 Shift" });
            y += S(32);
            chkGameFull_ = make_check(L"全螢幕遊戲自動切英文（防吃 WASD）", ID_CHK_GAME_FULLSCREEN,
                                      pad + innerPad, y, contentW - innerPad * 2, S(22));
            y += S(25);
            chkRememberMode_ = make_check(L"跨視窗同步中／英狀態", ID_CHK_REMEMBER_MODE,
                                          pad + innerPad, y, contentW - innerPad * 2, S(22));
            y += S(25);
            chkDefaultEng_ = make_check(L"新啟動的應用程式預設為英文模式", ID_CHK_DEFAULT_ENG,
                                        pad + innerPad, y, contentW - innerPad * 2, S(22));

            // 卡片 3：智慧輸入與標點
            card3_ = RECT{ pad, card2_.bottom + S(12), pad + contentW, footerY - S(12) };
            y = card3_.top + S(36);
            int halfW = (contentW - innerPad * 2 - S(12)) / 2;
            chkQuickPunct_ = make_check(L"Ctrl + ,/. 快速全形標點", ID_CHK_QUICK_PUNCT,
                                        pad + innerPad, y, halfW, S(24));
            chkSmartPunct_ = make_check(L"智慧成對括號與標點", ID_CHK_SMART_PUNCT,
                                        pad + innerPad + halfW + S(12), y, halfW, S(24));
            y += S(30);
            chkAutoComplete_ = make_check(L"智慧詞彙自動補全", ID_CHK_AUTOCOMPLETE,
                                          pad + innerPad, y, halfW, S(24));
            chkTypo_ = make_check(L"注音鄰近按鍵容錯糾錯", ID_CHK_TYPO,
                                  pad + innerPad + halfW + S(12), y, halfW, S(24));
            y += S(30);
            chkAutoEng_ = make_check(L"網址／程式碼智慧切英", ID_CHK_AUTO_ENG,
                                     pad + innerPad, y, halfW, S(24));
            chkAutoSpace_ = make_check(L"中英文之間自動加空白", ID_CHK_AUTO_SPACE,
                                       pad + innerPad + halfW + S(12), y, halfW, S(24));

            populate_controls(snapshot);
        } else if (active_tab_ == 1) {
            // 教學分頁：4 張重點卡片 + 互動試打框
            int cardH = S(66);
            int gap = S(8);
            int y = bodyTop;
            for (int i = 0; i < 4; ++i) {
                guideRects_[i] = RECT{ pad, y, pad + contentW, y + cardH };
                y += cardH + gap;
            }
            sandboxCard_ = RECT{ pad, y, pad + contentW, footerY - S(12) };
            int editTop = sandboxCard_.top + S(34);
            int editH = std::max(S(56), static_cast<int>(sandboxCard_.bottom) - editTop - S(42));
            edtSandbox_ = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", sandboxText.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
                pad + innerPad, editTop, contentW - innerPad * 2, editH, hwnd_,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_EDT_SANDBOX)), hInst_, nullptr);
            SendMessageW(edtSandbox_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
            btnClearSandbox_ = make_button(L"清空試打區", ID_BTN_CLEAR_SANDBOX,
                                           pad + contentW - innerPad - S(104),
                                           sandboxCard_.bottom - S(34), S(104), S(26));
        } else {
            // 更新與關於分頁
            updateCard_ = RECT{ pad, bodyTop, pad + contentW, bodyTop + S(196) };
            int innerW = contentW - innerPad * 2;
            int y = updateCard_.top + S(36);
            lblCurVer_ = make_label(L"", pad + innerPad, y, innerW, S(22), fontSection_, ID_LBL_CUR_VER);
            y += S(26);
            chkAutoCheckUpdate_ = make_check(
                L"開啟設定視窗時自動檢查更新（每 24 小時最多一次，純 HTTPS、零遙測）",
                ID_CHK_AUTO_CHECK_UPDATE, pad + innerPad, y, innerW, S(24));
            SendMessageW(chkAutoCheckUpdate_, BM_SETCHECK,
                         snapshot.auto_check_updates ? BST_CHECKED : BST_UNCHECKED, 0);
            y += S(32);
            btnCheckUpdate_ = make_button(L"立即檢查更新", ID_BTN_CHECK_UPDATE,
                                          pad + innerPad, y, S(124), S(30));
            btnDownloadInstall_ = make_button(L"下載並安裝更新", ID_BTN_DOWNLOAD_INSTALL,
                                              pad + innerPad + S(132), y, S(142), S(30));
            btnOpenReleases_ = make_button(L"前往 Release 頁面", ID_BTN_OPEN_RELEASES,
                                           pad + innerPad + S(282), y, S(138), S(30));
            y += S(40);
            progUpdate_ = CreateWindowExW(
                0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                pad + innerPad, y, innerW, S(16), hwnd_,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_PROG_UPDATE)), hInst_, nullptr);
            SendMessageW(progUpdate_, PBM_SETRANGE32, 0, 100);
            y += S(24);
            lblUpdateDetail_ = make_label(L"", pad + innerPad, y, innerW, S(22), fontBody_, ID_LBL_UPDATE_DETAIL);

            notesCard_ = RECT{ pad, updateCard_.bottom + S(12), pad + contentW, footerY - S(12) };
            int notesTop = notesCard_.top + S(34);
            int notesH = std::max(S(72), static_cast<int>(notesCard_.bottom) - notesTop - S(38));
            edtReleaseNotes_ = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
                pad + innerPad, notesTop, innerW, notesH, hwnd_,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_EDT_RELEASE_NOTES)), hInst_, nullptr);
            SendMessageW(edtReleaseNotes_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
            lblAboutInfo_ = make_label(
                L"GPL-3.0 開源授權 · 純 Rust 核心 + 原生 Win32 TSF · Winget：winget upgrade Cedryu.CedryuType",
                pad + innerPad, notesCard_.bottom - S(28), innerW, S(20), fontBody_, ID_LBL_ABOUT_INFO);
            refresh_update_ui();
        }

        // 狀態列與底部按鈕
        lblStatus_ = make_label(
            statusText_.empty() ? L"提示：可切換至「使用教學與試打」分頁即時測試三語混打。" : statusText_.c_str(),
            pad, footerY - S(22), contentW, S(18), fontBody_, ID_LBL_STATUS);

        int btnH = S(32);
        make_button(L"恢復預設值", ID_BTN_RESET, pad, footerY + S(4), S(104), btnH);
        make_button(L"設定資料夾", ID_BTN_OPEN_DIR, pad + S(112), footerY + S(4), S(104), btnH);
        make_button(L"套用", ID_BTN_APPLY, cw - pad - S(198), footerY + S(4), S(86), btnH);
        make_button(L"儲存並關閉", ID_BTN_SAVE_CLOSE, cw - pad - S(104), footerY + S(4), S(104), btnH, true);

        InvalidateRect(hwnd_, nullptr, TRUE);
    }

    void populate_controls(const cedryu::win::WinConfig &c) {
        SendMessageW(cbOrientation_, CB_SETCURSEL, c.vertical_candidate_list ? 0 : 1, 0);
        SendMessageW(cbTheme_, CB_SETCURSEL, std::clamp(c.theme_mode, 0, 2), 0);
        SendMessageW(cbPageSize_, CB_SETCURSEL,
                     std::clamp(static_cast<int>(c.candidate_page_size) - 5, 0, 4), 0);
        SendMessageW(chkToast_, BM_SETCHECK, c.show_mode_toast ? BST_CHECKED : BST_UNCHECKED, 0);

        SendMessageW(cbShiftMode_, CB_SETCURSEL, std::clamp(c.shift_toggle_mode, 0, 3), 0);
        SendMessageW(chkGameFull_, BM_SETCHECK, c.game_fullscreen_english ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(chkRememberMode_, BM_SETCHECK, c.remember_mode_across_apps ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(chkDefaultEng_, BM_SETCHECK, c.default_english_mode ? BST_CHECKED : BST_UNCHECKED, 0);

        SendMessageW(chkQuickPunct_, BM_SETCHECK, c.enable_quick_punctuation ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(chkSmartPunct_, BM_SETCHECK, c.smart_punctuation ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(chkAutoComplete_, BM_SETCHECK, c.enable_autocomplete ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(chkTypo_, BM_SETCHECK, c.enable_typo_correction ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(chkAutoEng_, BM_SETCHECK, c.auto_switch_english ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(chkAutoSpace_, BM_SETCHECK, c.auto_space_zh_en ? BST_CHECKED : BST_UNCHECKED, 0);
    }

    cedryu::win::WinConfig collect_controls() const {
        cedryu::win::WinConfig c = cfg_;
        if (!cbOrientation_) return c;
        c.vertical_candidate_list = (SendMessageW(cbOrientation_, CB_GETCURSEL, 0, 0) != 1);
        c.theme_mode = std::clamp(static_cast<int>(SendMessageW(cbTheme_, CB_GETCURSEL, 0, 0)), 0, 2);
        c.candidate_page_size = static_cast<uint32_t>(
            std::clamp(static_cast<int>(SendMessageW(cbPageSize_, CB_GETCURSEL, 0, 0)) + 5, 5, 9));
        c.show_mode_toast = (SendMessageW(chkToast_, BM_GETCHECK, 0, 0) == BST_CHECKED);

        c.shift_toggle_mode = std::clamp(static_cast<int>(SendMessageW(cbShiftMode_, CB_GETCURSEL, 0, 0)), 0, 3);
        c.game_fullscreen_english = (SendMessageW(chkGameFull_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        c.remember_mode_across_apps = (SendMessageW(chkRememberMode_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        c.default_english_mode = (SendMessageW(chkDefaultEng_, BM_GETCHECK, 0, 0) == BST_CHECKED);

        c.enable_quick_punctuation = (SendMessageW(chkQuickPunct_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        c.smart_punctuation = (SendMessageW(chkSmartPunct_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        c.enable_autocomplete = (SendMessageW(chkAutoComplete_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        c.enable_typo_correction = (SendMessageW(chkTypo_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        c.auto_switch_english = (SendMessageW(chkAutoEng_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        c.auto_space_zh_en = (SendMessageW(chkAutoSpace_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        return c;
    }

    void set_status(const wchar_t *msg) {
        statusText_ = msg;
        if (lblStatus_) SetWindowTextW(lblStatus_, msg);
    }

    bool save_and_notify() {
        if (active_tab_ == 0 && cbOrientation_) {
            cfg_ = collect_controls();
        } else if (active_tab_ == 2 && chkAutoCheckUpdate_) {
            cfg_.auto_check_updates = (SendMessageW(chkAutoCheckUpdate_, BM_GETCHECK, 0, 0) == BST_CHECKED);
        }
        if (!cedryu::win::save_win_config(cfg_)) {
            set_status(L"儲存失敗：無法寫入 %APPDATA%\\CedryuType\\config.ini");
            return false;
        }
        shared_.bump_config_gen();
        palette_ = build_palette(cfg_.theme_mode);
        rebuild_brushes();
        apply_dwm_attrs(hwnd_, palette_.dark);
        set_status(L"已儲存並即時同步至所有開啟中的視窗！");
        layout_controls();
        return true;
    }

    void draw_card(HDC hdc, const RECT &r, const wchar_t *title) const {
        HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, borderPen_));
        HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, cardBrush_));
        RoundRect(hdc, r.left, r.top, r.right, r.bottom, S(10), S(10));
        SelectObject(hdc, oldBrush);
        SelectObject(hdc, oldPen);

        if (title) {
            HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, fontSection_));
            SetTextColor(hdc, palette_.accent);
            RECT tr{ r.left + S(14), r.top + S(8), r.right - S(14), r.top + S(30) };
            DrawTextW(hdc, title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(hdc, oldFont);
        }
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

    std::wstring update_tab_title() const {
        if (latestCheck_.ok && latestCheck_.update_available) {
            return L"更新與關於 (新版)";
        }
        return L"更新與關於";
    }

    void sync_tab2_title() {
        if (!tabCtrl_) return;
        std::wstring title = update_tab_title();
        TCITEMW ti{};
        ti.mask = TCIF_TEXT;
        ti.pszText = const_cast<wchar_t *>(title.c_str());
        TabCtrl_SetItemW(tabCtrl_, 2, &ti);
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
        if (active_tab_ != 2 || !lblCurVer_) return;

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
                           L"• 若偏好由套件管理員升級，也可執行：winget upgrade Cedryu.CedryuType";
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
            sync_tab2_title();
            if (res.update_available) {
                std::wstring msg = L"發現新版本 " + cedryu::updater::format_version(res.latest_ver) +
                                   L"，可於「更新與關於」分頁下載並安裝。";
                set_status(msg.c_str());
            } else if (!res.silent) {
                std::wstring msg = L"目前已是最新版本（" +
                                   cedryu::updater::format_version(cedryu::updater::current_version()) + L"）。";
                set_status(msg.c_str());
            }
        } else if (!res.silent) {
            lastUpdateError_ = res.error.empty() ? L"檢查更新失敗。" : res.error;
            set_status((L"檢查更新失敗：" + lastUpdateError_).c_str());
        }
        refresh_update_ui();
    }

    void on_update_dl_progress() {
        if (active_tab_ != 2 || !progUpdate_) return;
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

    void on_paint(HWND hwnd) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);

        FillRect(hdc, &rc, bgBrush_);

        // 頂部橫幅
        RECT banner{ 0, 0, rc.right, S(66) };
        FillRect(hdc, &banner, cardBrush_);
        RECT accentBar{ 0, S(63), rc.right, S(66) };
        HBRUSH accBrush = CreateSolidBrush(palette_.accent);
        FillRect(hdc, &accentBar, accBrush);
        DeleteObject(accBrush);

        SetBkMode(hdc, TRANSPARENT);
        HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, fontTitle_));
        SetTextColor(hdc, palette_.text);
        RECT titleRc{ S(20), S(9), rc.right - S(20), S(37) };
        DrawTextW(hdc, L"Cedryu Type 設定與使用教學", -1, &titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdc, fontBody_);
        SetTextColor(hdc, palette_.muted);
        RECT subRc{ S(20), S(37), rc.right - S(20), S(59) };
        DrawTextW(hdc, L"Per-Monitor DPI v2 高畫質介面 · 儲存後即時套用至所有視窗", -1, &subRc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (active_tab_ == 0) {
            draw_card(hdc, card1_, L"外觀與候選字介面");
            draw_card(hdc, card2_, L"中英切換與遊戲防吃鍵（WASD 保護）");
            draw_card(hdc, card3_, L"智慧輸入與快速標點輔助");
        } else if (active_tab_ == 1) {
            for (int i = 0; i < 4; ++i) {
                const RECT &r = guideRects_[i];
                const GuideCard &g = kGuideCards[i];
                draw_card(hdc, r, nullptr);

                RECT badgeRc{ r.left + S(12), r.top + S(12), r.left + S(88), r.top + S(34) };
                HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, borderPen_));
                HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, badgeBrush_));
                RoundRect(hdc, badgeRc.left, badgeRc.top, badgeRc.right, badgeRc.bottom, S(6), S(6));
                SelectObject(hdc, oldBrush);
                SelectObject(hdc, oldPen);

                SelectObject(hdc, fontBadge_);
                SetTextColor(hdc, palette_.accent);
                DrawTextW(hdc, g.badge, -1, &badgeRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                SelectObject(hdc, fontSection_);
                SetTextColor(hdc, palette_.text);
                RECT grTitle{ r.left + S(98), r.top + S(10), r.right - S(14), r.top + S(32) };
                DrawTextW(hdc, g.title, -1, &grTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

                SelectObject(hdc, fontBody_);
                SetTextColor(hdc, palette_.muted);
                RECT grDesc{ r.left + S(14), r.top + S(34), r.right - S(14), r.top + S(62) };
                DrawTextW(hdc, g.desc, -1, &grDesc, DT_LEFT | DT_TOP | DT_WORDBREAK);
            }
            draw_card(hdc, sandboxCard_, L"立即試打練習區（點此切換為 Cedryu Type 實際測試）");
        } else {
            draw_card(hdc, updateCard_, L"軟體版本與自動更新");
            draw_card(hdc, notesCard_, L"版本更新說明與關於");
        }

        SelectObject(hdc, oldFont);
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
                if (self->active_tab_ == 1 && self->edtSandbox_) SetFocus(self->edtSandbox_);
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
                self->active_tab_ = 1;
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
                             rc->right - rc->left, rc->bottom - rc->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                self->layout_controls();
                return 0;
            }
            case WM_PAINT:
                self->on_paint(hwnd);
                return 0;
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLORBTN: {
                HDC hdc = reinterpret_cast<HDC>(wp);
                HWND hCtl = reinterpret_cast<HWND>(lp);
                if (hCtl == self->edtReleaseNotes_) {
                    SetBkMode(hdc, OPAQUE);
                    SetBkColor(hdc, self->palette_.card);
                    SetTextColor(hdc, self->palette_.text);
                    return reinterpret_cast<LRESULT>(self->cardBrush_);
                }
                SetBkMode(hdc, TRANSPARENT);
                bool isMuted = (hCtl == self->lblStatus_ || hCtl == self->lblUpdateDetail_ || hCtl == self->lblAboutInfo_);
                SetTextColor(hdc, isMuted ? self->palette_.muted : self->palette_.text);
                bool inCard = (hCtl != self->lblStatus_);
                return reinterpret_cast<LRESULT>(inCard ? self->cardBrush_ : self->bgBrush_);
            }
            case WM_NOTIFY: {
                auto *nm = reinterpret_cast<NMHDR *>(lp);
                if (nm && nm->idFrom == ID_TAB_MAIN && nm->code == TCN_SELCHANGE) {
                    if (self->active_tab_ == 0 && self->cbOrientation_) {
                        self->cfg_ = self->collect_controls();
                    } else if (self->active_tab_ == 2 && self->chkAutoCheckUpdate_) {
                        self->cfg_.auto_check_updates =
                            (SendMessageW(self->chkAutoCheckUpdate_, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    }
                    self->active_tab_ = TabCtrl_GetCurSel(self->tabCtrl_);
                    self->layout_controls();
                }
                return 0;
            }
            case WM_COMMAND: {
                int id = LOWORD(wp);
                if (id == ID_BTN_CLEAR_SANDBOX && self->edtSandbox_) {
                    SetWindowTextW(self->edtSandbox_, L"");
                    SetFocus(self->edtSandbox_);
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
                    if (self->active_tab_ == 0) self->populate_controls(def);
                    if (self->active_tab_ == 2 && self->chkAutoCheckUpdate_) {
                        SendMessageW(self->chkAutoCheckUpdate_, BM_SETCHECK,
                                     def.auto_check_updates ? BST_CHECKED : BST_UNCHECKED, 0);
                    }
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

    UiPalette palette_{};
    HFONT fontTitle_ = nullptr;
    HFONT fontSection_ = nullptr;
    HFONT fontBody_ = nullptr;
    HFONT fontBadge_ = nullptr;
    HBRUSH bgBrush_ = nullptr;
    HBRUSH cardBrush_ = nullptr;
    HBRUSH badgeBrush_ = nullptr;
    HPEN borderPen_ = nullptr;

    RECT card1_{}, card2_{}, card3_{};
    RECT guideRects_[4]{};
    RECT sandboxCard_{};
    RECT updateCard_{}, notesCard_{};

    HWND tabCtrl_ = nullptr;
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

    cedryu::updater::UpdateManager updater_;
    cedryu::updater::UpdateCheckResult latestCheck_;
    std::wstring downloadedExePath_;
    std::string downloadedSha256_;
    std::wstring lastUpdateError_;

    std::wstring statusText_;
    cedryu::win::WinConfig cfg_{};
    cedryu::win::SharedState shared_;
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
    icex.dwICC = ICC_STANDARD_CLASSES | ICC_TAB_CLASSES | ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&icex);

    SettingsApp app(hInst);
    return app.run(nCmdShow, startGuide);
}
