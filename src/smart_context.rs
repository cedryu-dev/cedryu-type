// Copyright 2026 Cedryu Type Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

//! App-aware weighting, lightweight bigram context scoring, and
//! backspace-retype behavioral learning for Cedryu Type.

use std::time::{Duration, Instant};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum AppProfile {
    #[default]
    General,
    Coding,
    Chat,
}

impl AppProfile {
    pub fn from_app_name(app: &str) -> Self {
        let trimmed = app.trim();
        if trimmed.is_empty() {
            return Self::General;
        }
        let base = trimmed
            .rsplit(|c| c == '/' || c == '\\')
            .next()
            .unwrap_or(trimmed)
            .to_ascii_lowercase();
        let stem = base.strip_suffix(".exe").unwrap_or(&base);

        if matches!(
            stem,
            "code"
                | "code-oss"
                | "codium"
                | "cursor"
                | "windsurf"
                | "zed"
                | "vim"
                | "nvim"
                | "neovim"
                | "gvim"
                | "emacs"
                | "helix"
                | "hx"
                | "sublime_text"
                | "idea"
                | "idea64"
                | "clion"
                | "clion64"
                | "pycharm"
                | "pycharm64"
                | "rustrover"
                | "rustrover64"
                | "goland"
                | "webstorm"
                | "devenv"
                | "alacritty"
                | "kitty"
                | "wezterm"
                | "wezterm-gui"
                | "foot"
                | "konsole"
                | "gnome-terminal"
                | "gnome-terminal-server"
                | "xfce4-terminal"
                | "tilix"
                | "terminator"
                | "xterm"
                | "urxvt"
                | "wt"
                | "windowsterminal"
                | "powershell"
                | "pwsh"
                | "cmd"
                | "mintty"
                | "putty"
                | "warp"
                | "ghostty"
                | "tabby"
                | "hyper"
        ) || stem.contains("terminal")
            || stem.contains("vscode")
        {
            return Self::Coding;
        }

        if matches!(
            stem,
            "line"
                | "discord"
                | "telegram"
                | "telegram-desktop"
                | "slack"
                | "teams"
                | "ms-teams"
                | "signal"
                | "signal-desktop"
                | "whatsapp"
                | "wechat"
                | "skype"
                | "element"
                | "winword"
                | "soffice.bin"
                | "libreoffice"
                | "notion"
                | "obsidian"
        ) {
            return Self::Chat;
        }

        Self::General
    }
}

pub fn is_coding_short_token(low: &str) -> bool {
    matches!(
        low,
        "cd" | "ls"
            | "cp"
            | "mv"
            | "rm"
            | "ps"
            | "df"
            | "du"
            | "id"
            | "ip"
            | "io"
            | "os"
            | "db"
            | "ci"
            | "pr"
            | "ui"
            | "ux"
            | "js"
            | "ts"
            | "py"
            | "rs"
            | "go"
            | "sh"
            | "fn"
            | "ok"
            | "up"
            | "ai"
            | "vm"
            | "qa"
    )
}

pub fn is_tech_short_word(low: &str) -> bool {
    is_coding_short_token(low)
        || matches!(
            low,
            "git"
                | "api"
                | "sdk"
                | "cli"
                | "gui"
                | "ide"
                | "ssh"
                | "ssl"
                | "tls"
                | "url"
                | "uri"
                | "cpu"
                | "gpu"
                | "ram"
                | "ssd"
                | "usb"
                | "pdf"
                | "csv"
                | "tsv"
                | "xml"
                | "yml"
                | "sql"
                | "jwt"
                | "orm"
                | "llm"
                | "app"
                | "web"
                | "bug"
                | "fix"
                | "log"
                | "tag"
                | "env"
                | "cfg"
                | "src"
                | "bin"
                | "doc"
                | "dev"
                | "ops"
                | "mac"
                | "win"
                | "run"
                | "npm"
                | "pip"
        )
}

#[derive(Debug, Clone, Copy, Default)]
pub struct BigramSignal {
    pub en_boost: i32,
    pub jp_boost: i32,
}

fn extract_prev_english_word(before: &str) -> Option<(&str, bool)> {
    if before.is_empty() {
        return None;
    }
    let had_space = before.ends_with(' ') || before.ends_with('\t');
    let trimmed = before.trim_end_matches([' ', '\t']);
    if trimmed.is_empty() {
        return None;
    }
    let bytes = trimmed.as_bytes();
    let mut i = bytes.len();
    while i > 0 && bytes[i - 1].is_ascii_alphabetic() {
        i -= 1;
    }
    if i == bytes.len() {
        return None;
    }
    Some((&trimmed[i..], had_space))
}

fn has_zh_tech_verb_tail(before: &str) -> bool {
    let trimmed = before.trim_end_matches(' ');
    let mut chars = trimmed.chars().rev();
    let Some(c1) = chars.next() else {
        return false;
    };
    if matches!(
        c1,
        '用' | '裝' | '跑' | '推' | '寫' | '看' | '測' | '開' | '關' | '改' | '修' | '建'
            | '發' | '拉' | '合' | '切' | '升' | '降' | '包' | '轉' | '讀' | '傳' | '接'
    ) {
        return true;
    }
    if let Some(c2) = chars.next() {
        let pair: [char; 2] = [c2, c1];
        return matches!(
            pair,
            ['呼', '叫']
                | ['執', '行']
                | ['安', '裝']
                | ['更', '新']
                | ['測', '試']
                | ['部', '署']
                | ['編', '譯']
                | ['支', '援']
                | ['透', '過']
                | ['使', '用']
                | ['打', '開']
                | ['設', '定']
                | ['修', '正']
                | ['檢', '查']
        );
    }
    false
}

