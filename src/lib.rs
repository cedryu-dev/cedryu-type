// Copyright 2026 Cedryu Type Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

use std::collections::HashMap;
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::fs;
use std::path::PathBuf;
use std::ptr;

#[link(name = "chewing")]
extern "C" {
    fn chewing_new() -> *mut c_void;
    fn chewing_delete(ctx: *mut c_void);
    fn chewing_free(ptr: *mut c_void);
    fn chewing_set_KBType(ctx: *mut c_void, kbtype: c_int) -> c_int;
    fn chewing_set_maxChiSymbolLen(ctx: *mut c_void, n: c_int);
    fn chewing_set_candPerPage(ctx: *mut c_void, n: c_int);
    fn chewing_set_selKey(ctx: *mut c_void, selkeys: *const c_int, len: c_int);
    fn chewing_set_phraseChoiceRearward(ctx: *mut c_void, mode: c_int);
    fn chewing_set_autoShiftCur(ctx: *mut c_void, mode: c_int);
    fn chewing_handle_Default(ctx: *mut c_void, key: c_int) -> c_int;
    fn chewing_handle_Space(ctx: *mut c_void) -> c_int;
    fn chewing_handle_Enter(ctx: *mut c_void) -> c_int;
    fn chewing_handle_Backspace(ctx: *mut c_void) -> c_int;
    fn chewing_handle_Esc(ctx: *mut c_void) -> c_int;
    fn chewing_handle_Tab(ctx: *mut c_void) -> c_int;
    fn chewing_handle_Left(ctx: *mut c_void) -> c_int;
    fn chewing_handle_Right(ctx: *mut c_void) -> c_int;
    fn chewing_handle_Down(ctx: *mut c_void) -> c_int;
    fn chewing_handle_PageUp(ctx: *mut c_void) -> c_int;
    fn chewing_handle_PageDown(ctx: *mut c_void) -> c_int;
    fn chewing_clean_bopomofo_buf(ctx: *mut c_void) -> c_int;
    fn chewing_clean_preedit_buf(ctx: *mut c_void) -> c_int;
    fn chewing_buffer_Len(ctx: *mut c_void) -> c_int;
    fn chewing_buffer_String(ctx: *mut c_void) -> *mut c_char;
    fn chewing_cursor_Current(ctx: *mut c_void) -> c_int;
    fn chewing_commit_Check(ctx: *mut c_void) -> c_int;
    fn chewing_commit_String(ctx: *mut c_void) -> *mut c_char;
    fn chewing_cand_CheckDone(ctx: *mut c_void) -> c_int;
    fn chewing_cand_TotalChoice(ctx: *mut c_void) -> c_int;
    fn chewing_cand_CurrentPage(ctx: *mut c_void) -> c_int;
    fn chewing_cand_ChoicePerPage(ctx: *mut c_void) -> c_int;
    fn chewing_cand_string_by_index_static(ctx: *mut c_void, index: c_int) -> *const c_char;
    fn chewing_cand_choose_by_index(ctx: *mut c_void, index: c_int) -> c_int;
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InputLang {
    Zhuyin,
    English,
}

/// 標準 US QWERTY 鍵盤對應大千式注音
fn map_dachen(ch: char) -> Option<char> {
    Some(match ch.to_ascii_lowercase() {
        '1' => 'ㄅ', 'q' => 'ㄆ', 'a' => 'ㄇ', 'z' => 'ㄈ',
        '2' => 'ㄉ', 'w' => 'ㄊ', 's' => 'ㄋ', 'x' => 'ㄌ',
        'e' => 'ㄍ', 'd' => 'ㄎ', 'c' => 'ㄏ',
        'r' => 'ㄐ', 'f' => 'ㄑ', 'v' => 'ㄒ',
        '5' => 'ㄓ', 't' => 'ㄔ', 'g' => 'ㄕ', 'b' => 'ㄖ',
        'y' => 'ㄗ', 'h' => 'ㄘ', 'n' => 'ㄙ',
        'u' => 'ㄧ', 'j' => 'ㄨ', 'm' => 'ㄩ',
        '8' => 'ㄚ', 'i' => 'ㄛ', 'k' => 'ㄜ', ',' => 'ㄝ',
        '9' => 'ㄞ', 'o' => 'ㄟ', 'l' => 'ㄠ', '.' => 'ㄡ',
        '0' => 'ㄢ', 'p' => 'ㄣ', ';' => 'ㄤ', '/' => 'ㄥ',
        '-' => 'ㄦ',
        '6' => 'ˊ', '3' => 'ˇ', '4' => 'ˋ', '7' => '˙',
        _ => return None,
    })
}

fn quick_punctuation(ch: char) -> Option<&'static str> {
    match ch {
        ',' => Some("，"), '.' => Some("。"), ';' => Some("；"), ':' => Some("："),
        '?' => Some("？"), '!' => Some("！"), '\'' => Some("、"), '[' => Some("「"),
        ']' => Some("」"), '{' => Some("『"), '}' => Some("』"), '(' => Some("（"),
        ')' => Some("）"), '`' => Some("・"),
        _ => None,
    }
}

