// Copyright 2026 Cedryu Type Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Offline language-judgment helpers + AI-like tone rewriter & anonymous personal style fingerprint.

use std::fs;
use std::path::PathBuf;

// ============================================================
// Part 1: 判斷演算法強化輔助（IDE 註解、句界衰減、技術縮寫）
// ============================================================

/// 偵測游標前文是否位於程式碼註解內（//, ///, /*, #, --, <!--）
pub fn is_ide_comment_context(before: &str) -> bool {
    let line = before.rsplit(['\n', '\r']).next().unwrap_or(before);
    let trimmed = line.trim_start();
    if trimmed.starts_with("//")
        || trimmed.starts_with('#')
        || trimmed.starts_with("/*")
        || trimmed.starts_with("* ")
        || trimmed.starts_with("-- ")
        || trimmed.starts_with("<!--")
    {
        return true;
    }
    if let Some(pos) = line.rfind("//") {
        let prev_colon = pos > 0 && line.as_bytes()[pos - 1] == b':';
        if !prev_colon {
            return true;
        }
    }
    if let Some(pos) = line.rfind("/*") {
        if !line[pos + 2..].contains("*/") {
            return true;
        }
    }
    false
}

/// 偵測游標前文是否剛結束一個完整句子（用於平滑衰減英文/日文黏著動量）
pub fn is_sentence_boundary(before: &str) -> bool {
    let trimmed = before.trim_end_matches([' ', '\t']);
    let Some(last) = trimmed.chars().last() else {
        return false;
    };
    matches!(last, '。' | '！' | '？' | '；' | '\n' | '\r' | '!' | '?')
}

/// 常見技術縮寫（即使剛好落在注音鍵位上或不在萬字詞庫中，也應優先視為英文）
pub fn is_tech_acronym(low: &str) -> bool {
    matches!(
        low,
        "tui" | "gui" | "cli" | "api" | "sdk" | "abi" | "ffi" | "tsf" | "dpi" | "ime"
            | "jwt" | "ssh" | "tls" | "ssl" | "dns" | "tcp" | "udp" | "rpc" | "sql" | "orm"
            | "xml" | "yml" | "yaml" | "toml" | "json" | "wasm" | "grpc" | "tsx" | "jsx"
            | "css" | "svg" | "png" | "jpg" | "pdf" | "csv" | "tsv" | "ini" | "exe" | "dll"
            | "pdb" | "msi" | "deb" | "rpm" | "aur" | "npm" | "npx" | "pip" | "uv" | "git"
            | "vim" | "fzf" | "awk" | "sed" | "gcc" | "gdb" | "lldb" | "msvc" | "llvm"
            | "utf" | "gpu" | "cpu" | "ram" | "ssd" | "nvme" | "bios" | "uefi" | "wsl"
            | "nginx" | "kubectl" | "docker" | "fcitx" | "winget" | "bcrypt" | "winhttp"
    )
}

// ============================================================
// Part 2: 個人語氣指紋（僅存匿名統計數字至 user_style.tsv，不存原文）
// ============================================================

#[derive(Clone, Debug, Default)]
pub struct UserStyleProfile {
    path: Option<PathBuf>,
    dirty_obs: u32,
    pub total_zh_sentences: u32,
    pub ending_tilde: u32,
    pub ending_exclaim: u32,
    pub ending_period: u32,
    pub ending_bare: u32,
    pub particle_o: u32,
    pub particle_la: u32,
    pub particle_ne: u32,
    pub laugh_haha: u32,
    pub polite_thanks: u32,
    pub polite_hardwork: u32,
    pub pangu_spaced: u32,
    pub pangu_tight: u32,
}

impl UserStyleProfile {
    pub fn load(path: Option<PathBuf>) -> Self {
        let mut prof = Self {
            path,
            ..Default::default()
        };
        let Some(content) = prof.path.as_ref().and_then(|p| fs::read_to_string(p).ok()) else {
            return prof;
        };
        for line in content.lines() {
            let mut parts = line.split('\t');
            let (Some(k), Some(v)) = (parts.next(), parts.next()) else {
                continue;
            };
            let Ok(n) = v.trim().parse::<u32>() else {
                continue;
            };
            match k.trim() {
                "total_zh_sentences" => prof.total_zh_sentences = n,
                "ending_tilde" => prof.ending_tilde = n,
                "ending_exclaim" => prof.ending_exclaim = n,
                "ending_period" => prof.ending_period = n,
                "ending_bare" => prof.ending_bare = n,
                "particle_o" => prof.particle_o = n,
                "particle_la" => prof.particle_la = n,
                "particle_ne" => prof.particle_ne = n,
                "laugh_haha" => prof.laugh_haha = n,
                "polite_thanks" => prof.polite_thanks = n,
                "polite_hardwork" => prof.polite_hardwork = n,
                "pangu_spaced" => prof.pangu_spaced = n,
                "pangu_tight" => prof.pangu_tight = n,
                _ => {}
            }
        }
        prof
    }

