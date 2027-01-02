/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "cedryu_core.h"

#include <fcitx-config/configuration.h>
#include <fcitx-config/enum.h>
#include <fcitx-config/iniparser.h>
#include <fcitx-config/option.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx/surroundingtext.h>
#include <fcitx/text.h>
#include <fcitx/userinterface.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <memory>
#include <poll.h>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

static std::string utf8TailBeforeCursor(const std::string &text, size_t cursorChars, size_t maxChars) {
    if (maxChars == 0 || cursorChars == 0 || text.empty()) return {};
    if (maxChars > 64) maxChars = 64;
    size_t ring[64]{};
    size_t count = 0, i = 0;
    while (i < text.size() && count < cursorChars) {
        ring[count % maxChars] = i;
        unsigned char c = static_cast<unsigned char>(text[i]);
        size_t step = (c < 0x80) ? 1 : (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
        if (i + step > text.size()) break;
        i += step;
        ++count;
    }
    if (count == 0) return {};
    size_t startByte = ring[(count - std::min(count, maxChars)) % maxChars];
    return text.substr(startByte, i - startByte);
}

FCITX_CONFIG_ENUM(CedryuLanguageMode, Trilingual, Bilingual);

FCITX_CONFIGURATION(
    CedryuConfig,
    fcitx::Option<CedryuLanguageMode> languageMode{
        this, "LanguageMode", "語言模式（Trilingual=三語中英日 / Bilingual=雙語中英）/ Language Mode",
        CedryuLanguageMode::Trilingual};
    fcitx::Option<bool> verticalCandidateList{
        this, "VerticalCandidateList", "直式候選字視窗（預設開啟）/ Vertical Candidate List", true};
    fcitx::Option<bool> autoSwitchEnglish{
        this, "AutoSwitchEnglish", "自動切換英文（免按 Shift）/ Auto-switch English", true};
    fcitx::Option<bool> enableAutocomplete{
        this, "EnableAutocomplete", "英文自動補全與快捷詞（Tab）/ Autocomplete & Snippets", true};
    fcitx::Option<bool> enableTypoCorrection{
        this, "EnableTypoCorrection", "英文拼字自動糾錯（Tab）/ Smart Typo Correction", true};
    fcitx::Option<bool> smartPunctuation{
        this, "SmartPunctuation", "中文語境自動全形標點（? ! : ( ) [ ]）/ Smart Punctuation", true};
    fcitx::Option<bool> smartHelpers{
        this, "SmartHelpers", "智慧小幫手（日期時間、=算式計算）/ Smart Date & Calc Helpers", true};
    fcitx::Option<bool> autoSpaceZhEn{
        this, "AutoSpaceZhEn", "中英混排自動補空白（盤古之白）/ Auto-space ZH & EN", false};
    fcitx::Option<bool> enableQuickPunctuation{
        this, "EnableQuickPunctuation", "Ctrl + 符號快速全形標點 / Quick Full-Width Punctuation", true};
    fcitx::Option<int, fcitx::IntConstrain> candidatePageSize{
        this, "CandidatePageSize", "每頁候選字數 / Candidates per Page", 9, fcitx::IntConstrain(5, 9)};
    fcitx::Option<int, fcitx::IntConstrain> feedbackThreshold{
        this, "FeedbackThreshold", "Tab 記憶學習門檻 / Tab Learning Threshold", 2, fcitx::IntConstrain(1, 5)};
    fcitx::ExternalOption openSettingsApp{
        this, "OpenSettingsApp", "開啟 Cedryu Type 完整設定（含語氣與試打）/ Open Cedryu Settings",
        "cedryu-settings"};
);

namespace {

constexpr char kConfigFile[] = "conf/cedryu_type.conf";

struct SessionDel { void operator()(CedryuSession *s) const { cedryu_session_free(s); } };
struct OutputDel { void operator()(CedryuOutput *o) const { cedryu_output_free(o); } };

std::string trimWs(const std::string &input) {
    size_t start = 0, end = input.size();
    while (start < end && (input[start] == ' ' || input[start] == '\t' || input[start] == '\r' || input[start] == '\n')) ++start;
    while (end > start && (input[end - 1] == ' ' || input[end - 1] == '\t' || input[end - 1] == '\r' || input[end - 1] == '\n')) --end;
    return input.substr(start, end - start);
}

bool asciiStartsWithCi(const std::string &s, const char *prefix) {
    size_t i = 0;
    while (prefix[i] != '\0') {
        if (i >= s.size()) return false;
        char a = s[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (a != prefix[i]) return false;
        ++i;
    }
    return true;
}

struct UrlCleanResult {
    bool isUrl = false;
    int removed = 0;
    std::string cleaned;
};

UrlCleanResult cleanUrlTrackingParamsSafe(const std::string &input) {
    UrlCleanResult out;
    std::string s = trimWs(input);
    if (s.empty() || s.size() > 4096) return out;
    if (!asciiStartsWithCi(s, "http://") && !asciiStartsWithCi(s, "https://")) return out;
    for (unsigned char ch : s) {
        if (ch <= 0x20 || ch == 0x7F) return out;
    }
    out.isUrl = true;
    size_t hash = s.find('#');
    size_t q = s.find('?');
    if (q == std::string::npos || (hash != std::string::npos && q > hash)) {
        out.cleaned = s;
        return out;
    }
    std::string base = s.substr(0, q);
    std::string query = (hash == std::string::npos) ? s.substr(q + 1) : s.substr(q + 1, hash - q - 1);
    std::string frag = (hash == std::string::npos) ? "" : s.substr(hash);

    auto isTracking = [](const std::string &kv) -> bool {
        size_t eq = kv.find('=');
        std::string key = (eq == std::string::npos) ? kv : kv.substr(0, eq);
        for (char &ch : key) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        if (key.rfind("utm_", 0) == 0) return true;
        return key == "fbclid" || key == "gclid" || key == "dclid" ||
               key == "gbraid" || key == "wbraid" || key == "msclkid" ||
               key == "yclid" || key == "igshid" || key == "si" ||
               key == "mc_cid" || key == "mc_eid" || key == "spm" ||
               key == "ref_src" || key == "ref_url" || key == "mkt_tok" ||
               key == "_hsenc" || key == "_hsmi" || key == "oly_enc_id" ||
               key == "oly_anon_id" || key == "vero_id" || key == "s_kwcid";
    };

    std::string kept;
    size_t pos = 0;
    while (pos <= query.size()) {
        size_t amp = query.find('&', pos);
        std::string part = (amp == std::string::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
        if (!part.empty()) {
            if (isTracking(part)) {
                ++out.removed;
            } else {
                if (!kept.empty()) kept.push_back('&');
                kept += part;
            }
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    out.cleaned = kept.empty() ? (base + frag) : (base + "?" + kept + frag);
    return out;
}

std::string normalizeClipboardWhitespace(const std::string &raw) {
    std::vector<std::string> lines;
    std::string cur;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\r') {
            if (i + 1 < raw.size() && raw[i + 1] == '\n') ++i;
            while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t')) cur.pop_back();
            lines.push_back(cur);
            cur.clear();
        } else if (raw[i] == '\n') {
            while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t')) cur.pop_back();
            lines.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(raw[i]);
        }
    }
    while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t')) cur.pop_back();
    lines.push_back(cur);

    size_t first = 0, last = lines.size();
    while (first < last && lines[first].empty()) ++first;
    while (last > first && lines[last - 1].empty()) --last;

    std::string out;
    int blankRun = 0;
    for (size_t i = first; i < last; ++i) {
        if (lines[i].empty()) {
            if (++blankRun > 1) continue;
        } else {
            blankRun = 0;
        }
        if (!out.empty()) out.push_back('\n');
        out += lines[i];
    }
    return trimWs(out);
}

std::string wrapInlineOrBlockCode(const std::string &raw) {
    std::string s = trimWs(raw);
    if (s.empty()) return {};
    if (s.find('\n') != std::string::npos || s.find('\r') != std::string::npos) {
        return "```\n" + s + "\n```";
    }
    if (s.find('`') != std::string::npos) {
        return "`` " + s + " ``";
    }
    return "`" + s + "`";
}

bool findExecutableInPath(const char *name) {
    if (!name || name[0] == '\0') return false;
    const char *pathEnv = std::getenv("PATH");
    if (!pathEnv || pathEnv[0] == '\0') return false;
    std::string pathStr(pathEnv);
    size_t pos = 0;
    while (pos <= pathStr.size()) {
        size_t colon = pathStr.find(':', pos);
        std::string dir = (colon == std::string::npos) ? pathStr.substr(pos) : pathStr.substr(pos, colon - pos);
        if (!dir.empty()) {
            std::string candidate = dir + "/" + name;
            if (::access(candidate.c_str(), X_OK) == 0) return true;
        }
        if (colon == std::string::npos) break;
        pos = colon + 1;
    }
    return false;
}

bool spawnDetached(const char *const argv[]) {
    pid_t pid = ::fork();
    if (pid < 0) return false;
    if (pid == 0) {
        if (::fork() == 0) {
            ::setsid();
            int devnull = ::open("/dev/null", O_RDWR);
            if (devnull >= 0) {
                ::dup2(devnull, STDIN_FILENO);
                ::dup2(devnull, STDOUT_FILENO);
                ::dup2(devnull, STDERR_FILENO);
                if (devnull > 2) ::close(devnull);
            }
            ::execvp(argv[0], const_cast<char *const *>(argv));
            ::_exit(127);
        }
        ::_exit(0);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return true;
}

uint64_t monotonicMs() {
    struct timespec ts {};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL + static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

enum class ClipStatus { Ok, Empty, Unavailable };

ClipStatus runClipboardTool(const char *const argv[], std::string &out) {
    out.clear();
    int fds[2]{};
    if (::pipe(fds) != 0) return ClipStatus::Unavailable;
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(fds[0]);
        ::close(fds[1]);
        return ClipStatus::Unavailable;
    }
    if (pid == 0) {
        ::close(fds[0]);
        ::dup2(fds[1], STDOUT_FILENO);
        ::close(fds[1]);
        int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            if (devnull > 2) ::close(devnull);
        }
        ::execvp(argv[0], const_cast<char *const *>(argv));
        ::_exit(127);
    }
    ::close(fds[1]);
    int flags = ::fcntl(fds[0], F_GETFL, 0);
    if (flags >= 0) ::fcntl(fds[0], F_SETFL, flags | O_NONBLOCK);

    constexpr size_t kMaxBytes = 8192;
    char buf[1024];
    uint64_t deadline = monotonicMs() + 180ULL;
    bool timedOut = false;

    while (out.size() < kMaxBytes) {
        uint64_t now = monotonicMs();
        if (now >= deadline) {
            timedOut = true;
            break;
        }
        int waitMs = static_cast<int>(deadline - now);
        struct pollfd pfd { fds[0], POLLIN, 0 };
        int pr = ::poll(&pfd, 1, waitMs);
        if (pr > 0 && (pfd.revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t n = ::read(fds[0], buf, std::min(sizeof(buf), kMaxBytes - out.size()));
            if (n > 0) {
                out.append(buf, static_cast<size_t>(n));
            } else if (n == 0) {
                break;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                break;
            }
        } else if (pr == 0) {
            timedOut = true;
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    const bool truncated = (!timedOut && out.size() >= kMaxBytes);
    ::close(fds[0]);
    if (timedOut || truncated) {
        ::kill(pid, SIGKILL);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (timedOut) {
        out.clear();
        return ClipStatus::Empty;
    }
    if (out.find('\0') != std::string::npos) {
        out.clear();
        return ClipStatus::Empty;
    }
    if (truncated) {
        return out.empty() ? ClipStatus::Empty : ClipStatus::Ok;
    }
    if (WIFEXITED(status)) {
        int code = WEXITSTATUS(status);
        if (code == 127) return ClipStatus::Unavailable;
        if (code == 0) return out.empty() ? ClipStatus::Empty : ClipStatus::Ok;
        return ClipStatus::Empty;
    }
    return ClipStatus::Empty;
}

ClipStatus readClipboardLinux(std::string &out) {
    bool hasWayland = false;
    if (const char *wd = std::getenv("WAYLAND_DISPLAY"); wd && wd[0] != '\0') hasWayland = true;
    bool hasX11 = false;
    if (const char *disp = std::getenv("DISPLAY"); disp && disp[0] != '\0') hasX11 = true;

    bool sawAnyTool = false;
    if (hasWayland && findExecutableInPath("wl-paste")) {
        sawAnyTool = true;
        const char *const argvUtf8[] = { "wl-paste", "--no-newline", "--type", "text/plain;charset=utf-8", nullptr };
        ClipStatus st = runClipboardTool(argvUtf8, out);
        if (st == ClipStatus::Ok) return st;
        const char *const argvPlain[] = { "wl-paste", "--no-newline", "--type", "text/plain", nullptr };
        st = runClipboardTool(argvPlain, out);
        if (st == ClipStatus::Ok) return st;
        if (st == ClipStatus::Empty) {
            out.clear();
            return ClipStatus::Empty;
        }
    }
    if (hasX11 && findExecutableInPath("xclip")) {
        sawAnyTool = true;
        const char *const argvUtf8[] = { "xclip", "-o", "-selection", "clipboard", "-t", "UTF8_STRING", nullptr };
        ClipStatus st = runClipboardTool(argvUtf8, out);
        if (st == ClipStatus::Ok) return st;
        const char *const argvFallback[] = { "xclip", "-o", "-selection", "clipboard", nullptr };
        st = runClipboardTool(argvFallback, out);
        if (st == ClipStatus::Ok) return st;
    }
    if (hasX11 && findExecutableInPath("xsel")) {
        sawAnyTool = true;
        const char *const argv[] = { "xsel", "-ob", nullptr };
        ClipStatus st = runClipboardTool(argv, out);
        if (st == ClipStatus::Ok) return st;
    }
    if (!hasWayland && findExecutableInPath("wl-paste")) {
        sawAnyTool = true;
        const char *const argv[] = { "wl-paste", "--no-newline", "--type", "text/plain;charset=utf-8", nullptr };
        ClipStatus st = runClipboardTool(argv, out);
        if (st == ClipStatus::Ok) return st;
    }
    out.clear();
    return sawAnyTool ? ClipStatus::Empty : ClipStatus::Unavailable;
}

bool dirExists(const std::string &path) {
    struct stat st {};
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

void ensureDirSimple(const std::string &path) {
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur.push_back(path[i]);
        if (path[i] == '/' && cur.size() > 1) {
            ::mkdir(cur.c_str(), 0755);
        }
    }
    if (!cur.empty()) ::mkdir(cur.c_str(), 0755);
}

std::string resolveConfigDirLinux() {
    const char *home = std::getenv("HOME");
    if (!home || home[0] == '\0') return {};
    const char *xdgCfg = std::getenv("XDG_CONFIG_HOME");
    const char *xdgData = std::getenv("XDG_DATA_HOME");
    std::string cfgRoot = (xdgCfg && xdgCfg[0] != '\0') ? std::string(xdgCfg) : (std::string(home) + "/.config");
    std::string dataRoot = (xdgData && xdgData[0] != '\0') ? std::string(xdgData) : (std::string(home) + "/.local/share");

    const std::string candidates[] = {
        cfgRoot + "/cedryu-type",
        dataRoot + "/cedryu-type",
        cfgRoot + "/fcitx5/conf",
    };
    for (const auto &c : candidates) {
        if (dirExists(c)) return c;
    }
    ensureDirSimple(candidates[2]);
    return candidates[2];
}

std::string openSettingsLinux(bool isGuide) {
    if (findExecutableInPath("cedryu-settings")) {
        const char *const argv[] = { "cedryu-settings", isGuide ? "--guide" : nullptr, nullptr };
        spawnDetached(argv);
        return isGuide ? "正在開啟 Cedryu Type 語氣與試打教學頁"
                       : "正在開啟 Cedryu Type 設定視窗";
    }
    if (findExecutableInPath("fcitx5-configtool")) {
        const char *const argv[] = { "fcitx5-configtool", nullptr };
        spawnDetached(argv);
        return "找不到 cedryu-settings，已改開 Fcitx 5 設定視窗";
    }
    if (findExecutableInPath("fcitx5-config-qt")) {
        const char *const argv[] = { "fcitx5-config-qt", nullptr };
        spawnDetached(argv);
        return "找不到 cedryu-settings，已改開 Fcitx 5 設定視窗";
    }
    return "找不到 cedryu-settings 或 fcitx5-configtool";
}

std::string openConfigDirLinux() {
    std::string dir = resolveConfigDirLinux();
    if (dir.empty()) return "無法取得設定資料夾路徑";
    if (!findExecutableInPath("xdg-open")) {
        return "設定資料夾：" + dir;
    }
    const char *const argv[] = { "xdg-open", dir.c_str(), nullptr };
    spawnDetached(argv);
    return "已開啟設定資料夾：" + dir;
}

std::string processActionTokens(CedryuSession *session, std::string &commit) {
    if (commit.empty() || commit.find('\x01') == std::string::npos) return {};

    static constexpr char kOpenSettings[] = "\x01@OPEN_SETTINGS";
    static constexpr char kOpenGuide[] = "\x01@OPEN_GUIDE";
    static constexpr char kOpenDir[] = "\x01@OPEN_CONFIG_DIR";
    static constexpr char kClipClean[] = "\x01@CLIP_CLEAN_URL";
    static constexpr char kClipMd[] = "\x01@CLIP_MD_LINK";
    static constexpr char kClipTrim[] = "\x01@CLIP_TRIM";
    static constexpr char kClipCode[] = "\x01@CLIP_CODE";
    static constexpr char kClipTpl[] = "\x01@CLIP_TPL:";

    auto eraseTok = [&](const char *tok) -> bool {
        size_t pos = commit.find(tok);
        if (pos == std::string::npos) return false;
        commit.erase(pos, std::strlen(tok));
        return true;
    };

    if (eraseTok(kOpenGuide)) return openSettingsLinux(true);
    if (eraseTok(kOpenSettings)) return openSettingsLinux(false);
    if (eraseTok(kOpenDir)) return openConfigDirLinux();

    auto replaceWithClip = [&](const char *tok, int mode) -> std::string {
        size_t pos = commit.find(tok);
        if (pos == std::string::npos) return {};
        size_t tokLen = std::strlen(tok);
        std::string clip;
        ClipStatus st = readClipboardLinux(clip);
        if (st == ClipStatus::Unavailable) {
            commit.erase(pos, tokLen);
            return "請先安裝 wl-clipboard（wl-paste）或 xclip / xsel";
        }
        if (st == ClipStatus::Empty || trimWs(clip).empty()) {
            commit.erase(pos, tokLen);
            return "剪貼簿是空的";
        }
        if (mode == 0) {
            UrlCleanResult cr = cleanUrlTrackingParamsSafe(clip);
            if (!cr.isUrl) {
                commit.erase(pos, tokLen);
                return "剪貼簿不是 http(s) 網址";
            }
            commit.replace(pos, tokLen, cr.cleaned);
            return (cr.removed > 0)
                       ? ("已清理 " + std::to_string(cr.removed) + " 個追蹤碼")
                       : "網址乾淨，已貼上";
        }
        if (mode == 1) {
            UrlCleanResult cr = cleanUrlTrackingParamsSafe(clip);
            if (!cr.isUrl) {
                commit.erase(pos, tokLen);
                return "剪貼簿不是 http(s) 網址";
            }
            commit.replace(pos, tokLen, "[](" + cr.cleaned + ")");
            return (cr.removed > 0)
                       ? ("已清 " + std::to_string(cr.removed) + " 個參數並轉 MD 連結")
                       : "已插入 Markdown 連結";
        }
        if (mode == 2) {
            commit.replace(pos, tokLen, normalizeClipboardWhitespace(clip));
            return "已整理剪貼簿空白";
        }
        commit.replace(pos, tokLen, wrapInlineOrBlockCode(clip));
        return "已包成程式碼格式";
    };

    if (commit.find(kClipClean) != std::string::npos) return replaceWithClip(kClipClean, 0);
    if (commit.find(kClipMd) != std::string::npos) return replaceWithClip(kClipMd, 1);
    if (commit.find(kClipTrim) != std::string::npos) return replaceWithClip(kClipTrim, 2);
    if (commit.find(kClipCode) != std::string::npos) return replaceWithClip(kClipCode, 3);

    if (auto pos = commit.find(kClipTpl); pos != std::string::npos) {
        size_t tplStart = pos + std::strlen(kClipTpl);
        std::string tpl = commit.substr(tplStart);
        std::string clip;
        ClipStatus st = readClipboardLinux(clip);
        bool hasClip = (st == ClipStatus::Ok && !clip.empty());
        const std::string ph = "{clipboard}";
        size_t p = 0;
        while ((p = tpl.find(ph, p)) != std::string::npos) {
            tpl.replace(p, ph.size(), hasClip ? clip : "");
            p += hasClip ? clip.size() : 0;
        }
        commit.replace(pos, commit.size() - pos, tpl);
        if (st == ClipStatus::Unavailable) return "缺少 wl-paste/xclip，已留空剪貼簿欄位";
        return hasClip ? "已代入剪貼簿內容" : "剪貼簿是空的，已保留空位";
    }

    struct StyleTok { const char *tok; uint32_t mode; };
    static constexpr StyleTok kStyleToks[] = {
        { "@STYLE_MIMIC", 0 },
        { "@STYLE_BUSINESS", 1 },
        { "@STYLE_WARM", 2 },
        { "@STYLE_BULLETS", 3 },
        { "@STYLE_CASUAL", 4 },
        { "@STYLE_EN_PRO", 5 },
    };
    for (const auto &stTok : kStyleToks) {
        size_t pos = commit.find(stTok.tok);
        if (pos == std::string::npos) continue;
        size_t tokLen = std::strlen(stTok.tok);
        std::string clip;
        ClipStatus st = readClipboardLinux(clip);
        if (st == ClipStatus::Unavailable) {
            commit.erase(pos, tokLen);
            return "請先安裝 wl-clipboard（wl-paste）或 xclip / xsel";
        }
        if (st == ClipStatus::Empty || trimWs(clip).empty()) {
            commit.erase(pos, tokLen);
            return "剪貼簿是空的，請先複製要潤飾的文字";
        }
        char *raw = cedryu_rewrite_text(session, stTok.mode, clip.c_str());
        if (!raw) {
            commit.erase(pos, tokLen);
            return "語氣潤飾失敗";
        }
        std::string payload(raw);
        cedryu_string_free(raw);
        auto sep = payload.find('');
        if (sep == std::string::npos) {
            commit.erase(pos, tokLen);
            return payload.empty() ? "語氣潤飾失敗" : payload;
        }
        std::string status = payload.substr(0, sep);
        std::string out = payload.substr(sep + 1);
        if (out.empty()) {
            commit.erase(pos, tokLen);
            return status.empty() ? "未能套用語氣潤飾" : status;
        }
        commit.replace(pos, tokLen, out);
        return status;
    }

    // 保底清除未知 \x01@ 控制字元，絕不洩漏進輸入框
    for (size_t pos = commit.find('\x01'); pos != std::string::npos; pos = commit.find('\x01')) {
        commit.erase(pos, 1);
    }
    return {};
}

class CedryuState : public fcitx::InputContextProperty {
public:
    explicit CedryuState(fcitx::Instance *instance)
        : instance_(instance), session_(cedryu_session_new()) {}
    CedryuSession *session() const { return session_.get(); }
    void reset() {
        cancelToast();
        cedryu_session_reset(session_.get());
    }
    void cancelToast() {
        if (toastTimer_) toastTimer_->setEnabled(false);
    }
    void showToast(fcitx::InputContext *ic, const std::string &msg) {
        if (!instance_ || !ic || msg.empty()) return;
        auto &panel = ic->inputPanel();
        panel.setAuxUp(fcitx::Text(msg));
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        auto watch = ic->watch();
        struct timespec ts {};
        ::clock_gettime(CLOCK_MONOTONIC, &ts);
        uint64_t targetUsec = static_cast<uint64_t>(ts.tv_sec) * 1000000ULL +
                              static_cast<uint64_t>(ts.tv_nsec) / 1000ULL + 1650000ULL;
        toastTimer_ = instance_->eventLoop().addTimeEvent(
            CLOCK_MONOTONIC, targetUsec, 1000,
            [watch](fcitx::EventSourceTime *event, uint64_t) {
                if (event) event->setEnabled(false);
                if (auto *target = watch.get()) {
                    target->inputPanel().setAuxUp(fcitx::Text());
                    target->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
                }
                return true;
            });
    }
private:
    fcitx::Instance *instance_;
    std::unique_ptr<CedryuSession, SessionDel> session_;
    std::unique_ptr<fcitx::EventSourceTime> toastTimer_;
};

void applyOutput(fcitx::InputContext *ic, fcitx::FactoryFor<CedryuState> *factory,
                 const CedryuOutput *out, int pageSize, bool verticalList);

class CedryuCandidateWord : public fcitx::CandidateWord {
public:
    CedryuCandidateWord(std::string raw, size_t idx,
                        fcitx::FactoryFor<CedryuState> *factory, int pageSize,
                        bool verticalList)
        : idx_(idx), factory_(factory), pageSize_(pageSize), verticalList_(verticalList) {
        auto tab = raw.find('\t');
        if (tab != std::string::npos) {
            setText(fcitx::Text(raw.substr(0, tab)));
            setComment(fcitx::Text(raw.substr(tab + 1)));
        } else {
            setText(fcitx::Text(std::move(raw)));
        }
    }

    void select(fcitx::InputContext *ic) const override {
        auto *state = ic->propertyFor(factory_);
        std::unique_ptr<CedryuOutput, OutputDel> out(cedryu_select_candidate(state->session(), idx_));
        if (out && out->handled) {
            applyOutput(ic, factory_, out.get(), pageSize_, verticalList_);
        }
    }
private:
    size_t idx_;
    fcitx::FactoryFor<CedryuState> *factory_;
    int pageSize_;
    bool verticalList_;
};

void applyOutput(fcitx::InputContext *ic, fcitx::FactoryFor<CedryuState> *factory,
                 const CedryuOutput *out, int pageSize, bool verticalList) {
    auto *state = ic->propertyFor(factory);
    std::string toastMsg;

    if (out->commit_text && out->commit_text[0] != '\0') {
        std::string commit(out->commit_text);
        toastMsg = processActionTokens(state->session(), commit);
        if (!commit.empty()) {
            ic->commitString(commit);
        }
    }

    auto &panel = ic->inputPanel();
    state->cancelToast();
    panel.reset();

    if (out->preedit_text && out->preedit_text[0] != '\0') {
        std::string preeditStr(out->preedit_text);
        const bool isAssistantHeader =
            preeditStr.rfind("🤖", 0) == 0 ||
            preeditStr.find("Cedryu 小助理") != std::string::npos;
        if (isAssistantHeader) {
            panel.setAuxUp(fcitx::Text(preeditStr));
            panel.setAuxDown(fcitx::Text("←→ 切分頁 · ↑↓ / 1-9 選取 · Esc 關閉"));
        } else {
            fcitx::Text preedit(preeditStr, fcitx::TextFormatFlag::Underline);
            int cursor = (out->cursor_pos >= 0) ? out->cursor_pos : static_cast<int>(preedit.textLength());
            preedit.setCursor(cursor);

            if (ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit)) {
                panel.setClientPreedit(preedit);
            } else {
                panel.setPreedit(preedit);
            }
        }
    }

    if (out->candidate_count > 0 && out->candidates) {
            int clamped = std::clamp(pageSize, 5, 9);
            auto list = std::make_unique<fcitx::CommonCandidateList>();
            list->setPageSize(clamped);
            list->setLayoutHint(verticalList ? fcitx::CandidateLayoutHint::Vertical
                                             : fcitx::CandidateLayoutHint::Horizontal);
            fcitx::KeyList selKeys;
            for (int i = 0; i < clamped; ++i) {
                selKeys.emplace_back(static_cast<fcitx::KeySym>(FcitxKey_1 + i));
            }
            list->setSelectionKey(selKeys);
            size_t added = 0;
            for (size_t i = 0; i < out->candidate_count; ++i) {
                if (out->candidates[i] && out->candidates[i][0] != '\0') {
                    list->append(std::make_unique<CedryuCandidateWord>(
                        out->candidates[i], i, factory, clamped, verticalList));
                    ++added;
                }
            }
            int highlight = (added > 0 && out->candidate_cursor >= 0)
                                ? std::min(out->candidate_cursor, static_cast<int>(added - 1))
                                : 0;
            list->setGlobalCursorIndex(highlight);
            panel.setCandidateList(std::move(list));
    }

    if (!toastMsg.empty()) {
        state->showToast(ic, toastMsg);
    } else {
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    }
    ic->updatePreedit();
}

class CedryuEngine : public fcitx::InputMethodEngineV2 {
public:
    explicit CedryuEngine(fcitx::Instance *instance)
        : instance_(instance),
          factory_([this](fcitx::InputContext &) { return new CedryuState(instance_); }) {
        reloadConfig();
        instance_->inputContextManager().registerProperty("cedryuState", &factory_);
    }

    const fcitx::Configuration *getConfig() const override { return &config_; }

    void setConfig(const fcitx::RawConfig &config) override {
        config_.load(config, true);
        fcitx::safeSaveAsIni(config_, kConfigFile);
        syncRustConfig();
        cedryu_reload_user_data();
    }

    const fcitx::Configuration *getConfigForInputMethod(
        const fcitx::InputMethodEntry &entry) const override {
        FCITX_UNUSED(entry);
        return &config_;
    }

    void setConfigForInputMethod(const fcitx::InputMethodEntry &entry,
                                 const fcitx::RawConfig &config) override {
        FCITX_UNUSED(entry);
        setConfig(config);
    }

    void reloadConfig() override {
        fcitx::readAsIni(config_, kConfigFile);
        syncRustConfig();
        cedryu_reload_user_data();
    }

    void keyEvent(const fcitx::InputMethodEntry &entry, fcitx::KeyEvent &keyEvent) override {
        FCITX_UNUSED(entry);
        auto *ic = keyEvent.inputContext();
        if (keyEvent.isRelease()) {
            const auto sym = keyEvent.key().sym();
            if ((sym == FcitxKey_Control_L || sym == FcitxKey_Control_R) &&
                pendingCommitIc_.get() == ic && !pendingCommitText_.empty()) {
                scheduleDeferredCommit(ic, 10000ULL);
            }
            return;
        }

        const auto &key = keyEvent.key();
        if (key.isModifier() ||
            key.states().test(fcitx::KeyState::Alt) ||
            key.states().test(fcitx::KeyState::Super)) {
            return;
        }

        const bool ctrl = key.states().test(fcitx::KeyState::Ctrl);
        bool sendCtrl = ctrl;
        uint32_t kind = CEDRYU_KEY_CHAR;
        uint32_t cp = 0;

        if (ctrl && (key.sym() == FcitxKey_slash || key.sym() == FcitxKey_KP_Divide)) {
            kind = CEDRYU_KEY_ASSISTANT;
            sendCtrl = false;
        } else if (key.check(FcitxKey_BackSpace)) kind = CEDRYU_KEY_BACKSPACE;
        else if (key.check(FcitxKey_Return) || key.check(FcitxKey_KP_Enter)) kind = CEDRYU_KEY_ENTER;
        else if (key.check(FcitxKey_Tab)) kind = CEDRYU_KEY_TAB;
        else if (key.check(FcitxKey_space)) kind = CEDRYU_KEY_SPACE;
        else if (key.check(FcitxKey_Escape)) kind = CEDRYU_KEY_ESCAPE;
        else if (key.check(FcitxKey_Left)) kind = CEDRYU_KEY_LEFT;
        else if (key.check(FcitxKey_Right)) kind = CEDRYU_KEY_RIGHT;
        else if (key.check(FcitxKey_Up)) kind = CEDRYU_KEY_UP;
        else if (key.check(FcitxKey_Down)) kind = CEDRYU_KEY_DOWN;
        else if (key.check(FcitxKey_Page_Up)) kind = CEDRYU_KEY_PAGE_UP;
        else if (key.check(FcitxKey_Page_Down)) kind = CEDRYU_KEY_PAGE_DOWN;
        else {
            cp = fcitx::Key::keySymToUnicode(key.sym());
            if (cp == 0) return;
        }

        if ((!ctrl || kind == CEDRYU_KEY_ASSISTANT) &&
            pendingCommitIc_.get() == ic && !pendingCommitText_.empty()) {
            flushPendingCommit();
        }
        auto *state = ic->propertyFor(&factory_);
        cedryu_session_set_app(state->session(), ic->program().c_str());
        if (!sendCtrl && ic->capabilityFlags().test(fcitx::CapabilityFlag::SurroundingText)) {
            const auto &st = ic->surroundingText();
            if (st.isValid()) {
                unsigned int caret = std::min(st.cursor(), st.anchor());
                std::string before = utf8TailBeforeCursor(st.text(), caret, 16);
                cedryu_session_set_surrounding(state->session(), before.c_str());
            }
        }
        std::unique_ptr<CedryuOutput, OutputDel> out(
            cedryu_process_key(state->session(), kind, cp, sendCtrl));
        if (!out || !out->handled) return;

        keyEvent.filterAndAccept();
        if (sendCtrl && out->commit_text && out->commit_text[0] != '\0') {
            if (pendingCommitIc_.get() != ic) {
                flushPendingCommit();
                pendingCommitIc_ = ic->watch();
            }
            if (pendingCommitTimer_) {
                pendingCommitTimer_->setEnabled(false);
            }
            pendingCommitText_ += out->commit_text;
            if (out->preedit_text && out->preedit_text[0] != '\0') {
                char *saved = out->commit_text;
                out->commit_text = nullptr;
                applyOutput(ic, &factory_, out.get(),
                            config_.candidatePageSize.value(),
                            config_.verticalCandidateList.value());
                out->commit_text = saved;
            } else {
                showPendingPreedit(ic);
            }
        } else {
            applyOutput(ic, &factory_, out.get(),
                        config_.candidatePageSize.value(),
                        config_.verticalCandidateList.value());
        }
    }

    void reset(const fcitx::InputMethodEntry &entry, fcitx::InputContextEvent &event) override {
        FCITX_UNUSED(entry);
        auto *ic = event.inputContext();
        if (pendingCommitIc_.get() == ic) {
            if (pendingCommitTimer_) pendingCommitTimer_->setEnabled(false);
            pendingCommitText_.clear();
        }
        ic->propertyFor(&factory_)->reset();
        ic->inputPanel().reset();
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        ic->updatePreedit();
    }

    void deactivate(const fcitx::InputMethodEntry &entry, fcitx::InputContextEvent &event) override {
        reset(entry, event);
    }

private:
    void syncRustConfig() const {
        CedryuRuntimeConfig cfg{};
        cfg.vertical_candidate_list = config_.verticalCandidateList.value();
        cfg.auto_switch_english = config_.autoSwitchEnglish.value();
        cfg.enable_autocomplete = config_.enableAutocomplete.value();
        cfg.enable_typo_correction = config_.enableTypoCorrection.value();
        cfg.smart_punctuation = config_.smartPunctuation.value();
        cfg.smart_helpers = config_.smartHelpers.value();
        cfg.auto_space_zh_en = config_.autoSpaceZhEn.value();
        cfg.enable_quick_punctuation = config_.enableQuickPunctuation.value();
        cfg.candidate_page_size = static_cast<uint32_t>(config_.candidatePageSize.value());
        cfg.feedback_threshold = static_cast<uint32_t>(config_.feedbackThreshold.value());
        cfg.enable_japanese = (config_.languageMode.value() == CedryuLanguageMode::Trilingual);
        cedryu_set_config(cfg);
    }

    void flushPendingCommit() {
        if (pendingCommitTimer_) {
            pendingCommitTimer_->setEnabled(false);
        }
        if (auto *target = pendingCommitIc_.get(); target && !pendingCommitText_.empty()) {
            std::string text = std::move(pendingCommitText_);
            pendingCommitText_.clear();
            target->inputPanel().reset();
            target->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
            target->updatePreedit();
            target->commitString(text);
        } else {
            pendingCommitText_.clear();
        }
    }

    void showPendingPreedit(fcitx::InputContext *ic) {
        auto &panel = ic->inputPanel();
        panel.reset();
        fcitx::Text preedit(pendingCommitText_, fcitx::TextFormatFlag::Underline);
        preedit.setCursor(static_cast<int>(preedit.textLength()));
        if (ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit)) {
            panel.setClientPreedit(preedit);
        } else {
            panel.setPreedit(preedit);
        }
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        ic->updatePreedit();
    }

    void scheduleDeferredCommit(fcitx::InputContext *ic, uint64_t delayUsec) {
        pendingCommitIc_ = ic->watch();
        struct timespec ts {};
        ::clock_gettime(CLOCK_MONOTONIC, &ts);
        uint64_t targetUsec = static_cast<uint64_t>(ts.tv_sec) * 1000000ULL +
                              static_cast<uint64_t>(ts.tv_nsec) / 1000ULL + delayUsec;
        pendingCommitTimer_ = instance_->eventLoop().addTimeEvent(
            CLOCK_MONOTONIC, targetUsec, 1000,
            [this](fcitx::EventSourceTime *event, uint64_t) {
                if (event) event->setEnabled(false);
                flushPendingCommit();
                return true;
            });
    }

    fcitx::Instance *instance_;
    CedryuConfig config_;
    fcitx::FactoryFor<CedryuState> factory_;
    fcitx::TrackableObjectReference<fcitx::InputContext> pendingCommitIc_;
    std::string pendingCommitText_;
    std::unique_ptr<fcitx::EventSourceTime> pendingCommitTimer_;
};

class CedryuEngineFactory : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new CedryuEngine(manager->instance());
    }
};

} // namespace

FCITX_ADDON_FACTORY(CedryuEngineFactory);