pub fn keys_to_bopomofo(keys: &str) -> Option<String> {
    let mut out = String::with_capacity(keys.len() * 3);
    for ch in keys.chars() {
        out.push(map_dachen(ch)?);
    }
    Some(out)
}

#[derive(Default)]
struct BpmfParts {
    init: Option<char>,
    med: Option<char>,
    fin: Option<char>,
    has_tone: bool,
}

fn parse_bopomofo(keys: &str) -> Option<BpmfParts> {
    let bpmf = keys_to_bopomofo(keys)?;
    if bpmf.is_empty() { return None; }

    let mut stage = 0u8;
    let mut p = BpmfParts::default();
    for ch in bpmf.chars() {
        if "ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙ".contains(ch) {
            if stage > 0 { return None; }
            p.init = Some(ch); stage = 1;
        } else if matches!(ch, 'ㄧ' | 'ㄨ' | 'ㄩ') {
            if stage > 1 { return None; }
            p.med = Some(ch); stage = 2;
        } else if "ㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ".contains(ch) {
            if stage > 2 { return None; }
            p.fin = Some(ch); stage = 3;
        } else if matches!(ch, 'ˊ' | 'ˇ' | 'ˋ' | '˙') {
            if stage == 0 || stage == 4 { return None; }
            p.has_tone = true; stage = 4;
        } else {
            return None;
        }
    }

    if let (Some(i), Some(m)) = (p.init, p.med) {
        if matches!(
            (i, m),
            ('ㄅ','ㄩ')|('ㄆ','ㄩ')|('ㄇ','ㄩ')|('ㄈ','ㄧ')|('ㄈ','ㄩ')|
            ('ㄉ','ㄩ')|('ㄊ','ㄩ')|('ㄍ','ㄧ')|('ㄍ','ㄩ')|('ㄎ','ㄧ')|
            ('ㄎ','ㄩ')|('ㄏ','ㄧ')|('ㄏ','ㄩ')|('ㄓ','ㄧ')|('ㄓ','ㄩ')|
            ('ㄔ','ㄧ')|('ㄔ','ㄩ')|('ㄕ','ㄧ')|('ㄕ','ㄩ')|('ㄖ','ㄧ')|
            ('ㄖ','ㄩ')|('ㄗ','ㄧ')|('ㄗ','ㄩ')|('ㄘ','ㄧ')|('ㄘ','ㄩ')|
            ('ㄙ','ㄧ')|('ㄙ','ㄩ')|('ㄐ','ㄨ')|('ㄑ','ㄨ')|('ㄒ','ㄨ')
        ) {
            return None;
        }
    }
    if let (Some(i), Some(f)) = (p.init, p.fin) {
        if p.med.is_none() {
            if matches!(i, 'ㄐ' | 'ㄑ' | 'ㄒ') { return None; }
            if matches!(
                (i, f),
                ('ㄘ','ㄛ')|('ㄕ','ㄛ')|('ㄍ','ㄛ')|('ㄎ','ㄛ')|('ㄏ','ㄛ')|
                ('ㄅ','ㄜ')|('ㄆ','ㄜ')|('ㄇ','ㄜ')|('ㄈ','ㄜ')|('ㄉ','ㄛ')|
                ('ㄊ','ㄛ')|('ㄋ','ㄛ')|('ㄌ','ㄛ')|('ㄓ','ㄛ')|('ㄔ','ㄛ')|
                ('ㄖ','ㄛ')|('ㄗ','ㄛ')|('ㄘ','ㄟ')|('ㄔ','ㄟ')
            ) {
                return None;
            }
        }
    }
    if p.fin == Some('ㄦ') && (p.init.is_some() || p.med.is_some()) { return None; }
    Some(p)
}

