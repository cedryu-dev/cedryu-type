/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Native Windows Text Services Framework (TSF) frontend wrapping cedryu_core.dll.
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
#include <msctf.h>
#include <ctffunc.h>
#include <objbase.h>
#include <olectl.h>

#include <algorithm>
#include <atomic>
#include <cwchar>
#include <string>
#include <vector>

#include "cedryu_core_loader.hpp"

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
static const wchar_t *kLayoutTipStr =
    L"0x0404:{569294EB-15D8-493F-BEE1-9E86DAE835DE}{5F17E3B2-DD0E-431D-BD86-2BD141664307}";

HINSTANCE g_hInst = nullptr;
std::atomic<LONG> g_dllRefs{0};
std::atomic<bool> g_candClassRegistered{false};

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

class ICandidateClickHandler {
public:
    virtual ~ICandidateClickHandler() = default;
    virtual void on_candidate_clicked(size_t index) = 0;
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

    void show(const RECT &anchor, const std::vector<cedryu::win::CandidateItem> &items, int32_t cursor) {
        if (items.empty()) {
            hide();
            return;
        }
        if (!ensure_window()) return;

        items_ = items;
        cursor_ = std::max(0, std::min(static_cast<int>(cursor), static_cast<int>(items_.size()) - 1));
        ensure_font();

        HDC hdc = GetDC(hwnd_);
        HFONT oldFont = font_ ? static_cast<HFONT>(SelectObject(hdc, font_)) : nullptr;

        int padX = scale(12);
        int padY = scale(6);
        int gapCol = scale(18);
        int maxRowW = scale(180);
        int lineH = scale(28);

        for (size_t i = 0; i < items_.size(); ++i) {
            std::wstring left = std::to_wstring(i + 1) + L". " + items_[i].text;
            SIZE szL{};
            GetTextExtentPoint32W(hdc, left.c_str(), static_cast<int>(left.size()), &szL);
            int rowW = szL.cx;
            if (!items_[i].comment.empty()) {
                SIZE szR{};
                GetTextExtentPoint32W(hdc, items_[i].comment.c_str(),
                                      static_cast<int>(items_[i].comment.size()), &szR);
                rowW += gapCol + szR.cx;
            }
            if (szL.cy + scale(10) > lineH) lineH = szL.cy + scale(10);
            if (rowW > maxRowW) maxRowW = rowW;
        }

        if (oldFont) SelectObject(hdc, oldFont);
        ReleaseDC(hwnd_, hdc);

        row_h_ = lineH;
        pad_y_ = padY;
        int w = std::min(maxRowW + padX * 2, scale(520));
        int h = padY * 2 + row_h_ * static_cast<int>(items_.size());

        int x = anchor.left;
        int y = anchor.bottom + scale(4);

        POINT pt{ anchor.left, anchor.bottom };
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            if (x + w > mi.rcWork.right) x = mi.rcWork.right - w - scale(4);
            if (x < mi.rcWork.left) x = mi.rcWork.left + scale(4);
            if (y + h > mi.rcWork.bottom) {
                int above = anchor.top - h - scale(4);
                y = above >= mi.rcWork.top ? above : (mi.rcWork.bottom - h - scale(4));
            }
            if (y < mi.rcWork.top) y = mi.rcWork.top + scale(4);
        }

        SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void hide() {
        if (hwnd_ && IsWindowVisible(hwnd_)) {
            ShowWindow(hwnd_, SW_HIDE);
        }
        items_.clear();
    }

