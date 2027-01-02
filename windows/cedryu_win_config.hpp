/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Shared Windows configuration & cross-process live state sync.
 */
#pragma once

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

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>

namespace cedryu::win {

struct WinConfig {
    // 核心引擎設定（對應 CedryuRuntimeConfig）
    bool vertical_candidate_list = true;
    bool auto_switch_english = true;
    bool enable_autocomplete = true;
    bool enable_typo_correction = true;
    bool smart_punctuation = true;
    bool smart_helpers = true;
    bool auto_space_zh_en = false;
    bool enable_quick_punctuation = true;
    uint32_t candidate_page_size = 9;
    uint32_t feedback_threshold = 2;
    bool enable_japanese = true;

    // Windows 前端外觀與遊戲防吃鍵設定
    int theme_mode = 0;                 // 0=跟隨系統, 1=淺色毛玻璃, 2=深色毛玻璃
    int shift_toggle_mode = 1;          // 1=左右Shift皆可, 2=僅左Shift, 3=僅右Shift, 0=停用
    bool default_english_mode = false;  // 新視窗預設英文模式
    bool remember_mode_across_apps = true; // 跨視窗記住中/英狀態
    bool game_fullscreen_english = true;   // 全螢幕遊戲自動切換英文（防吃 WASD）
    bool show_mode_toast = true;        // 切換中/英時顯示圓角毛玻璃浮動提示

    // 自動更新設定（僅 cedryu-settings.exe 使用，cedryu_tsf.dll 絕不聯網）
    bool auto_check_updates = true;     // 開啟設定視窗時每 24 小時自動檢查更新
    int64_t last_update_check_unix = 0; // 上次檢查更新的 Unix 秒數
};

inline std::wstring get_config_dir() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, static_cast<DWORD>(std::size(buf)));
    if (n > 0 && n < std::size(buf)) {
        return std::wstring(buf, n) + L"\\CedryuType";
    }
    n = GetEnvironmentVariableW(L"USERPROFILE", buf, static_cast<DWORD>(std::size(buf)));
    if (n > 0 && n < std::size(buf)) {
        return std::wstring(buf, n) + L"\\.cedryu-type";
    }
    return L".";
}

inline std::wstring get_config_path() {
    return get_config_dir() + L"\\config.ini";
}

inline void ensure_directory_recursive(const std::wstring &dir) {
    if (dir.empty()) return;
    std::wstring acc;
    for (size_t i = 0; i < dir.size(); ++i) {
        wchar_t ch = dir[i];
        if ((ch == L'\\' || ch == L'/') && acc.size() > 2) {
            CreateDirectoryW(acc.c_str(), nullptr);
        }
        acc.push_back(ch);
    }
    CreateDirectoryW(acc.c_str(), nullptr);
}

inline std::string trim_ascii(std::string s) {
    auto notSpace = [](unsigned char c) { return c != ' ' && c != '\t' && c != '\r' && c != '\n'; };
    auto b = std::find_if(s.begin(), s.end(), notSpace);
    if (b == s.end()) return {};
    auto e = std::find_if(s.rbegin(), s.rend(), notSpace).base();
    return std::string(b, e);
}

inline bool parse_bool_val(const std::string &v, bool fallback) {
    if (v == "True" || v == "true" || v == "1" || v == "yes" || v == "on") return true;
    if (v == "False" || v == "false" || v == "0" || v == "no" || v == "off") return false;
    return fallback;
}

inline int parse_int_val(const std::string &v, int fallback, int lo, int hi) {
    if (v.empty()) return fallback;
    char *endp = nullptr;
    long n = std::strtol(v.c_str(), &endp, 10);
    if (endp == v.c_str()) return fallback;
    if (n < lo) n = lo;
    if (n > hi) n = hi;
    return static_cast<int>(n);
}

inline int64_t parse_int64_val(const std::string &v, int64_t fallback) {
    if (v.empty()) return fallback;
    char *endp = nullptr;
    long long n = std::strtoll(v.c_str(), &endp, 10);
    if (endp == v.c_str() || n < 0) return fallback;
    return static_cast<int64_t>(n);
}