fn is_complete_syllable_body(keys: &str) -> bool {
    let Some(p) = parse_bopomofo(keys) else { return false };
    if p.med.is_some() || p.fin.is_some() { return true; }
    matches!(p.init, Some('ㄓ' | 'ㄔ' | 'ㄕ' | 'ㄖ' | 'ㄗ' | 'ㄘ' | 'ㄙ'))
}

const COMMON_EN_WORDS: &[&str] = &[
    "ai", "api", "app", "up", "go", "so", "ok", "hi", "id", "ui", "ux", "os",
    "git", "ssh", "npm", "pip", "cpu", "gpu", "ram", "url", "cli", "sdk", "ide",
    "bug", "fix", "pr", "db", "sql", "dev", "log", "rust", "linux", "fcitx",
    "json", "yaml", "http", "https", "code", "mint", "me", "in", "on", "to",
    "no", "do", "at", "be", "is", "it", "an", "as", "by", "or", "if", "of",
];

struct Classifier {
    prefs_path: Option<PathBuf>,
    bias: HashMap<String, (u32, u32)>,
}

impl Classifier {
    fn new() -> Self {
        let prefs_path = std::env::var_os("XDG_CONFIG_HOME")
            .map(PathBuf::from)
            .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")))
            .map(|p| p.join("cedryu-type").join("user_prefs.tsv"));

        let mut bias = HashMap::new();
        if let Some(content) = prefs_path.as_ref().and_then(|p| fs::read_to_string(p).ok()) {
            for line in content.lines() {
                let mut parts = line.split('\t');
                if let (Some(k), Some(z), Some(e)) = (parts.next(), parts.next(), parts.next()) {
                    if let (Ok(zh), Ok(en)) = (z.parse::<u32>(), e.parse::<u32>()) {
                        bias.insert(k.to_string(), (zh, en));
                    }
                }
            }
        }
        Self { prefs_path, bias }
    }

    #[cfg(test)]
    fn in_memory() -> Self {
        Self { prefs_path: None, bias: HashMap::new() }
    }

    fn record(&mut self, raw: &str, lang: InputLang) {
        let entry = self.bias.entry(raw.to_ascii_lowercase()).or_insert((0, 0));
        match lang {
            InputLang::Zhuyin => entry.0 = entry.0.saturating_add(1),
            InputLang::English => entry.1 = entry.1.saturating_add(1),
        }
        if let Some(path) = &self.prefs_path {
            if let Some(dir) = path.parent() { let _ = fs::create_dir_all(dir); }
            let mut out = String::new();
            for (k, (z, e)) in &self.bias {
                out.push_str(&format!("{k}\t{z}\t{e}\n"));
            }
            let _ = fs::write(path, out);
        }
    }

