/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Self-contained updater for cedryu-settings.exe ONLY (never linked into cedryu_tsf.dll).
 * Features:
 *   - Strict HTTPS + GitHub host allowlist with manual redirect validation
 *   - Minimal recursive-descent JSON parser for GitHub Releases API
 *   - Mandatory SHA-256 verification via Windows BCrypt (SHA256SUMS.txt or asset digest)
 *   - Atomic .part download to %TEMP%\CedryuTypeUpdate with cancel support
 *   - Elevated silent Inno Setup launch (/SILENT /NORESTART)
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
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "cedryu_win_config.hpp"

#ifndef CEDRYU_VER_MAJOR
#define CEDRYU_VER_MAJOR 0
#endif
#ifndef CEDRYU_VER_MINOR
#define CEDRYU_VER_MINOR 7
#endif
#ifndef CEDRYU_VER_PATCH
#define CEDRYU_VER_PATCH 0
#endif

namespace cedryu::updater {

inline constexpr wchar_t kRepoReleasesApiUrl[] =
    L"https://api.github.com/repos/cedryu-dev/cedryu-type/releases/latest";
inline constexpr wchar_t kRepoReleasesPageUrl[] =
    L"https://github.com/cedryu-dev/cedryu-type/releases";
inline constexpr const char *kInstallerAssetName = "cedryu-type-setup-x64.exe";
inline constexpr const char *kSumsAssetName = "SHA256SUMS.txt";
inline constexpr uint64_t kMaxApiBytes = 2ULL * 1024ULL * 1024ULL;
inline constexpr uint64_t kMaxInstallerBytes = 100ULL * 1024ULL * 1024ULL;
inline constexpr uint64_t kMinInstallerBytes = 100ULL * 1024ULL;

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool prerelease = false;
};

inline SemVer current_version() {
    return SemVer{ CEDRYU_VER_MAJOR, CEDRYU_VER_MINOR, CEDRYU_VER_PATCH, false };
}

inline std::wstring format_version(const SemVer &v) {
    return L"v" + std::to_wstring(v.major) + L"." +
           std::to_wstring(v.minor) + L"." + std::to_wstring(v.patch);
}

inline int64_t current_unix_seconds() {
    auto now = std::chrono::system_clock::now().time_since_epoch();
    return static_cast<int64_t>(std::chrono::duration_cast<std::chrono::seconds>(now).count());
}

