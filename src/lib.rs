// Copyright 2026 Cedryu Type Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

use std::collections::HashMap;
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::fs;
use std::path::PathBuf;
use std::ptr;
use std::sync::{OnceLock, RwLock};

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

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct CedryuRuntimeConfig {
    pub auto_switch_english: bool,
    pub enable_autocomplete: bool,
    pub enable_quick_punctuation: bool,
    pub candidate_page_size: u32,
    pub feedback_threshold: u32,
}

impl Default for CedryuRuntimeConfig {
    fn default() -> Self {
        Self {
            auto_switch_english: true,
            enable_autocomplete: true,
            enable_quick_punctuation: true,
            candidate_page_size: 9,
            feedback_threshold: 2,
        }
    }
}

static GLOBAL_CONFIG: OnceLock<RwLock<CedryuRuntimeConfig>> = OnceLock::new();
static GLOBAL_SNIPPETS: OnceLock<RwLock<Vec<(String, String)>>> = OnceLock::new();
static ENGLISH_DICT: OnceLock<EnglishDict> = OnceLock::new();

fn config_lock() -> &'static RwLock<CedryuRuntimeConfig> {
    GLOBAL_CONFIG.get_or_init(|| RwLock::new(CedryuRuntimeConfig::default()))
}

fn current_config() -> CedryuRuntimeConfig {
    config_lock().read().map(|g| *g).unwrap_or_default()
}

fn config_dir() -> Option<PathBuf> {
    std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")))
        .map(|p| p.join("cedryu-type"))
}

fn load_snippets_from_disk() -> Vec<(String, String)> {
    let Some(dir) = config_dir() else { return Vec::new(); };
    let path = dir.join("snippets.tsv");
    if !path.exists() {
        let _ = fs::create_dir_all(&dir);
        let sample = "# Cedryu Type 自訂快捷詞庫（格式：觸發詞<Tab>展開內容）\n\
                      # 儲存後在 fcitx5-configtool 按套用或重啟 fcitx5 即生效\n\
                      sig\tBest regards, Cedryu\n\
                      shrug\t¯\\_(ツ)_/¯\n\
                      arr\t→\n";
        let _ = fs::write(&path, sample);
    }
    let Ok(content) = fs::read_to_string(&path) else { return Vec::new(); };
    let mut list = Vec::new();
    for line in content.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() || trimmed.starts_with('#') { continue; }
        if let Some((trigger, value)) = trimmed.split_once('\t') {
            let trig = trigger.trim().to_ascii_lowercase();
            let val = value.replace("\\n", "\n");
            if !trig.is_empty() && !val.is_empty() {
                list.push((trig, val));
            }
        }
    }
    list
}

fn snippets_lock() -> &'static RwLock<Vec<(String, String)>> {
    GLOBAL_SNIPPETS.get_or_init(|| RwLock::new(load_snippets_from_disk()))
}

fn find_snippets(prefix: &str, limit: usize) -> Vec<(String, String)> {
    let low = prefix.to_ascii_lowercase();
    let Ok(guard) = snippets_lock().read() else { return Vec::new(); };
    let mut exact = Vec::new();
    let mut prefixed = Vec::new();
    for (k, v) in guard.iter() {
        if k == &low {
            exact.push((k.clone(), v.clone()));
        } else if low.len() >= 2 && k.starts_with(&low) {
            prefixed.push((k.clone(), v.clone()));
        }
    }
    exact.extend(prefixed);
    exact.truncate(limit);
    exact
}

const RAW_EN_WORDS: &str = include_str!("../data/en_words.txt");

struct EnglishDict {
    rank: HashMap<&'static str, u32>,
    sorted: Vec<(&'static str, u32)>,
}

impl EnglishDict {
    fn global() -> &'static Self {
        ENGLISH_DICT.get_or_init(|| {
            let mut rank = HashMap::with_capacity(12_000);
            let mut sorted = Vec::with_capacity(12_000);
            for (idx, line) in RAW_EN_WORDS.lines().enumerate() {
                let w = line.trim();
                if w.is_empty() { continue; }
                let r = idx as u32;
                if rank.insert(w, r).is_none() {
                    sorted.push((w, r));
                }
            }
            sorted.sort_unstable_by(|a, b| a.0.cmp(b.0));
            Self { rank, sorted }
        })
    }