    fn classify(&self, raw: &str, is_commit: bool) -> InputLang {
        if raw.is_empty() { return InputLang::Zhuyin; }
        if raw.chars().any(|c| c.is_ascii_uppercase() || "_@=+*&^%$#!~\\|\":?<>".contains(c)) {
            return InputLang::English;
        }
        let low = raw.to_ascii_lowercase();
        if parse_bopomofo(&low).is_none() { return InputLang::English; }
        if let Some(&(zh, en)) = self.bias.get(&low) {
            if en >= zh.saturating_add(2) { return InputLang::English; }
            if zh >= en.saturating_add(2) { return InputLang::Zhuyin; }
        }
        if is_commit {
            if !is_complete_syllable_body(&low) { return InputLang::English; }
            if COMMON_EN_WORDS.contains(&low.as_str()) { return InputLang::English; }
        }
        InputLang::Zhuyin
    }
}

struct ChewingBridge {
    ctx: *mut c_void,
}

impl ChewingBridge {
    fn new() -> Self {
        let ctx = unsafe { chewing_new() };
        if !ctx.is_null() {
            let sel_keys: [c_int; 9] = [
                b'1' as c_int, b'2' as c_int, b'3' as c_int,
                b'4' as c_int, b'5' as c_int, b'6' as c_int,
                b'7' as c_int, b'8' as c_int, b'9' as c_int,
            ];
            unsafe {
                chewing_set_KBType(ctx, 0); // KB_DEFAULT：標準 US 鍵盤大千式
                chewing_set_maxChiSymbolLen(ctx, 30);
                chewing_set_candPerPage(ctx, 9);
                chewing_set_selKey(ctx, sel_keys.as_ptr(), 9);
                chewing_set_phraseChoiceRearward(ctx, 1);
                chewing_set_autoShiftCur(ctx, 1);
            }
        }
        Self { ctx }
    }

    unsafe fn take(&self, ptr: *mut c_char) -> String {
        if ptr.is_null() { return String::new(); }
        let s = CStr::from_ptr(ptr).to_string_lossy().into_owned();
        chewing_free(ptr.cast::<c_void>());
        s
    }

    fn has_buffer(&self) -> bool {
        !self.ctx.is_null() && unsafe { chewing_buffer_Len(self.ctx) > 0 }
    }

    fn is_selecting(&self) -> bool {
        !self.ctx.is_null()
            && unsafe { chewing_cand_TotalChoice(self.ctx) > 0 && chewing_cand_CheckDone(self.ctx) == 0 }
    }

    fn buffer_text(&self) -> String {
        if self.ctx.is_null() { return String::new(); }
        unsafe { self.take(chewing_buffer_String(self.ctx)) }
    }

    fn cursor_char_pos(&self) -> usize {
        if self.ctx.is_null() { return 0; }
        unsafe { chewing_cursor_Current(self.ctx).max(0) as usize }
    }

    fn drain_commit(&self) -> String {
        if self.ctx.is_null() { return String::new(); }
        unsafe {
            if chewing_commit_Check(self.ctx) != 0 {
                self.take(chewing_commit_String(self.ctx))
            } else {
                String::new()
            }
        }
    }

    fn feed_syllable(&mut self, keys: &str) -> String {
        if self.ctx.is_null() { return String::new(); }
        let mut committed = String::new();
        unsafe {
            chewing_clean_bopomofo_buf(self.ctx);
            for b in keys.bytes() {
                let low = b.to_ascii_lowercase();
                if low == b' ' { chewing_handle_Space(self.ctx); }
                else { chewing_handle_Default(self.ctx, c_int::from(low)); }
                committed.push_str(&self.drain_commit());
            }
        }
        committed
    }

    fn commit_all(&mut self) -> String {
        if !self.has_buffer() { return String::new(); }
        unsafe {
            chewing_handle_Enter(self.ctx);
            let s = self.drain_commit();
            if !s.is_empty() { return s; }
            let fallback = self.buffer_text();
            chewing_clean_bopomofo_buf(self.ctx);
            chewing_clean_preedit_buf(self.ctx);
            fallback
        }
    }

    fn clear(&mut self) {
        if !self.ctx.is_null() {
            unsafe {
                chewing_clean_bopomofo_buf(self.ctx);
                chewing_clean_preedit_buf(self.ctx);
            }
        }
    }