    #[cfg(test)]
    pub fn in_memory() -> Self {
        Self::default()
    }

    pub fn observe_committed(&mut self, text: &str) {
        let trimmed = text.trim();
        if trimmed.is_empty() || trimmed.starts_with('\x01') {
            return;
        }
        let chars: Vec<char> = trimmed.chars().collect();
        let cjk_count = chars.iter().filter(|&&c| is_cjk(c)).count();
        if cjk_count < 2 {
            return;
        }

        // 觀察中英混排留白習慣
        for w in chars.windows(2) {
            if (is_cjk(w[0]) && w[1].is_ascii_alphanumeric())
                || (w[0].is_ascii_alphanumeric() && is_cjk(w[1]))
            {
                self.pangu_tight = self.pangu_tight.saturating_add(1);
            }
        }
        for w in chars.windows(3) {
            if w[1] == ' '
                && ((is_cjk(w[0]) && w[2].is_ascii_alphanumeric())
                    || (w[0].is_ascii_alphanumeric() && is_cjk(w[2])))
            {
                self.pangu_spaced = self.pangu_spaced.saturating_add(1);
            }
        }

        // 觀察語尾標點與語氣詞
        self.total_zh_sentences = self.total_zh_sentences.saturating_add(1);
        match chars.last().copied() {
            Some('～' | '~') => self.ending_tilde = self.ending_tilde.saturating_add(1),
            Some('！' | '!') => self.ending_exclaim = self.ending_exclaim.saturating_add(1),
            Some('。') => self.ending_period = self.ending_period.saturating_add(1),
            Some(c) if is_cjk(c) => self.ending_bare = self.ending_bare.saturating_add(1),
            _ => {}
        }

        if trimmed.contains('喔') || trimmed.contains('哦') {
            self.particle_o = self.particle_o.saturating_add(1);
        }
        if trimmed.contains('啦') || trimmed.contains('囉') {
            self.particle_la = self.particle_la.saturating_add(1);
        }
        if trimmed.contains('呢') || trimmed.contains('耶') {
            self.particle_ne = self.particle_ne.saturating_add(1);
        }
        if trimmed.contains("哈哈") || trimmed.contains("XD") || trimmed.contains("xd") {
            self.laugh_haha = self.laugh_haha.saturating_add(1);
        }
        if trimmed.contains("感謝") || trimmed.contains("謝謝") || trimmed.contains("麻煩") {
            self.polite_thanks = self.polite_thanks.saturating_add(1);
        }
        if trimmed.contains("辛苦") || trimmed.contains("不好意思") {
            self.polite_hardwork = self.polite_hardwork.saturating_add(1);
        }

        self.dirty_obs = self.dirty_obs.saturating_add(1);
        if self.dirty_obs >= 8 {
            self.dirty_obs = 0;
            self.save();
        }
    }

    pub fn save(&self) {
        let Some(path) = &self.path else { return };
        if let Some(dir) = path.parent() {
            let _ = fs::create_dir_all(dir);
        }
        let content = format!(
            "total_zh_sentences\t{}\n\
             ending_tilde\t{}\n\
             ending_exclaim\t{}\n\
             ending_period\t{}\n\
             ending_bare\t{}\n\
             particle_o\t{}\n\
             particle_la\t{}\n\
             particle_ne\t{}\n\
             laugh_haha\t{}\n\
             polite_thanks\t{}\n\
             polite_hardwork\t{}\n\
             pangu_spaced\t{}\n\
             pangu_tight\t{}\n",
            self.total_zh_sentences,
            self.ending_tilde,
            self.ending_exclaim,
            self.ending_period,
            self.ending_bare,
            self.particle_o,
            self.particle_la,
            self.particle_ne,
            self.laugh_haha,
            self.polite_thanks,
            self.polite_hardwork,
            self.pangu_spaced,
            self.pangu_tight,
        );
        let _ = fs::write(path, content);
    }