    void destroy() {
        if (hwnd_) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
        if (font_) {
            DeleteObject(font_);
            font_ = nullptr;
        }
    }

private:
    static bool ensure_class() {
        if (g_candClassRegistered.load()) return true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = g_hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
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
            0, 0, 100, 100,
            nullptr, nullptr, g_hInst, this);
        if (hwnd_) {
            dpi_ = get_window_dpi_safe(hwnd_);
        }
        return hwnd_ != nullptr;
    }

    void ensure_font() {
        UINT curDpi = get_window_dpi_safe(hwnd_);
        if (font_ && curDpi == dpi_) return;
        dpi_ = curDpi;
        if (font_) DeleteObject(font_);
        int height = -MulDiv(11, static_cast<int>(dpi_), 96);
        font_ = CreateFontW(height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                            L"Microsoft JhengHei UI");
    }

    int scale(int px) const {
        return MulDiv(px, static_cast<int>(dpi_), 96);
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
            case WM_PAINT:
                self->on_paint(hwnd);
                return 0;
            case WM_LBUTTONDOWN: {
                int y = GET_Y_LPARAM(lp);
                if (self->row_h_ > 0 && self->handler_) {
                    int idx = (y - self->pad_y_) / self->row_h_;
                    if (idx >= 0 && static_cast<size_t>(idx) < self->items_.size()) {
                        self->handler_->on_candidate_clicked(static_cast<size_t>(idx));
                    }
                }
                return 0;
            }
            default:
                return DefWindowProcW(hwnd, msg, wp, lp);
        }
    }

    void on_paint(HWND hwnd) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);

        HBRUSH bgBrush = CreateSolidBrush(RGB(250, 250, 252));
        HBRUSH borderBrush = CreateSolidBrush(RGB(200, 205, 214));
        HBRUSH selBrush = CreateSolidBrush(RGB(224, 236, 255));
        HBRUSH barBrush = CreateSolidBrush(RGB(37, 99, 235));

        FillRect(hdc, &rc, bgBrush);
        FrameRect(hdc, &rc, borderBrush);

        SetBkMode(hdc, TRANSPARENT);
        HFONT oldFont = font_ ? static_cast<HFONT>(SelectObject(hdc, font_)) : nullptr;

        int padX = scale(12);
        for (size_t i = 0; i < items_.size(); ++i) {
            RECT rowRc{ scale(4), pad_y_ + static_cast<int>(i) * row_h_,
                        rc.right - scale(4), pad_y_ + static_cast<int>(i + 1) * row_h_ };
            bool selected = static_cast<int>(i) == cursor_;
            if (selected) {
                FillRect(hdc, &rowRc, selBrush);
                RECT accent{ rowRc.left, rowRc.top + scale(4),
                             rowRc.left + scale(3), rowRc.bottom - scale(4) };
                FillRect(hdc, &accent, barBrush);
            }

            std::wstring left = std::to_wstring(i + 1) + L". " + items_[i].text;
            RECT textRc{ rowRc.left + padX, rowRc.top, rowRc.right - padX, rowRc.bottom };
            SetTextColor(hdc, selected ? RGB(17, 24, 39) : RGB(45, 55, 72));
            DrawTextW(hdc, left.c_str(), static_cast<int>(left.size()), &textRc,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            if (!items_[i].comment.empty()) {
                SetTextColor(hdc, selected ? RGB(59, 91, 152) : RGB(120, 130, 145));
                DrawTextW(hdc, items_[i].comment.c_str(), static_cast<int>(items_[i].comment.size()),
                          &textRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }

        if (oldFont) SelectObject(hdc, oldFont);
        DeleteObject(barBrush);
        DeleteObject(selBrush);
        DeleteObject(borderBrush);
        DeleteObject(bgBrush);
        EndPaint(hwnd, &ps);
    }

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
    int row_h_ = 28;
    int pad_y_ = 6;
    int cursor_ = 0;
    ICandidateClickHandler *handler_ = nullptr;
    std::vector<cedryu::win::CandidateItem> items_;
};

class CedryuTextService final
    : public ITfTextInputProcessorEx
    , public ITfKeyEventSink
    , public ITfCompositionSink
    , public ITfThreadMgrEventSink
    , public ICandidateClickHandler {
public:
    CedryuTextService() : ref_count_(1) {
        g_dllRefs.fetch_add(1);
        cand_wnd_.set_click_handler(this);
    }

    ~CedryuTextService() override {
        cleanup();
        g_dllRefs.fetch_sub(1);
    }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        *ppvObj = nullptr;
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
        } else {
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

        init_core();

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
        return S_OK;
    }

    STDMETHODIMP Deactivate() override {
        cleanup();
        return S_OK;
    }

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL /*fForeground*/) override {
        return S_OK;
    }

    STDMETHODIMP OnTestKeyDown(ITfContext * /*pic*/, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override {
        if (!pfEaten) return E_INVALIDARG;
        *pfEaten = FALSE;
        if (!core_.is_loaded() || !session_) return S_OK;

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

        uint32_t kind = 0, cp = 0;
        bool ctrl = false;
        if (!classify_key(wParam, lParam, false, kind, cp, ctrl)) {
            return S_OK;
        }

        cedryu::win::KeyResult res = core_.process_key(session_, kind, cp, ctrl);
        if (!res.handled) {
            return S_OK;
        }
        *pfEaten = TRUE;
        apply_result(pic, std::move(res));
        return S_OK;
    }

    STDMETHODIMP OnTestKeyUp(ITfContext * /*pic*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL *pfEaten) override {
        if (pfEaten) *pfEaten = FALSE;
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

    STDMETHODIMP OnSetFocus(ITfDocumentMgr * /*pdimFocus*/, ITfDocumentMgr *pdimPrevFocus) override {
        if (pdimPrevFocus && composing_) {
            cand_wnd_.hide();
            if (core_.is_loaded() && session_) {
                core_.reset_session(session_);
            }
            composing_ = false;
        }
        return S_OK;
    }

    // ICandidateClickHandler
    void on_candidate_clicked(size_t index) override {
        if (!thread_mgr_ || !core_.is_loaded() || !session_) return;
        ITfDocumentMgr *dm = nullptr;
        if (FAILED(thread_mgr_->GetFocus(&dm)) || !dm) return;
        ITfContext *pic = nullptr;
        if (SUCCEEDED(dm->GetTop(&pic)) && pic) {
            cedryu::win::KeyResult res = core_.select_candidate(session_, index);
            if (res.handled) {
                apply_result(pic, std::move(res));
            }
            pic->Release();
        }
        dm->Release();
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

        CedryuRuntimeConfig cfg{};
        cfg.vertical_candidate_list = true;
        cfg.auto_switch_english = true;
        cfg.enable_autocomplete = true;
        cfg.enable_typo_correction = true;
        cfg.smart_punctuation = true;
        cfg.smart_helpers = true;
        cfg.auto_space_zh_en = true;
        cfg.enable_quick_punctuation = true;
        cfg.candidate_page_size = 9;
        cfg.feedback_threshold = 2;
        core_.set_config(cfg);

        session_ = core_.new_session();
    }

    void cleanup() {
        cand_wnd_.hide();
        cand_wnd_.destroy();

        if (composition_) {
            composition_->Release();
            composition_ = nullptr;
        }
        composing_ = false;

        if (thread_mgr_) {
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
        UINT flags = is_test ? 4u : 0u; // 測試階段不修改 dead-key 狀態
        int rc = ToUnicode(static_cast<UINT>(vk), sc, ks, buf, 4, flags);
        if (rc == 1 && buf[0] >= 0x20 && buf[0] != 0x7F) {
            if (ctrl) {
                // 只攔截核心支援的快速標點，避免誤吞 Ctrl+- / Ctrl+= 等縮放快捷鍵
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

    void apply_result(ITfContext *pic, cedryu::win::KeyResult res) {
        auto *session = new EditSession(this, pic, std::move(res));
        HRESULT hrSession = S_OK;
        pic->RequestEditSession(client_id_, session, TF_ES_SYNC | TF_ES_READWRITE, &hrSession);
        session->Release();
    }

    void do_edit_session(TfEditCookie ec, ITfContext *pic, const cedryu::win::KeyResult &res) {
        // 1. 若有要送出的文字，先取代既有組字區並結束組字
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

        // 2. 更新組字區文字與游標，並取得畫面座標以對齊候選字窗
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

        // 3. 顯示或隱藏直式候選字窗
        if (!res.candidates.empty()) {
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
    ITfComposition *composition_ = nullptr;
    bool composing_ = false;

    cedryu::win::CoreDll core_;
    CedryuSession *session_ = nullptr;
    CandidateWindow cand_wnd_;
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
        fn(kLayoutTipStr, install ? 0u : 1u); // 1 = ILOT_UNINSTALL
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
