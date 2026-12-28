/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Lightweight Windows loader bridging Win32 virtual keys & UTF-16
 * directly to the shared cedryu_core.dll ABI.
 */
#ifndef CEDRYU_WINDOWS_CORE_LOADER_HPP
#define CEDRYU_WINDOWS_CORE_LOADER_HPP

#ifndef _WIN32
#error "This header is intended for Windows builds."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#define CEDRYU_NO_PROTOTYPES
#include "../src/cedryu_core.h"

namespace cedryu::win {

struct CandidateItem {
    std::wstring text;
    std::wstring comment;
};

struct KeyResult {
    bool handled = false;
    int32_t cursor_pos = -1;
    int32_t candidate_cursor = 0;
    std::wstring commit_text;
    std::wstring preedit_text;
    std::vector<CandidateItem> candidates;
};

struct RewriteOutput {
    bool ok = false;
    std::wstring status;
    std::wstring output;
};

inline std::wstring utf8_to_utf16(const char *s) {
    if (!s || s[0] == '\0') return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (len <= 1) return {};
    std::wstring out(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), len - 1);
    return out;
}

inline std::string utf16_to_utf8(const wchar_t *s, int len) {
    if (!s || len <= 0) return {};
    int bytes = WideCharToMultiByte(CP_UTF8, 0, s, len, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return {};
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, len, out.data(), bytes, nullptr, nullptr);
    return out;
}

inline int32_t utf8_offset_to_utf16(const char *s, int32_t byte_offset) {
    if (byte_offset < 0) return -1;
    if (!s || byte_offset == 0) return 0;
    size_t max_len = std::strlen(s);
    size_t clamped = static_cast<size_t>(byte_offset);
    if (clamped > max_len) clamped = max_len;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, s, static_cast<int>(clamped), nullptr, 0);
    return wlen >= 0 ? static_cast<int32_t>(wlen) : -1;
}

inline uint32_t map_win_vk(WPARAM vk) {
    switch (vk) {
        case VK_BACK:   return CEDRYU_KEY_BACKSPACE;
        case VK_RETURN: return CEDRYU_KEY_ENTER;
        case VK_TAB:    return CEDRYU_KEY_TAB;
        case VK_SPACE:  return CEDRYU_KEY_SPACE;
        case VK_ESCAPE: return CEDRYU_KEY_ESCAPE;
        case VK_LEFT:   return CEDRYU_KEY_LEFT;
        case VK_RIGHT:  return CEDRYU_KEY_RIGHT;
        case VK_UP:     return CEDRYU_KEY_UP;
        case VK_DOWN:   return CEDRYU_KEY_DOWN;
        case VK_PRIOR:  return CEDRYU_KEY_PAGE_UP;
        case VK_NEXT:   return CEDRYU_KEY_PAGE_DOWN;
        default:        return CEDRYU_KEY_CHAR;
    }
}

class CoreDll {
public:
    ~CoreDll() { unload(); }