    pub fn preferred_ending(&self) -> &'static str {
        let best = [
            (self.ending_tilde, "～"),
            (self.ending_exclaim, "！"),
            (self.ending_period, "。"),
            (self.ending_bare, ""),
        ]
        .into_iter()
        .max_by_key(|(c, _)| *c)
        .unwrap_or((0, "～"));
        if best.0 == 0 {
            "～"
        } else {
            best.1
        }
    }

    pub fn preferred_particle(&self) -> Option<&'static str> {
        let best = [
            (self.particle_o, "喔"),
            (self.particle_la, "啦"),
            (self.particle_ne, "呢"),
        ]
        .into_iter()
        .max_by_key(|(c, _)| *c)
        .unwrap_or((0, ""));
        if best.0 >= 2 && best.0 * 4 >= self.total_zh_sentences.max(1) {
            Some(best.1)
        } else {
            None
        }
    }

    pub fn prefers_pangu_space(&self) -> bool {
        self.pangu_spaced > self.pangu_tight
    }

    pub fn summary_badge(&self) -> String {
        if self.total_zh_sentences < 5 {
            return format!("已學習 {} 句・自然台灣口吻", self.total_zh_sentences);
        }
        let mut parts = Vec::new();
        let end = self.preferred_ending();
        parts.push(if end.is_empty() {
            "無標點留白".to_string()
        } else {
            format!("偏好「{end}」結尾")
        });
        if let Some(p) = self.preferred_particle() {
            parts.push(format!("常用「{p}」"));
        }
        if self.polite_hardwork > self.polite_thanks && self.polite_hardwork >= 2 {
            parts.push("常說「辛苦了」".to_string());
        } else if self.polite_thanks >= 2 {
            parts.push("常說「感謝」".to_string());
        }
        if self.prefers_pangu_space() {
            parts.push("中英留白".to_string());
        }
        parts.join("・")
    }
}

// ============================================================
// Part 3: 類 AI 離線語氣改寫引擎（6 種模式）
// ============================================================

pub const MODE_STYLE_MIMIC: u32 = 0;
pub const MODE_BUSINESS_POLITE: u32 = 1;
pub const MODE_WARM_FRIENDLY: u32 = 2;
pub const MODE_CONCISE_BULLETS: u32 = 3;
pub const MODE_CASUAL_SOCIAL: u32 = 4;
pub const MODE_ENGLISH_PRO: u32 = 5;

#[derive(Clone, Debug)]
pub struct RewriteResult {
    pub ok: bool,
    pub status: String,
    pub output: String,
}

fn is_cjk(c: char) -> bool {
    matches!(c as u32, 0x4E00..=0x9FFF | 0x3400..=0x4DBF | 0xF900..=0xFAFF)
}

fn looks_like_url_or_code(s: &str) -> bool {
    let low = s.to_ascii_lowercase();
    if low.starts_with("http://") || low.starts_with("https://") || low.starts_with("ftp://") {
        return !s.contains(' ') && !s.contains('\n');
    }
    if s.starts_with("```") || s.contains("\n```") {
        return true;
    }
    let code_chars = s
        .chars()
        .filter(|&c| matches!(c, '{' | '}' | ';' | '=' | '<' | '>' | '[' | ']'))
        .count();
    let total = s.chars().count().max(1);
    code_chars >= 6 && code_chars * 100 / total >= 12
}

fn is_mostly_english(s: &str) -> bool {
    let mut en = 0usize;
    let mut cjk = 0usize;
    for c in s.chars() {
        if c.is_ascii_alphabetic() {
            en += 1;
        } else if is_cjk(c) {
            cjk += 1;
        }
    }
    en > 0 && cjk == 0
}

fn strip_trailing_punct(s: &str) -> &str {
    s.trim_end_matches(|c: char| {
        matches!(
            c,
            '。' | '！' | '？' | '～' | '~' | '!' | '?' | '.' | '，' | ',' | ' ' | '\t'
        )
    })
}

fn apply_pangu_spacing(s: &str) -> String {
    let chars: Vec<char> = s.chars().collect();
    let mut out = String::with_capacity(s.len() + 8);
    for (i, &c) in chars.iter().enumerate() {
        if i > 0 {
            let prev = chars[i - 1];
            if (is_cjk(prev) && c.is_ascii_alphanumeric())
                || (prev.is_ascii_alphanumeric() && is_cjk(c))
            {
                out.push(' ');
            }
        }
        out.push(c);
    }
    out
}

