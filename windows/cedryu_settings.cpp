/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Standalone native Win32 Settings GUI for Cedryu Type (cedryu-settings.exe).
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

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <string>

#include "cedryu_win_config.hpp"

namespace {

static const wchar_t *kSettingsWndClass = L"CedryuTypeSettingsWindow";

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

    ID_BTN_RESET = 401,
    ID_BTN_APPLY = 402,
    ID_BTN_SAVE_CLOSE = 403,
    ID_BTN_OPEN_DIR = 404,
    ID_LBL_STATUS = 405,
};

void enable_per_monitor_dpi() {
    using FnSetDpiCtx = BOOL(WINAPI *)(HANDLE);
    auto fn = reinterpret_cast<FnSetDpiCtx>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
    if (fn) {
        fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4))); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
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

void apply_win11_window_corner(HWND hwnd) {
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) return;
    using FnSetAttr = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    auto setAttr = reinterpret_cast<FnSetAttr>(GetProcAddress(hDwm, "DwmSetWindowAttribute"));
    if (setAttr) {
        DWORD corner = 2; // DWMWCP_ROUND
        setAttr(hwnd, 33, &corner, sizeof(corner));
    }
    FreeLibrary(hDwm);
}

class SettingsApp {
public:
    explicit SettingsApp(HINSTANCE hInst) : hInst_(hInst) {}

    ~SettingsApp() {
        if (fontTitle_) DeleteObject(fontTitle_);
        if (fontSection_) DeleteObject(fontSection_);
        if (fontBody_) DeleteObject(fontBody_);
        if (bgBrush_) DeleteObject(bgBrush_);
    }

    int run(int nCmdShow) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        bgBrush_ = CreateSolidBrush(RGB(246, 248, 252));
        wc.hbrBackground = bgBrush_;
        wc.lpszClassName = kSettingsWndClass;
        RegisterClassExW(&wc);

        UINT screenDpi = get_dpi(nullptr);
        int winW = MulDiv(560, static_cast<int>(screenDpi), 96);
        int winH = MulDiv(660, static_cast<int>(screenDpi), 96);
        int sx = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
        int sy = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

        hwnd_ = CreateWindowExW(
            0, kSettingsWndClass, L"Cedryu Type 輸入法設定",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            std::max(0, sx), std::max(0, sy), winW, winH,
            nullptr, nullptr, hInst_, this);
        if (!hwnd_) return 1;

        apply_win11_window_corner(hwnd_);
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
    int S(int px) const { return MulDiv(px, static_cast<int>(dpi_), 96); }