    fn word_rank(&self, word: &str) -> Option<u32> {
        self.rank.get(word).copied()
    }

    fn complete(&self, prefix: &str, limit: usize) -> Vec<String> {
        if prefix.len() < 2 || limit == 0 { return Vec::new(); }
        let low = prefix.to_ascii_lowercase();
        let start = self.sorted.partition_point(|(w, _)| *w < low.as_str());
        let mut hits: Vec<(&str, u32)> = Vec::new();
        for &(w, r) in &self.sorted[start..] {
            if !w.starts_with(&low) { break; }
            if w != low {
                hits.push((w, r));
            }
            if hits.len() >= 128 { break; }
        }
        hits.sort_unstable_by_key(|&(_, r)| r);
        hits.into_iter().take(limit).map(|(w, _)| w.to_string()).collect()
    }
}

const ZHUYIN_PROTECTED_2LETTER: &[&str] = &[
    "ji", "su", "wu", "fu", "ru", "xu", "vu", "jo", "au", "qu",
    "al", "el", "cl", "dl", "sl", "xl", "ao", "ap", "ep", "sp",
    "ej", "dj", "cj", "dk", "ek", "ck", "sk", "xk",
];

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InputLang {
    Zhuyin,
    English,
}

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

fn step_cursor(cur: usize, len: usize, forward: bool) -> (usize, bool) {
    if len == 0 { return (0, false); }
    if forward {
        if cur + 1 < len { (cur + 1, false) } else { (0, true) }
    } else if cur > 0 {
        (cur - 1, false)
    } else {
        (len - 1, true)
    }
}

struct Classifier {
    prefs_path: Option<PathBuf>,
    bias: HashMap<String, (u32, u32)>,
}

impl Classifier {
    fn new() -> Self {
        let prefs_path = config_dir().map(|p| p.join("user_prefs.tsv"));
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

    fn classify(&self, raw: &str, is_commit: bool, cfg: CedryuRuntimeConfig) -> InputLang {
        if raw.is_empty() { return InputLang::Zhuyin; }
        if raw.chars().any(|c| c.is_ascii_uppercase()) {
            return InputLang::English;
        }
        if !cfg.auto_switch_english {
            return InputLang::Zhuyin;
        }
        if raw.chars().any(|c| "_@=+*&^%$#!~\\|\":?<>".contains(c)) {
            return InputLang::English;
        }
        let low = raw.to_ascii_lowercase();
        if parse_bopomofo(&low).is_none() {
            return InputLang::English;
        }
        let threshold = cfg.feedback_threshold.max(1);
        if let Some(&(zh, en)) = self.bias.get(&low) {
            if en >= zh.saturating_add(threshold) { return InputLang::English; }
            if zh >= en.saturating_add(threshold) { return InputLang::Zhuyin; }
        }
        if is_commit {
            if !is_complete_syllable_body(&low) { return InputLang::English; }
            if low.len() == 2 && ZHUYIN_PROTECTED_2LETTER.contains(&low.as_str()) {
                return InputLang::Zhuyin;
            }
            if EnglishDict::global().word_rank(&low).is_some() {
                return InputLang::English;
            }
        }
        InputLang::Zhuyin
    }
}

struct ChewingBridge {
    ctx: *mut c_void,
    page_size: u32,
}

impl ChewingBridge {
    fn new(page_size: u32) -> Self {
        let ctx = unsafe { chewing_new() };
        let clamped = page_size.clamp(5, 9);
        if !ctx.is_null() {
            let sel_keys: [c_int; 9] = [
                b'1' as c_int, b'2' as c_int, b'3' as c_int,
                b'4' as c_int, b'5' as c_int, b'6' as c_int,
                b'7' as c_int, b'8' as c_int, b'9' as c_int,
            ];
            unsafe {
                chewing_set_KBType(ctx, 0);
                chewing_set_maxChiSymbolLen(ctx, 30);
                chewing_set_candPerPage(ctx, clamped as c_int);
                chewing_set_selKey(ctx, sel_keys.as_ptr(), 9);
                chewing_set_phraseChoiceRearward(ctx, 1);
                chewing_set_autoShiftCur(ctx, 1);
            }
        }
        Self { ctx, page_size: clamped }
    }