fn replace_pairs(mut s: String, pairs: &[(&str, &str)]) -> String {
    for &(from, to) in pairs {
        if s.contains(from) {
            s = s.replace(from, to);
        }
    }
    s
}

fn rewrite_english_pro(input: &str) -> String {
    let mut s = input.trim().to_string();
    let word_map = [
        ("pls", "please"),
        ("plz", "please"),
        ("thx", "thank you"),
        ("ty", "thank you"),
        ("asap", "at your earliest convenience"),
        ("fyi", "for your information,"),
        ("idk", "I am not certain"),
        ("im", "I'm"),
        ("ive", "I've"),
        ("dont", "don't"),
        ("cant", "cannot"),
        ("wont", "will not"),
        ("gonna", "going to"),
        ("wanna", "want to"),
        ("u", "you"),
        ("ur", "your"),
        ("btw", "by the way,"),
    ];

    let mut tokens: Vec<String> = Vec::new();
    for raw in s.split_whitespace() {
        let trimmed = raw.trim_matches(|c: char| !c.is_ascii_alphanumeric() && c != '\'');
        let prefix_len = raw.find(trimmed).unwrap_or(0);
        let prefix = &raw[..prefix_len];
        let suffix = &raw[prefix_len + trimmed.len()..];
        let low = trimmed.to_ascii_lowercase();
        let replaced = word_map
            .iter()
            .find(|(k, _)| *k == low)
            .map(|(_, v)| (*v).to_string())
            .unwrap_or_else(|| trimmed.to_string());
        tokens.push(format!("{prefix}{replaced}{suffix}"));
    }
    s = tokens.join(" ");
    s = replace_pairs(
        s,
        &[
            ("check this", "review this"),
            ("tell me", "please let me know"),
            ("send me", "could you please share"),
            ("fix this", "resolve this issue"),
        ],
    );

    let mut chars = s.chars();
    let mut cap = String::with_capacity(s.len() + 24);
    if let Some(first) = chars.next() {
        for uc in first.to_uppercase() {
            cap.push(uc);
        }
        cap.push_str(chars.as_str());
    }
    let low = cap.to_ascii_lowercase();
    if low.starts_with("please ")
        && !low.starts_with("please let")
        && !low.starts_with("please note")
        && !low.ends_with('?')
    {
        let body = cap.trim_start_matches("Please ").trim_start_matches("please ");
        cap = format!("Could you please {body}");
        if !cap.ends_with('?') {
            cap = format!("{}?", cap.trim_end_matches('.'));
        }
    } else if !matches!(cap.chars().last(), Some('.' | '!' | '?')) {
        cap.push('.');
    }
    cap
}

fn rewrite_business_polite(input: &str) -> String {
    if is_mostly_english(input) {
        return rewrite_english_pro(input);
    }
    let mut s = input.trim().to_string();
    let is_question = s.ends_with('?') || s.ends_with('？') || s.contains("可以嗎") || s.contains("方便嗎");
    s = replace_pairs(
        s,
        &[
            ("幫我看一下", "再麻煩您撥冗協助確認"),
            ("幫我確認一下", "再麻煩您撥冗協助確認"),
            ("幫我改一下", "再麻煩您協助調整"),
            ("幫我處理一下", "再麻煩您協助處理"),
            ("幫我", "再麻煩您協助"),
            ("看一下", "撥冗確認"),
            ("給我", "再麻煩您提供給我"),
            ("傳給我", "再麻煩您提供給我"),
            ("盡快", "方便時優先"),
            ("快點", "再麻煩您抽空優先"),
            ("馬上", "盡速"),
            ("沒辦法", "目前較不方便"),
            ("不行", "目前可能較難配合"),
            ("沒問題", "沒問題，已收到並將盡速處理"),
            ("知道了", "已收到，感謝您的告知"),
            ("了解", "已收到並了解"),
            ("什麼時候", "請問預計何時"),
            ("為什麼", "想向您請教為何"),
            ("可以嗎", ""),
            ("好不好", ""),
            ("喔", ""),
            ("哦", ""),
            ("啦", ""),
            ("～", ""),
            ("~", ""),
        ],
    );
    let core = strip_trailing_punct(&s).trim();
    if core.is_empty() {
        return input.trim().to_string();
    }
    let mut out = String::new();
    let has_greeting = core.starts_with("您好")
        || core.starts_with("你好")
        || core.starts_with("請問")
        || core.starts_with("不好意思")
        || core.starts_with("Hi")
        || core.starts_with("Dear");
    if !has_greeting {
        out.push_str("您好，");
    }
    out.push_str(core);
    if is_question && !core.contains("感謝") {
        out.push_str("，再麻煩您撥冗回覆，感謝！");
    } else if !core.contains("感謝") && !core.contains("謝謝") {
        out.push_str("，感謝您的協助！");
    } else {
        out.push('！');
    }
    out
}