    void build_fonts() {
        if (fontTitle_) DeleteObject(fontTitle_);
        if (fontSection_) DeleteObject(fontSection_);
        if (fontBody_) DeleteObject(fontBody_);

        fontTitle_ = CreateFontW(-S(16), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft JhengHei UI");
        fontSection_ = CreateFontW(-S(11), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft JhengHei UI");
        fontBody_ = CreateFontW(-S(10), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft JhengHei UI");
    }

    HWND add_label(const wchar_t *txt, int x, int y, int w, int h, HFONT f, int id = 0) {
        HWND hw = CreateWindowExW(0, L"STATIC", txt, WS_CHILD | WS_VISIBLE,
                                  x, y, w, h, hwnd_,
                                  id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
                                  hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
        return hw;
    }

    HWND add_check(const wchar_t *txt, int id, int x, int y, int w, int h) {
        HWND hw = CreateWindowExW(0, L"BUTTON", txt,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                  x, y, w, h, hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        return hw;
    }

    HWND add_combo(int id, int x, int y, int w, const std::initializer_list<const wchar_t *> &items) {
        HWND hw = CreateWindowExW(0, L"COMBOBOX", L"",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                  x, y, w, S(220), hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        for (const wchar_t *it : items) {
            SendMessageW(hw, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(it));
        }
        return hw;
    }

    HWND add_button(const wchar_t *txt, int id, int x, int y, int w, int h, bool defBtn = false) {
        DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (defBtn ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
        HWND hw = CreateWindowExW(0, L"BUTTON", txt, style, x, y, w, h, hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst_, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        return hw;
    }

    void on_create(HWND hwnd) {
        hwnd_ = hwnd;
        dpi_ = get_dpi(hwnd);
        build_fonts();

        RECT rc{};
        GetClientRect(hwnd, &rc);
        int cw = rc.right - rc.left;
        int pad = S(24);
        int contentW = cw - pad * 2;
        int labelW = S(170);
        int comboX = pad + labelW;
        int comboW = contentW - labelW;

        int y = S(78);

        // 區塊 1：外觀與候選字介面
        add_label(L"外觀與候選字介面（Windows 11 圓角毛玻璃）", pad, y, contentW, S(22), fontSection_);
        y += S(28);

        add_label(L"候選字視窗排列方向：", pad, y + S(4), labelW, S(22), fontBody_);
        cbOrientation_ = add_combo(ID_CB_ORIENTATION, comboX, y, comboW,
                                   { L"直式排列（推薦）", L"橫式排列" });
        y += S(32);

        add_label(L"色彩主題與毛玻璃外觀：", pad, y + S(4), labelW, S(22), fontBody_);
        cbTheme_ = add_combo(ID_CB_THEME, comboX, y, comboW,
                             { L"跟隨 Windows 系統深淺色", L"淺色圓角毛玻璃", L"深色圓角毛玻璃" });
        y += S(32);

        add_label(L"每頁候選字顯示數量：", pad, y + S(4), labelW, S(22), fontBody_);
        cbPageSize_ = add_combo(ID_CB_PAGESIZE, comboX, y, S(120),
                                { L"5 個", L"6 個", L"7 個", L"8 個", L"9 個" });
        y += S(32);

        chkToast_ = add_check(L"切換中／英模式時顯示圓角浮動提示膠囊", ID_CHK_TOAST, pad, y, contentW, S(24));
        y += S(34);

        // 區塊 2：中英切換與遊戲防吃鍵（WASD 保護）
        add_label(L"中英切換與遊戲相容性（防止遊戲內吃掉 WASD）", pad, y, contentW, S(22), fontSection_);
        y += S(28);

        add_label(L"中／英模式切換熱鍵：", pad, y + S(4), labelW, S(22), fontBody_);
        cbShiftMode_ = add_combo(ID_CB_SHIFT_MODE, comboX, y, comboW,
                                 { L"停用 Shift 切換（僅使用工作列中/英按鈕）",
                                   L"單按 Shift（左／右 Shift 皆可）",
                                   L"僅單按左 Shift",
                                   L"僅單按右 Shift" });
        y += S(32);

        chkGameFull_ = add_check(L"全螢幕遊戲自動切換為英文模式（防止誤攔截 WASD 移動鍵）",
                                 ID_CHK_GAME_FULLSCREEN, pad, y, contentW, S(24));
        y += S(26);

        chkRememberMode_ = add_check(L"跨視窗同步中／英狀態（切英文後進遊戲不會自動跳回中文）",
                                     ID_CHK_REMEMBER_MODE, pad, y, contentW, S(24));
        y += S(26);

        chkDefaultEng_ = add_check(L"新啟動的應用程式預設為英文模式（按一下 Shift 再打中文）",
                                   ID_CHK_DEFAULT_ENG, pad, y, contentW, S(24));
        y += S(34);

        // 區塊 3：智慧輸入與標點輔助
        add_label(L"智慧輸入與快速標點輔助", pad, y, contentW, S(22), fontSection_);
        y += S(26);

        int halfW = (contentW - S(12)) / 2;
        chkQuickPunct_ = add_check(L"啟用 Ctrl + , / . 快速全形標點", ID_CHK_QUICK_PUNCT, pad, y, halfW, S(24));
        chkSmartPunct_ = add_check(L"智慧成對括號與標點輔助", ID_CHK_SMART_PUNCT, pad + halfW + S(12), y, halfW, S(24));
        y += S(26);

        chkAutoComplete_ = add_check(L"智慧詞彙自動補全建議", ID_CHK_AUTOCOMPLETE, pad, y, halfW, S(24));
        chkTypo_ = add_check(L"注音鄰近按鍵容錯糾錯", ID_CHK_TYPO, pad + halfW + S(12), y, halfW, S(24));
        y += S(26);

        chkAutoEng_ = add_check(L"網址／程式碼智慧中英切換", ID_CHK_AUTO_ENG, pad, y, halfW, S(24));
        chkAutoSpace_ = add_check(L"中英文之間自動加入空白", ID_CHK_AUTO_SPACE, pad + halfW + S(12), y, halfW, S(24));
        y += S(34);

        lblStatus_ = add_label(L"提示：在候選字視窗上按滑鼠右鍵或點選右上角 ⚙ 也可隨時開啟此視窗。",
                               pad, y, contentW, S(22), fontBody_, ID_LBL_STATUS);
        y += S(30);

        // 底部操作按鈕列
        int btnH = S(32);
        add_button(L"恢復預設值", ID_BTN_RESET, pad, y, S(102), btnH);
        add_button(L"開啟設定資料夾", ID_BTN_OPEN_DIR, pad + S(110), y, S(124), btnH);
        add_button(L"套用", ID_BTN_APPLY, cw - pad - S(198), y, S(84), btnH);
        add_button(L"儲存並關閉", ID_BTN_SAVE_CLOSE, cw - pad - S(106), y, S(106), btnH, true);

        cfg_ = cedryu::win::load_win_config();
        populate_controls(cfg_);
    }

    void populate_controls(const cedryu::win::WinConfig &c) {
        SendMessageW(cbOrientation_, CB_SETCURSEL, c.vertical_candidate_list ? 0 : 1, 0);
        SendMessageW(cbTheme_, CB_SETCURSEL, std::clamp(c.theme_mode, 0, 2), 0);
        int pageIdx = std::clamp(static_cast<int>(c.candidate_page_size) - 5, 0, 4);
        SendMessageW(cbPageSize_, CB_SETCURSEL, pageIdx, 0);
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
        c.vertical_candidate_list = (SendMessageW(cbOrientation_, CB_GETCURSEL, 0, 0) != 1);
        int tm = static_cast<int>(SendMessageW(cbTheme_, CB_GETCURSEL, 0, 0));
        c.theme_mode = std::clamp(tm, 0, 2);
        int ps = static_cast<int>(SendMessageW(cbPageSize_, CB_GETCURSEL, 0, 0));
        c.candidate_page_size = static_cast<uint32_t>(std::clamp(ps + 5, 5, 9));
        c.show_mode_toast = (SendMessageW(chkToast_, BM_GETCHECK, 0, 0) == BST_CHECKED);

        int sm = static_cast<int>(SendMessageW(cbShiftMode_, CB_GETCURSEL, 0, 0));
        c.shift_toggle_mode = std::clamp(sm, 0, 3);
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

    bool save_and_notify() {
        cfg_ = collect_controls();
        if (!cedryu::win::save_win_config(cfg_)) {
            SetWindowTextW(lblStatus_, L"儲存失敗：無法寫入 %APPDATA%\\CedryuType\\config.ini");
            return false;
        }
        shared_.bump_config_gen();
        SetWindowTextW(lblStatus_, L"已儲存並即時套用至所有開啟中的視窗！");
        return true;
    }

    void on_paint(HWND hwnd) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);

        // 頂部標題橫幅
        RECT banner{ 0, 0, rc.right, S(64) };
        HBRUSH bannerBrush = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(hdc, &banner, bannerBrush);
        DeleteObject(bannerBrush);

        RECT accentLine{ 0, S(62), rc.right, S(64) };
        HBRUSH accentBrush = CreateSolidBrush(RGB(37, 99, 235));
        FillRect(hdc, &accentLine, accentBrush);
        DeleteObject(accentBrush);

        SetBkMode(hdc, TRANSPARENT);
        HFONT old = static_cast<HFONT>(SelectObject(hdc, fontTitle_));
        SetTextColor(hdc, RGB(15, 23, 42));
        RECT titleRc{ S(24), S(10), rc.right - S(24), S(36) };
        DrawTextW(hdc, L"Cedryu Type 輸入法設定", -1, &titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdc, fontBody_);
        SetTextColor(hdc, RGB(100, 116, 139));
        RECT subRc{ S(24), S(36), rc.right - S(24), S(58) };
        DrawTextW(hdc, L"儲存後將自動同步套用至所有開啟中的程式，無須重新啟動或登出", -1, &subRc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(hdc, old);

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
            case WM_CREATE:
                self->on_create(hwnd);
                return 0;
            case WM_PAINT:
                self->on_paint(hwnd);
                return 0;
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLORBTN: {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, RGB(30, 41, 59));
                return reinterpret_cast<LRESULT>(self->bgBrush_);
            }
            case WM_COMMAND: {
                int id = LOWORD(wp);
                if (id == ID_BTN_RESET) {
                    cedryu::win::WinConfig def{};
                    self->populate_controls(def);
                    SetWindowTextW(self->lblStatus_, L"已還原為預設值，請按「套用」或「儲存並關閉」生效。");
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
                PostQuitMessage(0);
                return 0;
            default:
                return DefWindowProcW(hwnd, msg, wp, lp);
        }
    }

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    HFONT fontTitle_ = nullptr;
    HFONT fontSection_ = nullptr;
    HFONT fontBody_ = nullptr;
    HBRUSH bgBrush_ = nullptr;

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
    HWND lblStatus_ = nullptr;

    cedryu::win::WinConfig cfg_{};
    cedryu::win::SharedState shared_;
};

} // namespace

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
    // 單一執行個體：若設定視窗已開啟，直接帶到最上層
    if (HWND existing = FindWindowW(kSettingsWndClass, nullptr)) {
        if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
        SetForegroundWindow(existing);
        return 0;
    }

    enable_per_monitor_dpi();
    INITCOMMONCONTROLSEX icex{};
    icex.dwSize = sizeof(icex);
    icex.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    SettingsApp app(hInst);
    return app.run(nCmdShow);
}