    fn page_candidates(&self) -> Vec<String> {
        if !self.is_selecting() { return Vec::new(); }
        unsafe {
            let page = chewing_cand_CurrentPage(self.ctx).max(0);
            let per = chewing_cand_ChoicePerPage(self.ctx).max(1);
            let total = chewing_cand_TotalChoice(self.ctx).max(0);
            let start = page * per;
            let end = (start + per).min(total);
            let mut out = Vec::with_capacity((end - start).max(0) as usize);
            for idx in start..end {
                let ptr = chewing_cand_string_by_index_static(self.ctx, idx); out.push(if ptr.is_null() { String::new() } else { CStr::from_ptr(ptr).to_string_lossy().into_owned() });
            }
            out
        }
    }

    fn choose_in_page(&mut self, local_index: usize) {
        if !self.is_selecting() { return; }
        unsafe {
            let page = chewing_cand_CurrentPage(self.ctx).max(0);
            let per = chewing_cand_ChoicePerPage(self.ctx).max(1);
            let global_idx = page * per + local_index as c_int;
            chewing_cand_choose_by_index(self.ctx, global_idx);
        }
    }
}

impl Drop for ChewingBridge {
    fn drop(&mut self) {
        if !self.ctx.is_null() {
            unsafe { chewing_delete(self.ctx) };
            self.ctx = ptr::null_mut();
        }
    }
}

struct EngineOutput {
    handled: bool,
    cursor_pos: i32,
    commit_text: String,
    preedit_text: String,
    candidates: Vec<String>,
}

impl Default for EngineOutput {
    fn default() -> Self {
        Self {
            handled: false,
            cursor_pos: -1,
            commit_text: String::new(),
            preedit_text: String::new(),
            candidates: Vec::new(),
        }
    }
}

fn char_to_byte(s: &str, char_idx: usize) -> usize {
    s.char_indices().nth(char_idx).map(|(b, _)| b).unwrap_or(s.len())
}

pub struct CedryuSession {
    clf: Classifier,
    chewing: ChewingBridge,
    token: String,
    last_raw: String,
    last_lang: Option<InputLang>,
}

impl CedryuSession {
    fn new() -> Self {
        Self {
            clf: Classifier::new(),
            chewing: ChewingBridge::new(),
            token: String::new(),
            last_raw: String::new(),
            last_lang: None,
        }
    }

    fn reset(&mut self) {
        self.token.clear();
        self.chewing.clear();
    }

    fn render(&self, commit_text: String) -> EngineOutput {
        let buf = self.chewing.buffer_text();
        let cur_byte = char_to_byte(&buf, self.chewing.cursor_char_pos());

        if self.chewing.is_selecting() {
            return EngineOutput {
                handled: true,
                cursor_pos: cur_byte as i32,
                commit_text,
                preedit_text: buf,
                candidates: self.chewing.page_candidates(),
            };
        }

        if self.token.is_empty() {
            return EngineOutput {
                handled: true,
                cursor_pos: cur_byte as i32,
                commit_text,
                preedit_text: buf,
                candidates: Vec::new(),
            };
        }

        let lang = self.clf.classify(&self.token, false);
        let (tok_view, candidates) = match lang {
            InputLang::English => {
                let mut c = vec![self.token.clone()];
                if let Some(zh) = keys_to_bopomofo(&self.token) { c.push(zh); }
                (self.token.clone(), c)
            }
            InputLang::Zhuyin => {
                let zh = keys_to_bopomofo(&self.token).unwrap_or_else(|| self.token.clone());
                (zh.clone(), vec![zh, self.token.clone()])
            }
        };

        let mut preedit = String::with_capacity(buf.len() + tok_view.len());
        preedit.push_str(&buf[..cur_byte]);
        preedit.push_str(&tok_view);
        preedit.push_str(&buf[cur_byte..]);

        EngineOutput {
            handled: true,
            cursor_pos: (cur_byte + tok_view.len()) as i32,
            commit_text,
            preedit_text: preedit,
            candidates,
        }
    }