    bool load(const std::wstring &dll_path = L"cedryu_core.dll") {
        unload();
        bool has_dir = dll_path.find_first_of(L"\\/") != std::wstring::npos;
        if (has_dir) {
            mod_ = LoadLibraryExW(dll_path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        } else {
            mod_ = LoadLibraryW(dll_path.c_str());
        }
        if (!mod_) return false;

        set_config_ = reinterpret_cast<FnSetConfig>(GetProcAddress(mod_, "cedryu_set_config"));
        reload_data_ = reinterpret_cast<FnReload>(GetProcAddress(mod_, "cedryu_reload_user_data"));
        session_new_ = reinterpret_cast<FnNew>(GetProcAddress(mod_, "cedryu_session_new"));
        session_free_ = reinterpret_cast<FnFree>(GetProcAddress(mod_, "cedryu_session_free"));
        session_reset_ = reinterpret_cast<FnReset>(GetProcAddress(mod_, "cedryu_session_reset"));
        set_surrounding_ = reinterpret_cast<FnSetSurrounding>(GetProcAddress(mod_, "cedryu_session_set_surrounding"));
        set_app_ = reinterpret_cast<FnSetApp>(GetProcAddress(mod_, "cedryu_session_set_app"));
        process_key_ = reinterpret_cast<FnProcessKey>(GetProcAddress(mod_, "cedryu_process_key"));
        select_cand_ = reinterpret_cast<FnSelectCand>(GetProcAddress(mod_, "cedryu_select_candidate"));
        output_free_ = reinterpret_cast<FnOutputFree>(GetProcAddress(mod_, "cedryu_output_free"));
        rewrite_text_ = reinterpret_cast<FnRewriteText>(GetProcAddress(mod_, "cedryu_rewrite_text"));
        string_free_ = reinterpret_cast<FnStringFree>(GetProcAddress(mod_, "cedryu_string_free"));

        if (!set_config_ || !reload_data_ || !session_new_ || !session_free_ ||
            !session_reset_ || !process_key_ || !select_cand_ || !output_free_) {
            unload();
            return false;
        }
        return true;
    }

    void unload() {
        set_surrounding_ = nullptr;
        set_app_ = nullptr;
        rewrite_text_ = nullptr;
        string_free_ = nullptr;
        if (mod_) {
            FreeLibrary(mod_);
            mod_ = nullptr;
        }
    }

    bool is_loaded() const { return mod_ != nullptr; }

    void set_config(const CedryuRuntimeConfig &cfg) const {
        if (set_config_) set_config_(cfg);
    }

    void reload_user_data() const {
        if (reload_data_) reload_data_();
    }

    CedryuSession *new_session() const {
        return session_new_ ? session_new_() : nullptr;
    }

    void free_session(CedryuSession *s) const {
        if (session_free_ && s) session_free_(s);
    }

    void reset_session(CedryuSession *s) const {
        if (session_reset_ && s) session_reset_(s);
    }

    bool has_surrounding_api() const { return set_surrounding_ != nullptr; }

    void set_surrounding(CedryuSession *s, const std::string &before_utf8) const {
        if (set_surrounding_ && s) set_surrounding_(s, before_utf8.c_str());
    }

    void set_app(CedryuSession *s, const std::string &app_utf8) const {
        if (set_app_ && s) set_app_(s, app_utf8.c_str());
    }

    KeyResult process_key(CedryuSession *s, uint32_t kind, uint32_t codepoint, bool ctrl) const {
        if (!process_key_ || !output_free_ || !s) return {};
        return convert_and_free(process_key_(s, kind, codepoint, ctrl));
    }

    KeyResult select_candidate(CedryuSession *s, size_t local_idx) const {
        if (!select_cand_ || !output_free_ || !s) return {};
        return convert_and_free(select_cand_(s, local_idx));
    }

    RewriteOutput rewrite_text(CedryuSession *s, uint32_t mode, const std::wstring &input) const {
        RewriteOutput out;
        if (!rewrite_text_ || !string_free_) {
            out.status = L"核心版本過舊，請重新安裝最新版。";
            return out;
        }
        std::string utf8 = utf16_to_utf8(input.c_str(), static_cast<int>(input.size()));
        char *raw = rewrite_text_(s, mode, utf8.c_str());
        if (!raw) {
            out.status = L"語氣潤飾失敗。";
            return out;
        }
        std::string payload(raw);
        string_free_(raw);
        auto sep = payload.find('');
        if (sep == std::string::npos) {
            out.status = utf8_to_utf16(payload.c_str());
            return out;
        }
        std::string st = payload.substr(0, sep);
        std::string res = payload.substr(sep + 1);
        out.status = utf8_to_utf16(st.c_str());
        out.output = utf8_to_utf16(res.c_str());
        out.ok = !out.output.empty();
        return out;
    }

private:
    using FnSetConfig = void (*)(CedryuRuntimeConfig);
    using FnReload = void (*)();
    using FnNew = CedryuSession *(*)();
    using FnFree = void (*)(CedryuSession *);
    using FnReset = void (*)(CedryuSession *);
    using FnSetSurrounding = void (*)(CedryuSession *, const char *);
    using FnSetApp = void (*)(CedryuSession *, const char *);
    using FnProcessKey = CedryuOutput *(*)(CedryuSession *, uint32_t, uint32_t, bool);
    using FnSelectCand = CedryuOutput *(*)(CedryuSession *, size_t);
    using FnOutputFree = void (*)(CedryuOutput *);
    using FnRewriteText = char *(*)(CedryuSession *, uint32_t, const char *);
    using FnStringFree = void (*)(char *);

    KeyResult convert_and_free(CedryuOutput *raw) const {
        KeyResult res;
        if (!raw) return res;
        res.handled = raw->handled;
        res.candidate_cursor = raw->candidate_cursor;
        res.commit_text = utf8_to_utf16(raw->commit_text);
        res.preedit_text = utf8_to_utf16(raw->preedit_text);
        res.cursor_pos = utf8_offset_to_utf16(raw->preedit_text, raw->cursor_pos);
        if (raw->candidates && raw->candidate_count > 0) {
            res.candidates.reserve(raw->candidate_count);
            for (size_t i = 0; i < raw->candidate_count; ++i) {
                std::wstring line = utf8_to_utf16(raw->candidates[i]);
                auto tab = line.find(L'\t');
                if (tab != std::wstring::npos) {
                    res.candidates.push_back({line.substr(0, tab), line.substr(tab + 1)});
                } else {
                    res.candidates.push_back({std::move(line), {}});
                }
            }
        }
        output_free_(raw);
        return res;
    }

    HMODULE mod_ = nullptr;
    FnSetConfig set_config_ = nullptr;
    FnReload reload_data_ = nullptr;
    FnNew session_new_ = nullptr;
    FnFree session_free_ = nullptr;
    FnReset session_reset_ = nullptr;
    FnSetSurrounding set_surrounding_ = nullptr;
    FnSetApp set_app_ = nullptr;
    FnProcessKey process_key_ = nullptr;
    FnSelectCand select_cand_ = nullptr;
    FnOutputFree output_free_ = nullptr;
    FnRewriteText rewrite_text_ = nullptr;
    FnStringFree string_free_ = nullptr;
};

} // namespace cedryu::win
#endif