    fn sync_page_size(&mut self, page_size: u32) {
        let clamped = page_size.clamp(5, 9);
        if clamped != self.page_size && !self.ctx.is_null() {
            unsafe { chewing_set_candPerPage(self.ctx, clamped as c_int); }
            self.page_size = clamped;
        }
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

    fn page_info(&self) -> (c_int, c_int, usize) {
        if !self.is_selecting() { return (0, 0, 0); }
        unsafe {
            let total = chewing_cand_TotalChoice(self.ctx).max(0);
            let per = chewing_cand_ChoicePerPage(self.ctx).max(1);
            let total_pages = (total + per - 1) / per;
            let cur_page = chewing_cand_CurrentPage(self.ctx).max(0);
            let start = cur_page * per;
            let page_len = (total - start).clamp(0, per) as usize;
            (cur_page, total_pages, page_len)
        }
    }

    fn page_next(&mut self) {
        let (cur_page, total_pages, _) = self.page_info();
        if total_pages <= 1 { return; }
        unsafe {
            chewing_handle_PageDown(self.ctx);
            if chewing_cand_CurrentPage(self.ctx) == cur_page && cur_page + 1 >= total_pages {
                while chewing_cand_CurrentPage(self.ctx) > 0 {
                    let before = chewing_cand_CurrentPage(self.ctx);
                    chewing_handle_PageUp(self.ctx);
                    if chewing_cand_CurrentPage(self.ctx) == before { break; }
                }
            }
        }
    }

    fn page_prev(&mut self) {
        let (cur_page, total_pages, _) = self.page_info();
        if total_pages <= 1 { return; }
        unsafe {
            chewing_handle_PageUp(self.ctx);
            if chewing_cand_CurrentPage(self.ctx) == cur_page && cur_page == 0 {
                while chewing_cand_CurrentPage(self.ctx) + 1 < total_pages {
                    let before = chewing_cand_CurrentPage(self.ctx);
                    chewing_handle_PageDown(self.ctx);
                    if chewing_cand_CurrentPage(self.ctx) == before { break; }
                }
            }
        }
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
                let ptr = chewing_cand_string_by_index_static(self.ctx, idx);
                out.push(if ptr.is_null() {
                    String::new()
                } else {
                    CStr::from_ptr(ptr).to_string_lossy().into_owned()
                });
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

#[derive(Clone)]
enum TokenCandidate {
    RawEnglish(String),
    RawZhuyin(String),
    Completion(String),
    Snippet(String),
}

impl TokenCandidate {
    fn label(&self) -> &str {
        match self {
            Self::RawEnglish(s) | Self::RawZhuyin(s) | Self::Completion(s) | Self::Snippet(s) => s,
        }
    }
}

struct EngineOutput {
    handled: bool,
    cursor_pos: i32,
    candidate_cursor: i32,
    commit_text: String,
    preedit_text: String,
    candidates: Vec<String>,
}

impl Default for EngineOutput {
    fn default() -> Self {
        Self {
            handled: false,
            cursor_pos: -1,
            candidate_cursor: 0,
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
    token_cands: Vec<TokenCandidate>,
    selecting_token_cands: bool,
    token_cursor: usize,
    chewing_cursor: usize,
    last_raw: String,
    last_lang: Option<InputLang>,
}

impl CedryuSession {
    fn new() -> Self {
        let cfg = current_config();
        let _ = EnglishDict::global();
        let _ = snippets_lock();
        Self {
            clf: Classifier::new(),
            chewing: ChewingBridge::new(cfg.candidate_page_size),
            token: String::new(),
            token_cands: Vec::new(),
            selecting_token_cands: false,
            token_cursor: 0,
            chewing_cursor: 0,
            last_raw: String::new(),
            last_lang: None,
        }
    }

    fn reset(&mut self) {
        self.token.clear();
        self.token_cands.clear();
        self.selecting_token_cands = false;
        self.token_cursor = 0;
        self.chewing_cursor = 0;
        self.chewing.clear();
    }

    fn rebuild_token_candidates(&mut self, cfg: CedryuRuntimeConfig) -> (String, Vec<String>) {
        self.token_cands.clear();
        if self.token.is_empty() {
            return (String::new(), Vec::new());
        }
        let max_cands = cfg.candidate_page_size.clamp(5, 9) as usize;
        let lang = self.clf.classify(&self.token, false, cfg);
        let bpmf = keys_to_bopomofo(&self.token);

        let tok_view = match lang {
            InputLang::English => {
                self.token_cands.push(TokenCandidate::RawEnglish(self.token.clone()));
                if cfg.enable_autocomplete {
                    for (_, val) in find_snippets(&self.token, 2) {
                        self.token_cands.push(TokenCandidate::Snippet(val));
                    }
                    let remain = max_cands.saturating_sub(self.token_cands.len() + usize::from(bpmf.is_some()));
                    for comp in EnglishDict::global().complete(&self.token, remain) {
                        self.token_cands.push(TokenCandidate::Completion(comp));
                    }
                }
                if let Some(zh) = bpmf {
                    if self.token_cands.len() < max_cands {
                        self.token_cands.push(TokenCandidate::RawZhuyin(zh));
                    }
                }
                self.token.clone()
            }
            InputLang::Zhuyin => {
                let zh = bpmf.unwrap_or_else(|| self.token.clone());
                self.token_cands.push(TokenCandidate::RawZhuyin(zh.clone()));
                if cfg.enable_autocomplete {
                    for (_, val) in find_snippets(&self.token, 2) {
                        self.token_cands.push(TokenCandidate::Snippet(val));
                    }
                }
                self.token_cands.push(TokenCandidate::RawEnglish(self.token.clone()));
                if cfg.enable_autocomplete && self.token.len() >= 2 && self.token.chars().all(|c| c.is_ascii_alphabetic()) {
                    let remain = max_cands.saturating_sub(self.token_cands.len());
                    for comp in EnglishDict::global().complete(&self.token, remain.min(3)) {
                        self.token_cands.push(TokenCandidate::Completion(comp));
                    }
                }
                zh
            }
        };

        self.token_cands.truncate(max_cands);
        let labels = self.token_cands.iter().map(|c| c.label().to_string()).collect();
        (tok_view, labels)
    }

    fn render(&mut self, commit_text: String) -> EngineOutput {
        let cfg = current_config();
        let buf = self.chewing.buffer_text();
        let cur_byte = char_to_byte(&buf, self.chewing.cursor_char_pos());

        if self.chewing.is_selecting() {
            let candidates = self.chewing.page_candidates();
            if candidates.is_empty() {
                self.chewing_cursor = 0;
            } else if self.chewing_cursor >= candidates.len() {
                self.chewing_cursor = candidates.len() - 1;
            }
            return EngineOutput {
                handled: true,
                cursor_pos: cur_byte as i32,
                candidate_cursor: self.chewing_cursor as i32,
                commit_text,
                preedit_text: buf,
                candidates,
            };
        }
        self.chewing_cursor = 0;

        if self.token.is_empty() {
            self.token_cands.clear();
            self.selecting_token_cands = false;
            self.token_cursor = 0;
            return EngineOutput {
                handled: true,
                cursor_pos: cur_byte as i32,
                candidate_cursor: 0,
                commit_text,
                preedit_text: buf,
                candidates: Vec::new(),
            };
        }

        let (tok_view, candidates) = self.rebuild_token_candidates(cfg);
        let cand_cursor = if self.selecting_token_cands && !candidates.is_empty() {
            self.token_cursor = self.token_cursor.min(candidates.len() - 1);
            self.token_cursor as i32
        } else {
            self.token_cursor = 0;
            0
        };

        let mut preedit = String::with_capacity(buf.len() + tok_view.len());
        preedit.push_str(&buf[..cur_byte]);
        preedit.push_str(&tok_view);
        preedit.push_str(&buf[cur_byte..]);

        EngineOutput {
            handled: true,
            cursor_pos: (cur_byte + tok_view.len()) as i32,
            candidate_cursor: cand_cursor,
            commit_text,
            preedit_text: preedit,
            candidates,
        }
    }

    fn flush_all(&mut self, trailing: &str) -> EngineOutput {
        let cfg = current_config();
        self.selecting_token_cands = false;
        self.token_cursor = 0;
        self.chewing_cursor = 0;
        self.token_cands.clear();
        let mut commit = String::new();
        if !self.token.is_empty() {
            let raw = std::mem::take(&mut self.token);
            let lang = self.clf.classify(&raw, true, cfg);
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
            self.chewing_cursor = 0;
            let commit = self.chewing.drain_commit();
            return self.render(commit);
        }
        if let Some(cand) = self.token_cands.get(local_idx).cloned() {
            let raw = std::mem::take(&mut self.token);
            self.token_cands.clear();
            self.selecting_token_cands = false;
            self.token_cursor = 0;
            return match cand {
                TokenCandidate::RawZhuyin(_) => {
                    if local_idx > 0 { self.clf.record(&raw, InputLang::Zhuyin); }
                    self.last_raw = raw.clone();
                    self.last_lang = Some(InputLang::Zhuyin);
                    let c = self.chewing.feed_syllable(&format!("{raw} "));
                    self.render(c)
                }
                TokenCandidate::RawEnglish(w) => {
                    if local_idx > 0 { self.clf.record(&raw, InputLang::English); }
                    self.last_raw = raw;
                    self.last_lang = Some(InputLang::English);
                    let mut c = self.chewing.commit_all();
                    c.push_str(&w);
                    EngineOutput { handled: true, commit_text: c, ..Default::default() }
                }
                TokenCandidate::Completion(w) => {
                    self.last_raw = w.clone();
                    self.last_lang = Some(InputLang::English);
                    let mut c = self.chewing.commit_all();
                    c.push_str(&w);
                    c.push(' ');
                    EngineOutput { handled: true, commit_text: c, ..Default::default() }
                }
                TokenCandidate::Snippet(text) => {
                    let mut c = self.chewing.commit_all();
                    c.push_str(&text);
                    EngineOutput { handled: true, commit_text: c, ..Default::default() }
                }
            };
        }
        EngineOutput::default()
    }

    fn process(&mut self, kind: u32, cp: u32, ctrl: bool) -> EngineOutput {
        let cfg = current_config();
        self.chewing.sync_page_size(cfg.candidate_page_size);

        if ctrl {
            if cfg.enable_quick_punctuation && kind == 0 {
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

        // 中文選字窗開啟中：方向鍵逐字移動（跨頁自動翻頁）、Enter/Space 確認、Tab 切詞組長度
        if self.chewing.is_selecting() {
            match kind {
                0 => {
                    if let Some(ch @ '1'..='9') = char::from_u32(cp) {
                        return self.select_candidate((ch as u8 - b'1') as usize);
                    }
                    return self.render(String::new());
                }
                6 | 8 => { // Left / Up：上一個候選字
                    let (_, total_pages, page_len) = self.chewing.page_info();
                    let (next, wrapped) = step_cursor(self.chewing_cursor, page_len, false);
                    if wrapped && total_pages > 1 {
                        self.chewing.page_prev();
                        let (_, _, new_len) = self.chewing.page_info();
                        self.chewing_cursor = new_len.saturating_sub(1);
                    } else {
                        self.chewing_cursor = next;
                    }
                }
                7 | 9 => { // Right / Down：下一個候選字
                    let (_, total_pages, page_len) = self.chewing.page_info();
                    let (next, wrapped) = step_cursor(self.chewing_cursor, page_len, true);
                    if wrapped && total_pages > 1 {
                        self.chewing.page_next();
                        self.chewing_cursor = 0;
                    } else {
                        self.chewing_cursor = next;
                    }
                }
                10 => { // PageUp
                    self.chewing.page_prev();
                    self.chewing_cursor = 0;
                }
                11 => { // PageDown
                    self.chewing.page_next();
                    self.chewing_cursor = 0;
                }
                3 => { // Tab：切換詞組長度（如 2 字詞 <-> 單字）
                    unsafe { chewing_handle_Down(self.chewing.ctx); }
                    self.chewing_cursor = 0;
                }
                2 | 4 => { // Enter / Space：確認目前反白候選字
                    return self.select_candidate(self.chewing_cursor);
                }
                1 | 5 => { // BackSpace / Esc：關閉選字窗
                    unsafe { chewing_handle_Esc(self.chewing.ctx); }
                    self.chewing_cursor = 0;
                }
                _ => {}
            }
            return self.render(String::new());
        }

        // 英文補全／快捷詞選單開啟中：方向鍵逐項移動、Enter/Space/Tab 確認
        if self.selecting_token_cands && !self.token_cands.is_empty() {
            let len = self.token_cands.len();
            match kind {
                0 => {
                    if let Some(ch @ '1'..='9') = char::from_u32(cp) {
                        let idx = (ch as u8 - b'1') as usize;
                        if idx < len {
                            return self.select_candidate(idx);
                        }
                    }
                    self.selecting_token_cands = false;
                    self.token_cursor = 0;
                }
                6 | 8 => { // Left / Up
                    self.token_cursor = step_cursor(self.token_cursor, len, false).0;
                    return self.render(String::new());
                }
                7 | 9 => { // Right / Down
                    self.token_cursor = step_cursor(self.token_cursor, len, true).0;
                    return self.render(String::new());
                }
                2 | 3 | 4 => { // Enter / Tab / Space
                    let target = self.token_cursor.min(len - 1);
                    return self.select_candidate(target);
                }
                5 => { // Escape
                    self.selecting_token_cands = false;
                    self.token_cursor = 0;
                    return self.render(String::new());
                }
                _ => {
                    self.selecting_token_cands = false;
                    self.token_cursor = 0;
                }
            }
        }

        match kind {
            1 => { // BackSpace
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
            2 => { // Enter
                if self.token.is_empty() && !self.chewing.has_buffer() {
                    EngineOutput::default()
                } else {
                    self.flush_all("")
                }
            }
            3 => { // Tab：精準展開快捷詞 → 英文補全 → 翻轉中英並學習
                if !self.token.is_empty() {
                    if cfg.enable_autocomplete {
                        if let Some((_, val)) = find_snippets(&self.token, 1).into_iter().find(|(k, _)| k == &self.token.to_ascii_lowercase()) {
                            self.token.clear();
                            self.token_cands.clear();
                            let mut c = self.chewing.commit_all();
                            c.push_str(&val);
                            return EngineOutput { handled: true, commit_text: c, ..Default::default() };
                        }
                        if parse_bopomofo(&self.token).is_none() {
                            if let Some(idx) = self.token_cands.iter().position(|c| matches!(c, TokenCandidate::Snippet(_) | TokenCandidate::Completion(_))) {
                                return self.select_candidate(idx);
                            }
                        }
                    }
                    let cur = self.clf.classify(&self.token, true, cfg);
                    let flipped = if cur == InputLang::English { InputLang::Zhuyin } else { InputLang::English };
                    let raw = std::mem::take(&mut self.token);
                    self.token_cands.clear();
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
            4 => { // Space
                if !self.token.is_empty() {
                    let lang = self.clf.classify(&self.token, true, cfg);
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
            5 => { // Escape
                if !self.token.is_empty() {
                    self.token.clear();
                    self.token_cands.clear();
                    self.selecting_token_cands = false;
                    self.token_cursor = 0;
                    return self.render(String::new());
                }
                if self.chewing.has_buffer() {
                    self.chewing.clear();
                    return EngineOutput { handled: true, ..Default::default() };
                }
                EngineOutput::default()
            }
            6 => { // Left：句中移動游標
                if self.token.is_empty() && self.chewing.has_buffer() {
                    unsafe { chewing_handle_Left(self.chewing.ctx); }
                    return self.render(String::new());
                }
                EngineOutput::default()
            }
            7 => { // Right：句中移動游標
                if self.token.is_empty() && self.chewing.has_buffer() {
                    unsafe { chewing_handle_Right(self.chewing.ctx); }
                    return self.render(String::new());
                }
                EngineOutput::default()
            }
            9 => { // Down：開啟中文選字窗，或進入英文補全／快捷詞方向鍵選單
                if !self.token.is_empty() && self.token_cands.len() > 1 {
                    self.selecting_token_cands = true;
                    self.token_cursor = 1;
                    return self.render(String::new());
                }
                if self.token.is_empty() && self.chewing.has_buffer() {
                    unsafe { chewing_handle_Down(self.chewing.ctx); }
                    self.chewing_cursor = 0;
                    return self.render(String::new());
                }
                EngineOutput::default()
            }
            0 => {
                let Some(ch) = char::from_u32(cp) else { return EngineOutput::default(); };
                if !ch.is_ascii_graphic() { return EngineOutput::default(); }

                if matches!(ch, '3' | '4' | '6' | '7')
                    && !self.token.is_empty()
                    && self.clf.classify(&self.token, false, cfg) == InputLang::Zhuyin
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
    pub candidate_cursor: i32,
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
        candidate_cursor: out.candidate_cursor,
        commit_text: to_cstr(out.commit_text),
        preedit_text: to_cstr(out.preedit_text),
        candidates,
        candidate_count,
    }))
}

#[no_mangle]
pub extern "C" fn cedryu_set_config(cfg: CedryuRuntimeConfig) {
    if let Ok(mut guard) = config_lock().write() {
        *guard = cfg;
    }
}

#[no_mangle]
pub extern "C" fn cedryu_reload_user_data() {
    if let Ok(mut guard) = snippets_lock().write() {
        *guard = load_snippets_from_disk();
    }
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
    fn test_english_10k_dict_and_autocomplete() {
        let dict = EnglishDict::global();
        assert!(dict.sorted.len() >= 9000);
        assert!(dict.word_rank("python").is_some());
        assert!(dict.word_rank("linux").is_some());
        let comps = dict.complete("pyth", 5);
        assert!(comps.iter().any(|w| w == "python"));
    }

    #[test]
    fn test_us_dachen_and_protected_zhuyin() {
        let cfg = CedryuRuntimeConfig::default();
        let clf = Classifier::in_memory();
        assert_eq!(clf.classify("ji3", true, cfg), InputLang::Zhuyin);
        assert_eq!(clf.classify("su", true, cfg), InputLang::Zhuyin);
        assert_eq!(clf.classify("ji", true, cfg), InputLang::Zhuyin);
        assert_eq!(clf.classify("hello", false, cfg), InputLang::English);
        assert_eq!(clf.classify("github", false, cfg), InputLang::English);
        assert_eq!(clf.classify("ai", true, cfg), InputLang::English);
        assert_eq!(clf.classify("a", true, cfg), InputLang::English);
    }

    #[test]
    fn test_feedback_and_config_toggle() {
        let mut cfg = CedryuRuntimeConfig::default();
        let mut clf = Classifier::in_memory();
        assert_eq!(clf.classify("up", true, cfg), InputLang::English);
        clf.record("up", InputLang::Zhuyin);
        clf.record("up", InputLang::Zhuyin);
        assert_eq!(clf.classify("up", true, cfg), InputLang::Zhuyin);

        cfg.auto_switch_english = false;
        assert_eq!(clf.classify("hello", true, cfg), InputLang::Zhuyin);
        assert_eq!(clf.classify("Hello", true, cfg), InputLang::English);
    }

    #[test]
    fn test_arrow_cursor_stepping() {
        assert_eq!(step_cursor(0, 5, true), (1, false));
        assert_eq!(step_cursor(4, 5, true), (0, true));
        assert_eq!(step_cursor(0, 5, false), (4, true));
        assert_eq!(step_cursor(3, 5, false), (2, false));
    }
}