fn rewrite_warm_friendly(input: &str) -> String {
    if is_mostly_english(input) {
        let core = strip_trailing_punct(input.trim());
        return format!("Hey, {core} — appreciate your help!");
    }
    let mut s = input.trim().to_string();
    let is_question = s.ends_with('?') || s.ends_with('？');
    s = replace_pairs(
        s,
        &[
            ("不行", "這邊可能有點不太方便"),
            ("不要", "可以先不用"),
            ("快點", "有空再麻煩一下"),
            ("馬上", "方便的時候再"),
            ("給我", "再麻煩傳給我一下"),
            ("看一下", "有空幫我看一下"),
            ("做完", "處理好"),
            ("您好，", "哈囉，"),
            ("煩請", "再麻煩"),
            ("撥冗", "抽空"),
        ],
    );
    let core = strip_trailing_punct(&s).trim();
    if core.is_empty() {
        return input.trim().to_string();
    }
    let mut out = String::from(core);
    if is_question {
        if !out.ends_with("嗎") && !out.ends_with("呢") {
            out.push_str("方便嗎");
        }
        out.push('？');
    } else {
        if !out.ends_with('喔') && !out.ends_with('囉') && !out.ends_with('呢') {
            out.push('喔');
        }
        if !out.contains("辛苦") && !out.contains("謝謝") && !out.contains("感謝") {
            out.push_str("，辛苦了～");
        } else {
            out.push('～');
        }
    }
    out
}

fn rewrite_concise_bullets(input: &str) -> String {
    let mut s = input.trim().to_string();
    s = replace_pairs(
        s,
        &[
            ("其實就是", ""),
            ("然後那個", ""),
            ("基本上來說", ""),
            ("基本上", ""),
            ("老實說", ""),
            ("就是說", ""),
            ("我覺得說", ""),
            ("大概就是", ""),
            ("不好意思打擾一下", ""),
            ("請問一下", ""),
            ("然後", "\n"),
            ("另外", "\n"),
            ("還有就是", "\n"),
            ("還有", "\n"),
            ("而且", "\n"),
            ("最後", "\n"),
        ],
    );

    let mut raw_parts: Vec<String> = Vec::new();
    let mut cur = String::new();
    for ch in s.chars() {
        if matches!(ch, '\n' | '\r' | '。' | '；' | ';' | '！' | '!') {
            let t = cur.trim().trim_start_matches(['•', '-', '*', '·', '，', ',']).trim();
            if !t.is_empty() {
                raw_parts.push(t.to_string());
            }
            cur.clear();
        } else {
            cur.push(ch);
        }
    }
    let tail = cur.trim().trim_start_matches(['•', '-', '*', '·', '，', ',']).trim();
    if !tail.is_empty() {
        raw_parts.push(tail.to_string());
    }

    // 若仍為單一長句，依逗號拆分成重點
    if raw_parts.len() == 1 && raw_parts[0].chars().count() > 24 {
        let single = raw_parts.remove(0);
        for seg in single.split(['，', ',']) {
            let t = seg.trim();
            if !t.is_empty() {
                raw_parts.push(t.to_string());
            }
        }
    }

    if raw_parts.is_empty() {
        return input.trim().to_string();
    }
    raw_parts
        .into_iter()
        .map(|p| format!("• {p}"))
        .collect::<Vec<_>>()
        .join("\n")
}

fn rewrite_casual_social(input: &str) -> String {
    if is_mostly_english(input) {
        let core = strip_trailing_punct(input.trim());
        return format!("Quick update: {core}!");
    }
    let mut s = input.trim().to_string();
    s = replace_pairs(
        s,
        &[
            ("您好，", "哈囉～"),
            ("您好", "哈囉"),
            ("非常感謝您的協助", "超感謝幫忙"),
            ("非常感謝", "超感謝"),
            ("感謝您的告知", "謝啦收到"),
            ("煩請", "拜託"),
            ("撥冗", "抽空"),
            ("協助確認", "幫忙看一下"),
            ("確認", "看一下"),
            ("告知", "說一下"),
            ("目前", "現在"),
            ("因此", "所以"),
            ("此外", "順便一提"),
        ],
    );
    let core = strip_trailing_punct(&s).trim();
    if core.is_empty() {
        return input.trim().to_string();
    }
    if core.ends_with('？') || core.ends_with('?') {
        core.to_string()
    } else {
        format!("{core}！")
    }
}