inline WinConfig load_win_config(const std::wstring &path = get_config_path()) {
    WinConfig cfg{};
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return cfg;

    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(hf, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 65536) {
        CloseHandle(hf);
        return cfg;
    }

    std::string content(static_cast<size_t>(sz.QuadPart), '\0');
    DWORD readBytes = 0;
    bool ok = ReadFile(hf, content.data(), static_cast<DWORD>(content.size()), &readBytes, nullptr) != FALSE;
    CloseHandle(hf);
    if (!ok) return cfg;
    content.resize(readBytes);

    // 略過 UTF-8 BOM
    if (content.size() >= 3 &&
        static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB &&
        static_cast<unsigned char>(content[2]) == 0xBF) {
        content.erase(0, 3);
    }

    size_t pos = 0;
    while (pos < content.size()) {
        size_t nl = content.find('\n', pos);
        std::string line = trim_ascii(content.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
        pos = (nl == std::string::npos) ? content.size() : nl + 1;
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;

        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim_ascii(line.substr(0, eq));
        std::string val = trim_ascii(line.substr(eq + 1));

        if (key == "VerticalCandidateList") cfg.vertical_candidate_list = parse_bool_val(val, cfg.vertical_candidate_list);
        else if (key == "AutoSwitchEnglish") cfg.auto_switch_english = parse_bool_val(val, cfg.auto_switch_english);
        else if (key == "EnableAutocomplete") cfg.enable_autocomplete = parse_bool_val(val, cfg.enable_autocomplete);
        else if (key == "EnableTypoCorrection") cfg.enable_typo_correction = parse_bool_val(val, cfg.enable_typo_correction);
        else if (key == "SmartPunctuation") cfg.smart_punctuation = parse_bool_val(val, cfg.smart_punctuation);
        else if (key == "SmartHelpers") cfg.smart_helpers = parse_bool_val(val, cfg.smart_helpers);
        else if (key == "AutoSpaceZhEn") cfg.auto_space_zh_en = parse_bool_val(val, cfg.auto_space_zh_en);
        else if (key == "EnableQuickPunctuation") cfg.enable_quick_punctuation = parse_bool_val(val, cfg.enable_quick_punctuation);
        else if (key == "CandidatePageSize") cfg.candidate_page_size = static_cast<uint32_t>(parse_int_val(val, 9, 5, 9));
        else if (key == "FeedbackThreshold") cfg.feedback_threshold = static_cast<uint32_t>(parse_int_val(val, 2, 1, 10));
        else if (key == "LanguageMode") {
            std::string m = val;
            for (char &c : m) { if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a'); }
            cfg.enable_japanese = !(m == "bilingual" || m == "zh-en" || m == "zh_en" || m == "2");
        }
        else if (key == "EnableJapanese") cfg.enable_japanese = parse_bool_val(val, cfg.enable_japanese);
        else if (key == "ThemeMode") cfg.theme_mode = parse_int_val(val, 0, 0, 2);
        else if (key == "ShiftToggleMode") cfg.shift_toggle_mode = parse_int_val(val, 1, 0, 3);
        else if (key == "DefaultEnglishMode") cfg.default_english_mode = parse_bool_val(val, cfg.default_english_mode);
        else if (key == "RememberModeAcrossApps") cfg.remember_mode_across_apps = parse_bool_val(val, cfg.remember_mode_across_apps);
        else if (key == "GameFullscreenEnglish") cfg.game_fullscreen_english = parse_bool_val(val, cfg.game_fullscreen_english);
        else if (key == "ShowModeToast") cfg.show_mode_toast = parse_bool_val(val, cfg.show_mode_toast);
        else if (key == "AutoCheckUpdates") cfg.auto_check_updates = parse_bool_val(val, cfg.auto_check_updates);
        else if (key == "LastUpdateCheckUnix") cfg.last_update_check_unix = parse_int64_val(val, cfg.last_update_check_unix);
    }
    return cfg;
}

inline bool save_win_config(const WinConfig &cfg, const std::wstring &path = get_config_path()) {
    auto sep = path.find_last_of(L"\\/");
    if (sep != std::wstring::npos) {
        ensure_directory_recursive(path.substr(0, sep));
    }

    auto bstr = [](bool b) { return b ? "True" : "False"; };
    char buf[2560]{};
    int len = std::snprintf(
        buf, sizeof(buf),
        "# Cedryu Type Windows 設定檔（由 cedryu-settings.exe 自動維護）\r\n"
        "VerticalCandidateList=%s\r\n"
        "CandidatePageSize=%u\r\n"
        "ThemeMode=%d\r\n"
        "ShowModeToast=%s\r\n"
        "ShiftToggleMode=%d\r\n"
        "GameFullscreenEnglish=%s\r\n"
        "RememberModeAcrossApps=%s\r\n"
        "DefaultEnglishMode=%s\r\n"
        "EnableQuickPunctuation=%s\r\n"
        "SmartPunctuation=%s\r\n"
        "SmartHelpers=%s\r\n"
        "EnableAutocomplete=%s\r\n"
        "EnableTypoCorrection=%s\r\n"
        "AutoSwitchEnglish=%s\r\n"
        "AutoSpaceZhEn=%s\r\n"
        "FeedbackThreshold=%u\r\n"
        "LanguageMode=%s\r\n"
        "AutoCheckUpdates=%s\r\n"
        "LastUpdateCheckUnix=%lld\r\n",
        bstr(cfg.vertical_candidate_list),
        cfg.candidate_page_size,
        cfg.theme_mode,
        bstr(cfg.show_mode_toast),
        cfg.shift_toggle_mode,
        bstr(cfg.game_fullscreen_english),
        bstr(cfg.remember_mode_across_apps),
        bstr(cfg.default_english_mode),
        bstr(cfg.enable_quick_punctuation),
        bstr(cfg.smart_punctuation),
        bstr(cfg.smart_helpers),
        bstr(cfg.enable_autocomplete),
        bstr(cfg.enable_typo_correction),
        bstr(cfg.auto_switch_english),
        bstr(cfg.auto_space_zh_en),
        cfg.feedback_threshold,
        cfg.enable_japanese ? "Trilingual" : "Bilingual",
        bstr(cfg.auto_check_updates),
        static_cast<long long>(cfg.last_update_check_unix));
    if (len <= 0) return false;

    HANDLE hf = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                            nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(hf, buf, static_cast<DWORD>(len), &written, nullptr) != FALSE &&
              written == static_cast<DWORD>(len);
    CloseHandle(hf);
    return ok;
}

inline uint64_t get_config_mtime(const std::wstring &path = get_config_path()) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return 0;
    return (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
           static_cast<uint64_t>(fad.ftLastWriteTime.dwLowDateTime);
}

inline bool is_system_dark_mode() {
    HKEY hk = nullptr;
    DWORD light = 1;
    DWORD sz = sizeof(light);
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &hk) == ERROR_SUCCESS) {
        RegQueryValueExW(hk, L"AppsUseLightTheme", nullptr, nullptr,
                         reinterpret_cast<LPBYTE>(&light), &sz);
        RegCloseKey(hk);
    }
    return light == 0;
}