    fn flush_all(&mut self, trailing: &str) -> EngineOutput {
        let mut commit = String::new();
        if !self.token.is_empty() {
            let raw = std::mem::take(&mut self.token);
            let lang = self.clf.classify(&raw, true);
            self.last_raw = raw.clone();
            self.last_lang = Some(lang);
            match lang {
                InputLang::Zhuyin => {
                    let src = if trailing == " " { format!("{raw} ") } else { raw };
                    commit.push_str(&self.chewing.feed_syllable(&src));
                    commit.push_str(&self.chewing.commit_all());
                    if trailing != " " { commit.push_str(trailing); }
                }
                InputLang::English => {
                    commit.push_str(&self.chewing.commit_all());
                    commit.push_str(&raw);
                    commit.push_str(trailing);
                }
            }
        } else {
            commit.push_str(&self.chewing.commit_all());
            commit.push_str(trailing);
        }
        EngineOutput { handled: true, commit_text: commit, ..Default::default() }
    }

    fn select_candidate(&mut self, local_idx: usize) -> EngineOutput {
        if self.chewing.is_selecting() {
            self.chewing.choose_in_page(local_idx);
            let commit = self.chewing.drain_commit();
            return self.render(commit);
        }
        if !self.token.is_empty() {
            let cur = self.clf.classify(&self.token, true);
            let chosen = if local_idx == 0 {
                cur
            } else {
                let flipped = if cur == InputLang::English { InputLang::Zhuyin } else { InputLang::English };
                self.clf.record(&self.token, flipped);
                flipped
            };
            let raw = std::mem::take(&mut self.token);
            self.last_raw = raw.clone();
            self.last_lang = Some(chosen);
            return match chosen {
                InputLang::Zhuyin => {
                    let c = self.chewing.feed_syllable(&format!("{raw} "));
                    self.render(c)
                }
                InputLang::English => {
                    let mut c = self.chewing.commit_all();
                    c.push_str(&raw);
                    EngineOutput { handled: true, commit_text: c, ..Default::default() }
                }
            };
        }
        EngineOutput::default()
    }