fn rewrite_style_mimic(input: &str, profile: &UserStyleProfile) -> (String, String) {
    if is_mostly_english(input) {
        return (
            rewrite_english_pro(input),
            "已套用英文自然潤飾".to_string(),
        );
    }
    let mut s = input.trim().to_string();
    let is_question = s.ends_with('?') || s.ends_with('？');
    // 先把過度書面/翻譯腔柔化成自然台灣口語基底
    s = replace_pairs(
        s,
        &[
            ("煩請您", "再麻煩"),
            ("煩請", "再麻煩"),
            ("撥冗", "抽空"),
            ("敬請見諒", "不好意思"),
            ("不勝感激", "非常感謝"),
            ("盡快予以回覆", "方便時再回我"),
            ("進行確認", "確認一下"),
            ("進行處理", "處理一下"),
            ("非常感謝您的協助", "感謝幫忙"),
        ],
    );
    if profile.prefers_pangu_space() {
        s = apply_pangu_spacing(&s);
    }
    let core = strip_trailing_punct(&s).trim();
    if core.is_empty() {
        return (input.trim().to_string(), "內容無須調整".to_string());
    }

    let mut out = String::from(core);
    if is_question {
        out.push('？');
    } else {
        if let Some(p) = profile.preferred_particle() {
            if !out.ends_with('喔') && !out.ends_with('哦') && !out.ends_with('啦') && !out.ends_with('囉') && !out.ends_with('呢') {
                out.push_str(p);
            }
        }
        let has_polite = out.contains("感謝") || out.contains("謝謝") || out.contains("辛苦");
        if !has_polite && (out.contains("麻煩") || out.contains("幫我") || out.contains("請")) {
            if profile.polite_hardwork > profile.polite_thanks && profile.polite_hardwork >= 2 {
                out.push_str("，辛苦了");
            } else if profile.polite_thanks >= 2 {
                out.push_str("，感謝");
            }
        }
        out.push_str(profile.preferred_ending());
    }

    let status = format!("已模仿個人語氣（{}）", profile.summary_badge());
    (out, status)
}

pub fn rewrite_text(mode: u32, input: &str, profile: &UserStyleProfile) -> RewriteResult {
    let trimmed = input.trim();
    if trimmed.is_empty() {
        return RewriteResult {
            ok: false,
            status: "剪貼簿是空的，請先複製要潤飾的文字".to_string(),
            output: String::new(),
        };
    }
    if looks_like_url_or_code(trimmed) {
        return RewriteResult {
            ok: false,
            status: "剪貼簿看起來是網址或程式碼，已略過語氣潤飾".to_string(),
            output: String::new(),
        };
    }

    match mode {
        MODE_STYLE_MIMIC => {
            let (out, status) = rewrite_style_mimic(trimmed, profile);
            RewriteResult { ok: true, status, output: out }
        }
        MODE_BUSINESS_POLITE => RewriteResult {
            ok: true,
            status: "已轉為商務禮貌語氣".to_string(),
            output: rewrite_business_polite(trimmed),
        },
        MODE_WARM_FRIENDLY => RewriteResult {
            ok: true,
            status: "已轉為親切柔和語氣".to_string(),
            output: rewrite_warm_friendly(trimmed),
        },
        MODE_CONCISE_BULLETS => RewriteResult {
            ok: true,
            status: "已整理為精簡重點條列".to_string(),
            output: rewrite_concise_bullets(trimmed),
        },
        MODE_CASUAL_SOCIAL => RewriteResult {
            ok: true,
            status: "已轉為輕鬆社群語氣".to_string(),
            output: rewrite_casual_social(trimmed),
        },
        MODE_ENGLISH_PRO => RewriteResult {
            ok: true,
            status: "已套用英文職場潤飾".to_string(),
            output: rewrite_english_pro(trimmed),
        },
        _ => RewriteResult {
            ok: false,
            status: "未知的潤飾模式".to_string(),
            output: String::new(),
        },
    }
}