inline std::wstring utf8_to_wide(const std::string &s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

inline std::string wide_to_ascii_lower(const std::wstring &s) {
    std::string out;
    out.reserve(s.size());
    for (wchar_t ch : s) {
        if (ch > 0x7F) return {};
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        out.push_back(static_cast<char>(ch));
    }
    return out;
}

inline std::string ascii_lower(std::string s) {
    for (char &c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

inline std::string ascii_upper(std::string s) {
    for (char &c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

inline bool is_hex64(const std::string &s) {
    if (s.size() != 64) return false;
    for (char c : s) {
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!ok) return false;
    }
    return true;
}

inline std::wstring normalize_crlf(const std::wstring &s) {
    std::wstring out;
    out.reserve(s.size() + 32);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\r') {
            out.push_back(L'\r');
            out.push_back(L'\n');
            if (i + 1 < s.size() && s[i + 1] == L'\n') ++i;
        } else if (s[i] == L'\n') {
            out.push_back(L'\r');
            out.push_back(L'\n');
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

inline bool parse_semver(const std::string &raw, SemVer &out) {
    size_t i = 0;
    while (i < raw.size() && (raw[i] == ' ' || raw[i] == '\t' || raw[i] == '\r' || raw[i] == '\n')) ++i;
    if (i < raw.size() && (raw[i] == 'v' || raw[i] == 'V')) ++i;
    int parts[3]{};
    for (int p = 0; p < 3; ++p) {
        if (i >= raw.size() || raw[i] < '0' || raw[i] > '9') return false;
        long long val = 0;
        while (i < raw.size() && raw[i] >= '0' && raw[i] <= '9') {
            val = val * 10 + (raw[i] - '0');
            if (val > 1000000) return false;
            ++i;
        }
        parts[p] = static_cast<int>(val);
        if (p < 2) {
            if (i >= raw.size() || raw[i] != '.') return false;
            ++i;
        }
    }
    bool pre = (i < raw.size() && raw[i] == '-');
    out = SemVer{ parts[0], parts[1], parts[2], pre };
    return true;
}

inline bool is_newer_version(const SemVer &remote, const SemVer &local) {
    if (remote.prerelease) return false;
    if (remote.major != local.major) return remote.major > local.major;
    if (remote.minor != local.minor) return remote.minor > local.minor;
    return remote.patch > local.patch;
}

struct ParsedUrl {
    std::wstring host;
    std::wstring target; // path + query
};

inline bool parse_allowed_github_url(const std::wstring &url, bool apiOnly, ParsedUrl &out) {
    out = ParsedUrl{};
    if (url.empty() || url.size() > 8192) return false;

    size_t cap = url.size() + 1;
    std::wstring host(cap, L'\0');
    std::wstring path(cap, L'\0');
    std::wstring extra(cap, L'\0');
    std::wstring user(cap, L'\0');
    std::wstring pass(cap, L'\0');

    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host.data();
    uc.dwHostNameLength = static_cast<DWORD>(cap);
    uc.lpszUrlPath = path.data();
    uc.dwUrlPathLength = static_cast<DWORD>(cap);
    uc.lpszExtraInfo = extra.data();
    uc.dwExtraInfoLength = static_cast<DWORD>(cap);
    uc.lpszUserName = user.data();
    uc.dwUserNameLength = static_cast<DWORD>(cap);
    uc.lpszPassword = pass.data();
    uc.dwPasswordLength = static_cast<DWORD>(cap);

    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) return false;
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) return false;
    if (uc.nPort != INTERNET_DEFAULT_HTTPS_PORT) return false;
    if (uc.dwUserNameLength > 0 || uc.dwPasswordLength > 0) return false;
    if (uc.dwHostNameLength == 0) return false;

    host.resize(uc.dwHostNameLength);
    path.resize(uc.dwUrlPathLength);
    extra.resize(uc.dwExtraInfoLength);

    std::string hlow = wide_to_ascii_lower(host);
    if (hlow.empty()) return false;
    for (char c : hlow) {
        bool valid = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
        if (!valid) return false;
    }

    const std::string ghUserSuffix = ".githubusercontent.com";
    bool allowed = false;
    if (hlow == "api.github.com") {
        allowed = true;
    } else if (!apiOnly) {
        if (hlow == "github.com") {
            allowed = true;
        } else if (hlow.size() > ghUserSuffix.size() &&
                   hlow.compare(hlow.size() - ghUserSuffix.size(), ghUserSuffix.size(), ghUserSuffix) == 0) {
            allowed = true;
        }
    }
    if (!allowed) return false;

    out.host = std::move(host);
    out.target = path.empty() ? L"/" : (path + extra);
    return true;
}

// ------------------------------------------------------------
// Minimal recursive-descent JSON parser (RFC 8259)
// ------------------------------------------------------------
struct JsonValue {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<JsonValue> arr;
    std::map<std::string, JsonValue> obj;

    const JsonValue *get(const char *key) const {
        if (type != Object) return nullptr;
        auto it = obj.find(key);
        return (it == obj.end()) ? nullptr : &it->second;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string &src) : s_(src) {}

    bool parse(JsonValue &out) {
        skip_ws();
        if (!parse_value(out, 0)) return false;
        skip_ws();
        return i_ == s_.size();
    }

private:
    void skip_ws() {
        while (i_ < s_.size() &&
               (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\r' || s_[i_] == '\n')) {
            ++i_;
        }
    }

    static void append_utf8(std::string &dst, uint32_t cp) {
        if (cp <= 0x7F) {
            dst.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            dst.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            dst.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            dst.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parse_hex4(uint32_t &out) {
        if (i_ + 4 > s_.size()) return false;
        out = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s_[i_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool parse_string(std::string &out) {
        if (i_ >= s_.size() || s_[i_] != '"') return false;
        ++i_;
        out.clear();
        while (i_ < s_.size()) {
            unsigned char c = static_cast<unsigned char>(s_[i_++]);
            if (c == '"') return true;
            if (c < 0x20) return false;
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (i_ >= s_.size()) return false;
            char esc = s_[i_++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t u1 = 0;
                    if (!parse_hex4(u1)) return false;
                    if (u1 >= 0xD800 && u1 <= 0xDBFF) {
                        if (i_ + 2 > s_.size() || s_[i_] != '\\' || s_[i_ + 1] != 'u') return false;
                        i_ += 2;
                        uint32_t u2 = 0;
                        if (!parse_hex4(u2) || u2 < 0xDC00 || u2 > 0xDFFF) return false;
                        uint32_t cp = 0x10000U + ((u1 - 0xD800U) << 10) + (u2 - 0xDC00U);
                        append_utf8(out, cp);
                    } else {
                        append_utf8(out, u1);
                    }
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    bool parse_number(double &out) {
        size_t start = i_;
        if (i_ < s_.size() && s_[i_] == '-') ++i_;
        if (i_ >= s_.size()) return false;
        if (s_[i_] == '0') ++i_;
        else if (s_[i_] >= '1' && s_[i_] <= '9') {
            while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
        } else return false;
        if (i_ < s_.size() && s_[i_] == '.') {
            ++i_;
            if (i_ >= s_.size() || s_[i_] < '0' || s_[i_] > '9') return false;
            while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
        }
        if (i_ < s_.size() && (s_[i_] == 'e' || s_[i_] == 'E')) {
            ++i_;
            if (i_ < s_.size() && (s_[i_] == '+' || s_[i_] == '-')) ++i_;
            if (i_ >= s_.size() || s_[i_] < '0' || s_[i_] > '9') return false;
            while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
        }
        std::string numStr = s_.substr(start, i_ - start);
        char *endp = nullptr;
        out = std::strtod(numStr.c_str(), &endp);
        return endp == numStr.c_str() + numStr.size();
    }

    bool parse_value(JsonValue &out, int depth) {
        if (depth > 32 || i_ >= s_.size()) return false;
        char c = s_[i_];
        if (c == 'n') {
            if (s_.compare(i_, 4, "null") != 0) return false;
            i_ += 4;
            out.type = JsonValue::Null;
            return true;
        }
        if (c == 't') {
            if (s_.compare(i_, 4, "true") != 0) return false;
            i_ += 4;
            out.type = JsonValue::Bool;
            out.b = true;
            return true;
        }
        if (c == 'f') {
            if (s_.compare(i_, 5, "false") != 0) return false;
            i_ += 5;
            out.type = JsonValue::Bool;
            out.b = false;
            return true;
        }
        if (c == '"') {
            out.type = JsonValue::String;
            return parse_string(out.str);
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            out.type = JsonValue::Number;
            return parse_number(out.num);
        }
        if (c == '[') {
            ++i_;
            out.type = JsonValue::Array;
            skip_ws();
            if (i_ < s_.size() && s_[i_] == ']') { ++i_; return true; }
            for (;;) {
                skip_ws();
                JsonValue elem;
                if (!parse_value(elem, depth + 1)) return false;
                out.arr.push_back(std::move(elem));
                skip_ws();
                if (i_ >= s_.size()) return false;
                if (s_[i_] == ']') { ++i_; return true; }
                if (s_[i_] != ',') return false;
                ++i_;
            }
        }
        if (c == '{') {
            ++i_;
            out.type = JsonValue::Object;
            skip_ws();
            if (i_ < s_.size() && s_[i_] == '}') { ++i_; return true; }
            for (;;) {
                skip_ws();
                std::string key;
                if (!parse_string(key)) return false;
                skip_ws();
                if (i_ >= s_.size() || s_[i_] != ':') return false;
                ++i_;
                skip_ws();
                JsonValue val;
                if (!parse_value(val, depth + 1)) return false;
                out.obj[std::move(key)] = std::move(val);
                skip_ws();
                if (i_ >= s_.size()) return false;
                if (s_[i_] == '}') { ++i_; return true; }
                if (s_[i_] != ',') return false;
                ++i_;
            }
        }
        return false;
    }

    const std::string &s_;
    size_t i_ = 0;
};

// ------------------------------------------------------------
// RAII wrappers & WinHTTP / BCrypt helpers
// ------------------------------------------------------------
struct WinHttpHandle {
    HINTERNET h = nullptr;
    explicit WinHttpHandle(HINTERNET handle = nullptr) : h(handle) {}
    ~WinHttpHandle() { if (h) WinHttpCloseHandle(h); }
    WinHttpHandle(const WinHttpHandle &) = delete;
    WinHttpHandle &operator=(const WinHttpHandle &) = delete;
    operator HINTERNET() const { return h; }
    explicit operator bool() const { return h != nullptr; }
};

struct FileHandle {
    HANDLE h = INVALID_HANDLE_VALUE;
    explicit FileHandle(HANDLE handle = INVALID_HANDLE_VALUE) : h(handle) {}
    ~FileHandle() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    FileHandle(const FileHandle &) = delete;
    FileHandle &operator=(const FileHandle &) = delete;
    explicit operator bool() const { return h != INVALID_HANDLE_VALUE; }
};

inline bool read_header_str(HINTERNET hReq, DWORD query, std::wstring &out) {
    out.clear();
    DWORD bytes = 0;
    if (!WinHttpQueryHeaders(hReq, query, WINHTTP_HEADER_NAME_BY_INDEX,
                             nullptr, &bytes, WINHTTP_NO_HEADER_INDEX)) {
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes == 0 || bytes > 32768) return false;
    }
    std::wstring buf(bytes / sizeof(wchar_t) + 2, L'\0');
    DWORD capBytes = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
    if (!WinHttpQueryHeaders(hReq, query, WINHTTP_HEADER_NAME_BY_INDEX,
                             buf.data(), &capBytes, WINHTTP_NO_HEADER_INDEX)) {
        return false;
    }
    buf.resize(std::wcslen(buf.c_str()));
    out = std::move(buf);
    return true;
}

template <typename ChunkFn>
inline bool winhttp_get_stream(const std::wstring &startUrl, bool apiOnly, const wchar_t *extraHeaders,
                               uint64_t maxBytes, const std::atomic<bool> &cancelFlag,
                               ChunkFn &&onChunk, uint64_t &outContentLen, std::wstring &errOut) {
    outContentLen = 0;
    errOut.clear();

    WinHttpHandle hSession(WinHttpOpen(L"CedryuType-Updater/1.0",
                                       WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS, 0));
    if (!hSession) {
        errOut = L"無法初始化 WinHTTP 連線。";
        return false;
    }
    WinHttpSetTimeouts(hSession, 8000, 10000, 15000, 30000);
    DWORD redirNever = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirNever, sizeof(redirNever));

    std::wstring curUrl = startUrl;
    for (int hop = 0; hop < 6; ++hop) {
        if (cancelFlag.load()) {
            errOut = L"已取消。";
            return false;
        }
        ParsedUrl pu;
        if (!parse_allowed_github_url(curUrl, apiOnly, pu)) {
            errOut = L"已攔截非法的更新網址或非 HTTPS 連線。";
            return false;
        }

        WinHttpHandle hConnect(WinHttpConnect(hSession, pu.host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
        if (!hConnect) {
            errOut = L"無法連線至更新伺服器。";
            return false;
        }

        WinHttpHandle hReq(WinHttpOpenRequest(hConnect, L"GET", pu.target.c_str(),
                                              nullptr, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH));
        if (!hReq) {
            errOut = L"無法建立 HTTPS 請求。";
            return false;
        }
        WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirNever, sizeof(redirNever));

        if (extraHeaders && extraHeaders[0] != L'\0') {
            WinHttpAddRequestHeaders(hReq, extraHeaders, static_cast<DWORD>(-1L),
                                     WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        }

        if (!WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(hReq, nullptr)) {
            errOut = L"連線逾時或無法取得伺服器回應（請檢查網路狀態）。";
            return false;
        }

        DWORD status = 0;
        DWORD statusSz = sizeof(status);
        if (!WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSz,
                                 WINHTTP_NO_HEADER_INDEX)) {
            errOut = L"無法讀取伺服器狀態碼。";
            return false;
        }

        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            std::wstring loc;
            if (!read_header_str(hReq, WINHTTP_QUERY_LOCATION, loc) || loc.empty()) {
                errOut = L"更新重導向網址無效。";
                return false;
            }
            if (loc[0] == L'/') {
                curUrl = L"https://" + pu.host + loc;
            } else {
                curUrl = loc;
            }
            continue;
        }

        if (status != 200) {
            if (status == 403 || status == 429) {
                errOut = L"GitHub API 暫時限流，請稍後再試或前往 Release 頁面。";
            } else {
                errOut = L"伺服器回應異常（HTTP " + std::to_wstring(status) + L"）。";
            }
            return false;
        }

        std::wstring clStr;
        if (read_header_str(hReq, WINHTTP_QUERY_CONTENT_LENGTH, clStr) && !clStr.empty()) {
            wchar_t *endp = nullptr;
            unsigned long long parsedLen = std::wcstoull(clStr.c_str(), &endp, 10);
            if (endp != clStr.c_str()) {
                outContentLen = static_cast<uint64_t>(parsedLen);
                if (outContentLen > maxBytes) {
                    errOut = L"回應檔案大小超過安全上限。";
                    return false;
                }
            }
        }

        uint64_t totalRead = 0;
        std::vector<char> buf(65536);
        for (;;) {
            if (cancelFlag.load()) {
                errOut = L"已取消。";
                return false;
            }
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(hReq, &avail)) {
                errOut = L"下載資料中斷。";
                return false;
            }
            if (avail == 0) break;
            DWORD toRead = static_cast<DWORD>(std::min<uint64_t>(avail, buf.size()));
            DWORD got = 0;
            if (!WinHttpReadData(hReq, buf.data(), toRead, &got)) {
                errOut = L"讀取下載資料失敗。";
                return false;
            }
            if (got == 0) break;
            totalRead += static_cast<uint64_t>(got);
            if (totalRead > maxBytes) {
                errOut = L"下載內容超過安全上限，已中止。";
                return false;
            }
            if (!onChunk(buf.data(), static_cast<size_t>(got), totalRead, outContentLen, errOut)) {
                if (errOut.empty()) errOut = L"寫入更新檔案失敗。";
                return false;
            }
        }
        return true;
    }
    errOut = L"重導向次數過多。";
    return false;
}

inline bool compute_file_sha256_upper(const std::wstring &filePath, std::string &hexOut) {
    hexOut.clear();
    FileHandle hf(CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!hf) return false;

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return false;
    }

    DWORD objLen = 0, cbData = 0, hashLen = 0;
    bool ok = (BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen),
                                 sizeof(objLen), &cbData, 0) == 0 &&
               BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen),
                                 sizeof(hashLen), &cbData, 0) == 0 &&
               objLen > 0 && hashLen == 32);
    std::vector<uint8_t> objBuf(ok ? objLen : 1);
    std::vector<uint8_t> digest(32);
    BCRYPT_HASH_HANDLE hHash = nullptr;

    if (ok && BCryptCreateHash(hAlg, &hHash, objBuf.data(), objLen, nullptr, 0, 0) == 0) {
        std::vector<uint8_t> buf(65536);
        for (;;) {
            DWORD got = 0;
            if (!ReadFile(hf.h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) {
                ok = false;
                break;
            }
            if (got == 0) break;
            if (BCryptHashData(hHash, buf.data(), got, 0) != 0) {
                ok = false;
                break;
            }
        }
        if (ok && BCryptFinishHash(hHash, digest.data(), 32, 0) != 0) {
            ok = false;
        }
    } else {
        ok = false;
    }

    if (hHash) BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    if (!ok) return false;

    static const char kHex[] = "0123456789ABCDEF";
    hexOut.reserve(64);
    for (uint8_t b : digest) {
        hexOut.push_back(kHex[(b >> 4) & 0xF]);
        hexOut.push_back(kHex[b & 0xF]);
    }
    return true;
}

inline std::string parse_sha256_from_sums(const std::string &sumsText, const char *targetBaseName) {
    std::string targetLower = ascii_lower(targetBaseName);
    size_t start = 0;
    if (sumsText.size() >= 3 &&
        static_cast<unsigned char>(sumsText[0]) == 0xEF &&
        static_cast<unsigned char>(sumsText[1]) == 0xBB &&
        static_cast<unsigned char>(sumsText[2]) == 0xBF) {
        start = 3;
    }
    while (start < sumsText.size()) {
        size_t nl = sumsText.find('\n', start);
        std::string line = cedryu::win::trim_ascii(
            sumsText.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
        start = (nl == std::string::npos) ? sumsText.size() : nl + 1;
        if (line.size() < 66) continue;
        std::string hash = line.substr(0, 64);
        if (!is_hex64(hash)) continue;
        size_t p = 64;
        if (line[p] != ' ' && line[p] != '\t') continue;
        while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
        if (p < line.size() && line[p] == '*') ++p;
        std::string fname = line.substr(p);
        auto slash = fname.find_last_of("/\\");
        if (slash != std::string::npos) fname = fname.substr(slash + 1);
        if (ascii_lower(fname) == targetLower) {
            return ascii_upper(hash);
        }
    }
    return {};
}

inline std::string parse_sha256_from_digest_field(const std::string &digest) {
    std::string s = ascii_lower(cedryu::win::trim_ascii(digest));
    if (s.rfind("sha256:", 0) != 0) return {};
    std::string hex = s.substr(7);
    if (!is_hex64(hex)) return {};
    return ascii_upper(hex);
}

inline std::wstring get_update_dir() {
    wchar_t tmp[MAX_PATH * 2]{};
    DWORD n = GetTempPathW(static_cast<DWORD>(std::size(tmp)), tmp);
    if (n > 0 && n < std::size(tmp)) {
        return std::wstring(tmp, n) + L"CedryuTypeUpdate";
    }
    return cedryu::win::get_config_dir() + L"\\update";
}

inline bool launch_installer_elevated(const std::wstring &exePath, std::wstring &errOut) {
    errOut.clear();
    if (GetFileAttributesW(exePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        errOut = L"找不到已下載的安裝檔。";
        return false;
    }
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"runas";
    sei.lpFile = exePath.c_str();
    sei.lpParameters = L"/SILENT /NORESTART";
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei)) {
        DWORD err = GetLastError();
        if (err == ERROR_CANCELLED) {
            errOut = L"已取消系統管理員授權，尚未安裝更新。";
        } else {
            errOut = L"無法啟動安裝程式（錯誤碼 " + std::to_wstring(err) + L"）。";
        }
        return false;
    }
    return true;
}

// ------------------------------------------------------------
// Async manager (safe against window close mid-request)
// ------------------------------------------------------------
struct UpdateCheckResult {
    bool ok = false;
    bool silent = false;
    bool update_available = false;
    SemVer latest_ver{};
    std::wstring tag_name;
    std::wstring html_url;
    std::wstring notes;
    std::wstring installer_url;
    std::wstring sums_url;
    std::string api_sha256;
    uint64_t expected_size = 0;
    std::wstring error;
};

struct UpdateDownloadResult {
    bool ok = false;
    bool cancelled = false;
    std::wstring file_path;
    std::string sha256_hex;
    std::wstring error;
};

class UpdateManager {
public:
    void attach_window(HWND hwnd, UINT msgCheckDone, UINT msgDlProgress, UINT msgDlDone) {
        std::lock_guard<std::mutex> lk(bridge_->mtx);
        bridge_->hwnd = hwnd;
        bridge_->msg_check_done = msgCheckDone;
        bridge_->msg_dl_progress = msgDlProgress;
        bridge_->msg_dl_done = msgDlDone;
    }

    void detach_window() {
        bridge_->cancel.store(true);
        std::lock_guard<std::mutex> lk(bridge_->mtx);
        bridge_->hwnd = nullptr;
    }

    bool is_checking() const { return bridge_->checking.load(); }
    bool is_downloading() const { return bridge_->downloading.load(); }

    void cancel_download() {
        bridge_->cancel.store(true);
    }

    bool start_check(bool silent) {
        bool expected = false;
        if (!bridge_->checking.compare_exchange_strong(expected, true)) return false;
        bridge_->cancel.store(false);
        auto br = bridge_;
        std::thread([br, silent]() {
            UpdateCheckResult res = perform_check(silent, br->cancel);
            br->checking.store(false);
            std::lock_guard<std::mutex> lk(br->mtx);
            br->last_check = std::move(res);
            if (br->hwnd) PostMessageW(br->hwnd, br->msg_check_done, 0, 0);
        }).detach();
        return true;
    }

    bool start_download(const UpdateCheckResult &info) {
        bool expected = false;
        if (!bridge_->downloading.compare_exchange_strong(expected, true)) return false;
        bridge_->cancel.store(false);
        bridge_->dl_done_bytes.store(0);
        bridge_->dl_total_bytes.store(info.expected_size);
        auto br = bridge_;
        std::thread([br, info]() {
            UpdateDownloadResult res = perform_download(info, br);
            br->downloading.store(false);
            std::lock_guard<std::mutex> lk(br->mtx);
            br->last_download = std::move(res);
            if (br->hwnd) PostMessageW(br->hwnd, br->msg_dl_done, 0, 0);
        }).detach();
        return true;
    }

    UpdateCheckResult take_check_result() {
        std::lock_guard<std::mutex> lk(bridge_->mtx);
        return br_copy(bridge_->last_check);
    }

    UpdateDownloadResult take_download_result() {
        std::lock_guard<std::mutex> lk(bridge_->mtx);
        return bridge_->last_download;
    }

    void get_progress(uint64_t &done, uint64_t &total) const {
        done = bridge_->dl_done_bytes.load();
        total = bridge_->dl_total_bytes.load();
    }

private:
    struct Bridge {
        std::mutex mtx;
        HWND hwnd = nullptr;
        UINT msg_check_done = 0;
        UINT msg_dl_progress = 0;
        UINT msg_dl_done = 0;
        std::atomic<bool> checking{false};
        std::atomic<bool> downloading{false};
        std::atomic<bool> cancel{false};
        std::atomic<uint64_t> dl_done_bytes{0};
        std::atomic<uint64_t> dl_total_bytes{0};
        UpdateCheckResult last_check;
        UpdateDownloadResult last_download;
    };

    static UpdateCheckResult br_copy(const UpdateCheckResult &r) { return r; }

    static UpdateCheckResult perform_check(bool silent, const std::atomic<bool> &cancelFlag) {
        UpdateCheckResult out;
        out.silent = silent;

        std::string body;
        uint64_t cl = 0;
        std::wstring err;
        bool ok = winhttp_get_stream(
            kRepoReleasesApiUrl, true,
            L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n",
            kMaxApiBytes, cancelFlag,
            [&](const char *data, size_t len, uint64_t, uint64_t, std::wstring &) {
                body.append(data, len);
                return true;
            },
            cl, err);
        if (!ok) {
            out.error = err;
            return out;
        }

        JsonValue root;
        JsonParser parser(body);
        if (!parser.parse(root) || root.type != JsonValue::Object) {
            out.error = L"無法解析 GitHub Releases 回應格式。";
            return out;
        }

        const JsonValue *jDraft = root.get("draft");
        const JsonValue *jPre = root.get("prerelease");
        if ((jDraft && jDraft->type == JsonValue::Bool && jDraft->b) ||
            (jPre && jPre->type == JsonValue::Bool && jPre->b)) {
            out.ok = true;
            out.update_available = false;
            return out;
        }

        const JsonValue *jTag = root.get("tag_name");
        if (!jTag || jTag->type != JsonValue::String || !parse_semver(jTag->str, out.latest_ver)) {
            out.error = L"遠端版本號格式異常。";
            return out;
        }
        out.tag_name = utf8_to_wide(jTag->str);

        if (const JsonValue *jUrl = root.get("html_url"); jUrl && jUrl->type == JsonValue::String) {
            std::wstring candidate = utf8_to_wide(jUrl->str);
            ParsedUrl pu;
            if (parse_allowed_github_url(candidate, false, pu)) out.html_url = std::move(candidate);
        }
        if (out.html_url.empty()) out.html_url = kRepoReleasesPageUrl;

        if (const JsonValue *jBody = root.get("body"); jBody && jBody->type == JsonValue::String) {
            std::string trimmed = jBody->str;
            if (trimmed.size() > 3000) trimmed.resize(3000);
            out.notes = normalize_crlf(utf8_to_wide(trimmed));
        }

        out.update_available = is_newer_version(out.latest_ver, current_version());
        if (const JsonValue *jAssets = root.get("assets"); jAssets && jAssets->type == JsonValue::Array) {
            for (const auto &asset : jAssets->arr) {
                const JsonValue *jName = asset.get("name");
                const JsonValue *jDl = asset.get("browser_download_url");
                if (!jName || jName->type != JsonValue::String ||
                    !jDl || jDl->type != JsonValue::String) continue;
                std::wstring url = utf8_to_wide(jDl->str);
                ParsedUrl pu;
                if (!parse_allowed_github_url(url, false, pu)) continue;

                if (jName->str == kInstallerAssetName) {
                    out.installer_url = std::move(url);
                    if (const JsonValue *jSz = asset.get("size"); jSz && jSz->type == JsonValue::Number && jSz->num > 0) {
                        out.expected_size = static_cast<uint64_t>(jSz->num);
                    }
                    if (const JsonValue *jDig = asset.get("digest"); jDig && jDig->type == JsonValue::String) {
                        out.api_sha256 = parse_sha256_from_digest_field(jDig->str);
                    }
                } else if (jName->str == kSumsAssetName) {
                    out.sums_url = std::move(url);
                }
            }
        }

        out.ok = true;
        return out;
    }

    static UpdateDownloadResult perform_download(const UpdateCheckResult &info,
                                                 const std::shared_ptr<Bridge> &br) {
        UpdateDownloadResult res;
        if (info.installer_url.empty()) {
            res.error = L"此版本未附上 Windows 安裝檔，請改由 Release 頁面查看。";
            return res;
        }

        // 1) 取得預期 SHA-256（優先下載 SHA256SUMS.txt，其次使用 GitHub API asset.digest）
        std::string expectedSha;
        if (!info.sums_url.empty()) {
            std::string sumsText;
            uint64_t cl = 0;
            std::wstring err;
            if (winhttp_get_stream(
                    info.sums_url, false, nullptr, 128ULL * 1024ULL, br->cancel,
                    [&](const char *data, size_t len, uint64_t, uint64_t, std::wstring &) {
                        sumsText.append(data, len);
                        return true;
                    },
                    cl, err)) {
                expectedSha = parse_sha256_from_sums(sumsText, kInstallerAssetName);
            } else if (br->cancel.load()) {
                res.cancelled = true;
                res.error = L"已取消下載。";
                return res;
            }
        }
        if (expectedSha.empty() && !info.api_sha256.empty()) {
            expectedSha = info.api_sha256;
        }
        if (!is_hex64(expectedSha)) {
            res.error = L"此版本缺少有效的 SHA-256 校驗資訊，為保安全已中止自動下載（請改由 Release 頁面或 Winget 升級）。";
            return res;
        }

        // 2) 建立暫存目錄與 .part 檔
        std::wstring dir = get_update_dir();
        cedryu::win::ensure_directory_recursive(dir);
        std::wstring verTag = std::to_wstring(info.latest_ver.major) + L"." +
                              std::to_wstring(info.latest_ver.minor) + L"." +
                              std::to_wstring(info.latest_ver.patch);
        std::wstring partPath = dir + L"\\cedryu-type-setup-" + verTag + L"-x64.exe.part";
        std::wstring finalPath = dir + L"\\cedryu-type-setup-" + verTag + L"-x64.exe";
        DeleteFileW(partPath.c_str());

        bool dlOk = false;
        std::wstring dlErr;
        {
            FileHandle hf(CreateFileW(partPath.c_str(), GENERIC_WRITE, 0, nullptr,
                                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
            if (!hf) {
                res.error = L"無法建立暫存下載檔案。";
                return res;
            }

            uint64_t lastNotifyBytes = 0;
            uint64_t lastNotifyTick = GetTickCount64();
            uint64_t cl = 0;
            dlOk = winhttp_get_stream(
                info.installer_url, false, nullptr, kMaxInstallerBytes, br->cancel,
                [&](const char *data, size_t len, uint64_t done, uint64_t total, std::wstring &chunkErr) {
                    DWORD written = 0;
                    if (!WriteFile(hf.h, data, static_cast<DWORD>(len), &written, nullptr) ||
                        written != static_cast<DWORD>(len)) {
                        chunkErr = L"寫入暫存檔失敗（磁碟空間可能不足）。";
                        return false;
                    }
                    uint64_t effTotal = (total > 0) ? total : info.expected_size;
                    br->dl_done_bytes.store(done);
                    br->dl_total_bytes.store(effTotal);
                    uint64_t nowTick = GetTickCount64();
                    if (nowTick - lastNotifyTick >= 100 || done - lastNotifyBytes >= 262144) {
                        lastNotifyTick = nowTick;
                        lastNotifyBytes = done;
                        std::lock_guard<std::mutex> lk(br->mtx);
                        if (br->hwnd) PostMessageW(br->hwnd, br->msg_dl_progress, 0, 0);
                    }
                    return true;
                },
                cl, dlErr);
        }

        if (!dlOk) {
            DeleteFileW(partPath.c_str());
            res.cancelled = br->cancel.load();
            res.error = dlErr.empty() ? L"下載失敗。" : dlErr;
            return res;
        }

        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (!GetFileAttributesExW(partPath.c_str(), GetFileExInfoStandard, &fad)) {
            DeleteFileW(partPath.c_str());
            res.error = L"無法讀取已下載的安裝檔。";
            return res;
        }
        uint64_t fileSz = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) |
                          static_cast<uint64_t>(fad.nFileSizeLow);
        if (fileSz < kMinInstallerBytes) {
            DeleteFileW(partPath.c_str());
            res.error = L"下載的安裝檔大小異常，已中止安裝。";
            return res;
        }

        // 3) 強制 BCrypt SHA-256 校驗
        std::string actualSha;
        if (!compute_file_sha256_upper(partPath, actualSha) || actualSha != expectedSha) {
            DeleteFileW(partPath.c_str());
            res.error = L"SHA-256 雜湊校驗失敗！已刪除該檔案以策安全。";
            return res;
        }

        if (!MoveFileExW(partPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(partPath.c_str());
            res.error = L"無法移動已驗證的安裝檔至目標位置。";
            return res;
        }

        res.ok = true;
        res.file_path = std::move(finalPath);
        res.sha256_hex = std::move(actualSha);
        return res;
    }

    std::shared_ptr<Bridge> bridge_ = std::make_shared<Bridge>();
};

} // namespace cedryu::updater