    fn process(&mut self, kind: u32, cp: u32, ctrl: bool) -> EngineOutput {
        if ctrl {
            if kind == 0 {
                if let Some(p) = char::from_u32(cp).and_then(quick_punctuation) {
                    let mut out = if self.token.is_empty() && !self.chewing.has_buffer() {
                        EngineOutput { handled: true, ..Default::default() }
                    } else {
                        self.flush_all("")
                    };
                    out.commit_text.push_str(p);
                    return out;
                }
            }
            return EngineOutput::default();
        }

        if self.chewing.is_selecting() {
            match kind {
                0 => {
                    if let Some(ch @ '1'..='9') = char::from_u32(cp) {
                        return self.select_candidate((ch as u8 - b'1') as usize);
                    }
                    return self.render(String::new());
                }
                4 | 7 | 9 | 11 => unsafe { chewing_handle_PageDown(self.chewing.ctx); },
                6 | 8 | 10 => unsafe { chewing_handle_PageUp(self.chewing.ctx); },
                1 | 5 => unsafe { chewing_handle_Esc(self.chewing.ctx); },
                2 => {
                    unsafe { chewing_handle_Esc(self.chewing.ctx); }
                    return self.flush_all("");
                }
                _ => {}
            }
            return self.render(String::new());
        }

        match kind {
            1 => {
                if !self.token.is_empty() {
                    self.token.pop();
                    return self.render(String::new());
                }
                if self.chewing.has_buffer() {
                    unsafe { chewing_handle_Backspace(self.chewing.ctx); }
                    return self.render(String::new());
                }
                EngineOutput::default()
            }
            2 => {
                if self.token.is_empty() && !self.chewing.has_buffer() {
                    EngineOutput::default()
                } else {
                    self.flush_all("")
                }
            }
            3 => {
                if !self.token.is_empty() {
                    let cur = self.clf.classify(&self.token, true);
                    let flipped = if cur == InputLang::English { InputLang::Zhuyin } else { InputLang::English };
                    let raw = std::mem::take(&mut self.token);
                    self.clf.record(&raw, flipped);
                    self.last_raw = raw.clone();
                    self.last_lang = Some(flipped);
                    return match flipped {
                        InputLang::English => {
                            let mut c = self.chewing.commit_all();
                            c.push_str(&raw);
                            EngineOutput { handled: true, commit_text: c, ..Default::default() }
                        }
                        InputLang::Zhuyin => {
                            let c = self.chewing.feed_syllable(&format!("{raw} "));
                            self.render(c)
                        }
                    };
                }
                if self.chewing.has_buffer() {
                    unsafe { chewing_handle_Tab(self.chewing.ctx); }
                    return self.render(String::new());
                }
                if let Some(prev) = self.last_lang {
                    let flipped = if prev == InputLang::English { InputLang::Zhuyin } else { InputLang::English };
                    self.clf.record(&self.last_raw, flipped);
                }
                EngineOutput::default()
            }
            4 => {
                if !self.token.is_empty() {
                    let lang = self.clf.classify(&self.token, true);
                    if lang == InputLang::Zhuyin && is_complete_syllable_body(&self.token) {
                        let raw = std::mem::take(&mut self.token);
                        self.last_raw = raw.clone();
                        self.last_lang = Some(InputLang::Zhuyin);
                        let c = self.chewing.feed_syllable(&format!("{raw} "));
                        return self.render(c);
                    }
                    return self.flush_all(" ");
                }
                if self.chewing.has_buffer() {
                    return self.flush_all(" ");
                }
                EngineOutput::default()
            }
            5 => {
                if !self.token.is_empty() {
                    self.token.clear();
                    return self.render(String::new());
                }
                if self.chewing.has_buffer() {
                    self.chewing.clear();
                    return EngineOutput { handled: true, ..Default::default() };
                }
                EngineOutput::default()
            }
            6 => {
                if self.token.is_empty() && self.chewing.has_buffer() {
                    unsafe { chewing_handle_Left(self.chewing.ctx); }
                    return self.render(String::new());
                }
                EngineOutput::default()
            }
            7 => {
                if self.token.is_empty() && self.chewing.has_buffer() {
                    unsafe { chewing_handle_Right(self.chewing.ctx); }
                    return self.render(String::new());
                }
                EngineOutput::default()
            }
            9 => {
                if self.token.is_empty() && self.chewing.has_buffer() {
                    unsafe { chewing_handle_Down(self.chewing.ctx); }
                    return self.render(String::new());
                }
                EngineOutput::default()
            }
            0 => {
                let Some(ch) = char::from_u32(cp) else { return EngineOutput::default(); };
                if !ch.is_ascii_graphic() { return EngineOutput::default(); }

                if matches!(ch, '3' | '4' | '6' | '7')
                    && !self.token.is_empty()
                    && self.clf.classify(&self.token, false) == InputLang::Zhuyin
                    && is_complete_syllable_body(&self.token)
                {
                    let mut syl = std::mem::take(&mut self.token);
                    syl.push(ch);
                    self.last_raw = syl.clone();
                    self.last_lang = Some(InputLang::Zhuyin);
                    let c = self.chewing.feed_syllable(&syl);
                    return self.render(c);
                }

                if self.token.is_empty() && matches!(ch, '3' | '4' | '6' | '7') && self.chewing.has_buffer() {
                    return self.render(String::new());
                }

                self.token.push(ch);
                self.render(String::new())
            }
            _ => EngineOutput::default(),
        }
    }
}

#[repr(C)]
pub struct CedryuOutput {
    pub handled: bool,
    pub cursor_pos: i32,
    pub commit_text: *mut c_char,
    pub preedit_text: *mut c_char,
    pub candidates: *mut *mut c_char,
    pub candidate_count: usize,
}