fn has_jp_kanji_context_tail(before: &str) -> bool {
    let trimmed = before.trim_end_matches(' ');
    if trimmed.is_empty() {
        return false;
    }
    const JP_TAILS: &[&str] = &[
        "日本語", "学生", "元気", "勉強", "本当", "電車", "駅",
        "有難う", "済みません", "お願い", "可愛い", "凄い",
    ];
    JP_TAILS.iter().any(|t| trimmed.ends_with(t))
}

pub fn evaluate_bigram(
    before: &str,
    raw_low: &str,
    has_en_dict: bool,
    app: AppProfile,
) -> BigramSignal {
    let mut sig = BigramSignal::default();

    match app {
        AppProfile::Coding => {
            if is_coding_short_token(raw_low) {
                sig.en_boost += 45;
            } else if has_en_dict {
                sig.en_boost += 20;
            }
        }
        AppProfile::Chat => {
            if raw_low.len() <= 2 && !matches!(raw_low, "ai" | "ok" | "ui") {
                sig.en_boost -= 20;
            }
        }
        AppProfile::General => {}
    }

    if let Some((prev_raw, had_space)) = extract_prev_english_word(before) {
        let prev = prev_raw.to_ascii_lowercase();
        if had_space {
            if raw_low == "to"
                && matches!(
                    prev.as_str(),
                    "go" | "going"
                        | "want"
                        | "wanted"
                        | "need"
                        | "try"
                        | "trying"
                        | "used"
                        | "have"
                        | "had"
                        | "how"
                        | "listen"
                        | "talk"
                        | "back"
                        | "up"
                        | "due"
                        | "next"
                        | "close"
                        | "thanks"
                        | "welcome"
                        | "able"
                )
            {
                sig.en_boost += 85;
            } else if matches!(
                prev.as_str(),
                "a" | "an"
                    | "the"
                    | "my"
                    | "your"
                    | "his"
                    | "her"
                    | "our"
                    | "their"
                    | "this"
                    | "that"
                    | "no"
                    | "any"
                    | "some"
                    | "new"
            ) && (has_en_dict || is_tech_short_word(raw_low))
            {
                sig.en_boost += 70;
            } else if matches!(
                prev.as_str(),
                "in" | "on"
                    | "at"
                    | "of"
                    | "for"
                    | "with"
                    | "from"
                    | "by"
                    | "into"
                    | "as"
                    | "is"
                    | "are"
                    | "was"
                    | "were"
                    | "be"
                    | "not"
                    | "can"
                    | "will"
                    | "should"
                    | "would"
                    | "could"
                    | "please"
                    | "have"
                    | "has"
                    | "had"
                    | "say"
                    | "said"
                    | "just"
                    | "let"
                    | "git"
                    | "cargo"
                    | "npm"
                    | "pip"
                    | "docker"
                    | "sudo"
            ) && (has_en_dict || is_tech_short_word(raw_low))
            {
                sig.en_boost += 75;
            }
        }
    }

    if has_zh_tech_verb_tail(before) && is_tech_short_word(raw_low) {
        sig.en_boost += 80;
    }

    if has_jp_kanji_context_tail(before) {
        sig.jp_boost += 60;
    }

    sig
}

const RETYPE_BACKSPACE_WINDOW: Duration = Duration::from_secs(5);
const RETYPE_COMMIT_WINDOW: Duration = Duration::from_secs(8);

#[derive(Debug, Clone)]
struct CommitSnap {
    raw_low: String,
    lang_tag: u8,
    backspaced: bool,
    ts: Instant,
}

#[derive(Debug, Default, Clone)]
pub struct RetypeTracker {
    last: Option<CommitSnap>,
}

impl RetypeTracker {
    pub fn new() -> Self {
        Self { last: None }
    }

    pub fn record_commit(&mut self, raw: &str, lang_tag: u8, committed_text: &str) {
        self.record_commit_at(raw, lang_tag, committed_text, Instant::now());
    }

    pub fn record_commit_at(
        &mut self,
        raw: &str,
        lang_tag: u8,
        committed_text: &str,
        now: Instant,
    ) {
        let trimmed = raw.trim();
        let char_len = committed_text.trim().chars().count();
        if trimmed.is_empty() || char_len == 0 {
            return;
        }
        self.last = Some(CommitSnap {
            raw_low: trimmed.to_ascii_lowercase(),
            lang_tag,
            backspaced: false,
            ts: now,
        });
    }

    pub fn on_passthrough_backspace(&mut self) {
        self.on_passthrough_backspace_at(Instant::now());
    }

    pub fn on_passthrough_backspace_at(&mut self, now: Instant) {
        let Some(snap) = &mut self.last else {
            return;
        };
        if now.saturating_duration_since(snap.ts) > RETYPE_BACKSPACE_WINDOW {
            self.last = None;
            return;
        }
        snap.backspaced = true;
        snap.ts = now;
    }

    /// Returns true when `raw` matches a recently backspaced commit and `new_lang_tag` differs.
    pub fn check_and_consume_retype(&mut self, raw: &str, new_lang_tag: u8) -> bool {
        self.check_and_consume_retype_at(raw, new_lang_tag, Instant::now())
    }

    pub fn check_and_consume_retype_at(
        &mut self,
        raw: &str,
        new_lang_tag: u8,
        now: Instant,
    ) -> bool {
        let Some(snap) = &self.last else {
            return false;
        };
        if !snap.backspaced || now.saturating_duration_since(snap.ts) > RETYPE_COMMIT_WINDOW {
            return false;
        }
        let low = raw.trim().to_ascii_lowercase();
        if !low.is_empty() && low == snap.raw_low && new_lang_tag != snap.lang_tag {
            self.last = None;
            return true;
        }
        false
    }
}