inline bool resolve_dark_mode(int theme_mode) {
    if (theme_mode == 1) return false;
    if (theme_mode == 2) return true;
    return is_system_dark_mode();
}

struct SharedImeBlock {
    volatile LONG magic;
    volatile LONG config_gen;
    volatile LONG english_mode; // -1 = 未初始化, 0 = 中文, 1 = 英文
};

class SharedState {
public:
    SharedState() {
        hmap_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                   0, sizeof(SharedImeBlock),
                                   L"Local\\CedryuTypeSharedState_v1");
        if (hmap_) {
            bool newlyCreated = (GetLastError() != ERROR_ALREADY_EXISTS);
            view_ = static_cast<SharedImeBlock *>(
                MapViewOfFile(hmap_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedImeBlock)));
            if (view_ && (newlyCreated || InterlockedCompareExchange(&view_->magic, 0x43454452, 0) == 0)) {
                InterlockedExchange(&view_->config_gen, 1);
                InterlockedExchange(&view_->english_mode, -1);
                InterlockedExchange(&view_->magic, 0x43454452);
            }
        }
    }

    ~SharedState() {
        if (view_) UnmapViewOfFile(view_);
        if (hmap_) CloseHandle(hmap_);
    }

    SharedState(const SharedState &) = delete;
    SharedState &operator=(const SharedState &) = delete;

    LONG config_gen() const {
        return view_ ? InterlockedCompareExchange(const_cast<volatile LONG *>(&view_->config_gen), 0, 0) : 0;
    }

    void bump_config_gen() {
        if (view_) InterlockedIncrement(&view_->config_gen);
    }

    bool get_english_mode(bool fallback) const {
        if (!view_) return fallback;
        LONG v = InterlockedCompareExchange(const_cast<volatile LONG *>(&view_->english_mode), 0, 0);
        if (v < 0) return fallback;
        return v != 0;
    }

    void set_english_mode(bool eng) {
        if (view_) InterlockedExchange(&view_->english_mode, eng ? 1 : 0);
    }

private:
    HANDLE hmap_ = nullptr;
    SharedImeBlock *view_ = nullptr;
};

} // namespace cedryu::win