fn to_cstr(s: String) -> *mut c_char {
    if s.is_empty() { return ptr::null_mut(); }
    CString::new(s).map(CString::into_raw).unwrap_or(ptr::null_mut())
}

fn into_c_output(out: EngineOutput) -> *mut CedryuOutput {
    let ptrs: Vec<*mut c_char> = out.candidates.into_iter()
        .filter_map(|c| CString::new(c).ok().map(CString::into_raw))
        .collect();
    let candidate_count = ptrs.len();
    let candidates = if candidate_count == 0 {
        ptr::null_mut()
    } else {
        let mut boxed = ptrs.into_boxed_slice();
        let p = boxed.as_mut_ptr();
        std::mem::forget(boxed);
        p
    };
    Box::into_raw(Box::new(CedryuOutput {
        handled: out.handled,
        cursor_pos: out.cursor_pos,
        commit_text: to_cstr(out.commit_text),
        preedit_text: to_cstr(out.preedit_text),
        candidates,
        candidate_count,
    }))
}

#[no_mangle]
pub extern "C" fn cedryu_session_new() -> *mut CedryuSession {
    Box::into_raw(Box::new(CedryuSession::new()))
}

#[no_mangle]
pub extern "C" fn cedryu_session_free(s: *mut CedryuSession) {
    if !s.is_null() { unsafe { drop(Box::from_raw(s)) }; }
}

#[no_mangle]
pub extern "C" fn cedryu_session_reset(s: *mut CedryuSession) {
    if let Some(s) = unsafe { s.as_mut() } { s.reset(); }
}

#[no_mangle]
pub extern "C" fn cedryu_process_key(s: *mut CedryuSession, kind: u32, cp: u32, ctrl: bool) -> *mut CedryuOutput {
    let Some(s) = (unsafe { s.as_mut() }) else { return into_c_output(EngineOutput::default()); };
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| s.process(kind, cp, ctrl)))
        .unwrap_or_default();
    into_c_output(res)
}

#[no_mangle]
pub extern "C" fn cedryu_select_candidate(s: *mut CedryuSession, local_idx: usize) -> *mut CedryuOutput {
    let Some(s) = (unsafe { s.as_mut() }) else { return into_c_output(EngineOutput::default()); };
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| s.select_candidate(local_idx)))
        .unwrap_or_default();
    into_c_output(res)
}

#[no_mangle]
pub extern "C" fn cedryu_output_free(out: *mut CedryuOutput) {
    if out.is_null() { return; }
    unsafe {
        let b = Box::from_raw(out);
        if !b.commit_text.is_null() { drop(CString::from_raw(b.commit_text)); }
        if !b.preedit_text.is_null() { drop(CString::from_raw(b.preedit_text)); }
        if !b.candidates.is_null() {
            let slice = std::slice::from_raw_parts_mut(b.candidates, b.candidate_count);
            for &mut p in slice.iter_mut() {
                if !p.is_null() { drop(CString::from_raw(p)); }
            }
            drop(Box::from_raw(slice as *mut [*mut c_char]));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_us_dachen_and_english_switch() {
        let clf = Classifier::in_memory();
        assert_eq!(clf.classify("ji3", true), InputLang::Zhuyin);
        assert_eq!(clf.classify("su3", true), InputLang::Zhuyin);
        assert_eq!(clf.classify("hello", false), InputLang::English);
        assert_eq!(clf.classify("linux", false), InputLang::English);
        assert_eq!(clf.classify("Api", false), InputLang::English);
        assert_eq!(clf.classify("ai", true), InputLang::English);
        assert_eq!(clf.classify("a", true), InputLang::English);
    }

    #[test]
    fn test_feedback_learning() {
        let mut clf = Classifier::in_memory();
        assert_eq!(clf.classify("up", true), InputLang::English);
        clf.record("up", InputLang::Zhuyin);
        clf.record("up", InputLang::Zhuyin);
        assert_eq!(clf.classify("up", true), InputLang::Zhuyin);
    }
}
