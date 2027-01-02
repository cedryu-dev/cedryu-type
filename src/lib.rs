mod japanese;
mod smart_context;
mod style_engine;
// Copyright 2026 Cedryu Type Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

use std::collections::HashMap;
use std::ffi::{c_char, c_int, c_void, CStr, CString};
#[cfg(unix)]
use std::ffi::c_long;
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

#[cfg(unix)]
#[repr(C)]
struct CTm {
    tm_sec: c_int,
    tm_min: c_int,
    tm_hour: c_int,
    tm_mday: c_int,
    tm_mon: c_int,
    tm_year: c_int,
    tm_wday: c_int,
    tm_yday: c_int,
    tm_isdst: c_int,
    _pad: [usize; 4],
}

#[cfg(unix)]
extern "C" {
    fn time(tloc: *mut c_long) -> c_long;
    fn localtime_r(timep: *const c_long, result: *mut CTm) -> *mut CTm;
}

#[cfg(windows)]
#[repr(C)]
struct CWinTm {
    tm_sec: c_int,
    tm_min: c_int,
    tm_hour: c_int,
    tm_mday: c_int,
    tm_mon: c_int,
    tm_year: c_int,
    tm_wday: c_int,
    tm_yday: c_int,
    tm_isdst: c_int,
}

#[cfg(windows)]
extern "C" {
    fn _time64(tloc: *mut i64) -> i64;
    fn _localtime64_s(result: *mut CWinTm, timep: *const i64) -> c_int;
}

struct LocalNow {
    year: i32,
    mon: i32,
    day: i32,
    hour: i32,
    min: i32,
    wday_zh: &'static str,
}

fn current_local_now() -> Option<LocalNow> {
    const WDAYS: [&str; 7] = ["日", "一", "二", "三", "四", "五", "六"];
    #[cfg(unix)]
    unsafe {
        let ts = time(ptr::null_mut());
        let mut tm: CTm = std::mem::zeroed();
        if localtime_r(&ts, &mut tm).is_null() {
            return None;
        }
        let widx = (tm.tm_wday.rem_euclid(7)) as usize;
        Some(LocalNow {
            year: tm.tm_year + 1900,
            mon: tm.tm_mon + 1,
            day: tm.tm_mday,
            hour: tm.tm_hour,
            min: tm.tm_min,
            wday_zh: WDAYS[widx],
        })
    }
    #[cfg(windows)]
    unsafe {
        let ts = _time64(ptr::null_mut());
        if ts < 0 {
            return None;
        }
        let mut tm: CWinTm = std::mem::zeroed();
        if _localtime64_s(&mut tm, &ts) != 0 {
            return None;
        }
        let widx = (tm.tm_wday.rem_euclid(7)) as usize;
        Some(LocalNow {
            year: tm.tm_year + 1900,
            mon: tm.tm_mon + 1,
            day: tm.tm_mday,
            hour: tm.tm_hour,
            min: tm.tm_min,
            wday_zh: WDAYS[widx],
        })
    }
}

impl LocalNow {
    fn iso_date(&self) -> String {
        format!("{:04}-{:02}-{:02}", self.year, self.mon, self.day)
    }
    fn zh_date(&self) -> String {
        format!("{}年{}月{}日 ({})", self.year, self.mon, self.day, self.wday_zh)
    }
    fn hm_time(&self) -> String {
        format!("{:02}:{:02}", self.hour, self.min)
    }
    fn datetime(&self) -> String {
        format!("{} {}", self.iso_date(), self.hm_time())
    }
}

const ACTION_OPEN_SETTINGS: &str = "\x01@OPEN_SETTINGS";
const ACTION_OPEN_GUIDE: &str = "\x01@OPEN_GUIDE";
const ACTION_OPEN_CONFIG_DIR: &str = "\x01@OPEN_CONFIG_DIR";
const ACTION_CLIP_CLEAN_URL: &str = "\x01@CLIP_CLEAN_URL";
const ACTION_CLIP_MD_LINK: &str = "\x01@CLIP_MD_LINK";
const ACTION_CLIP_TRIM: &str = "\x01@CLIP_TRIM";
const ACTION_CLIP_CODE: &str = "\x01@CLIP_CODE";
const ACTION_CLIP_TPL_PREFIX: &str = "\x01@CLIP_TPL:";
const ACTION_STYLE_MIMIC: &str = "\x01@STYLE_MIMIC";
const ACTION_STYLE_BUSINESS: &str = "\x01@STYLE_BUSINESS";
const ACTION_STYLE_WARM: &str = "\x01@STYLE_WARM";
const ACTION_STYLE_BULLETS: &str = "\x01@STYLE_BULLETS";
const ACTION_STYLE_CASUAL: &str = "\x01@STYLE_CASUAL";
const ACTION_STYLE_EN_PRO: &str = "\x01@STYLE_EN_PRO";
const GEN_UUID_SENTINEL: &str = "\x01#UUID";
const GEN_PASS_SENTINEL: &str = "\x01#PASS16";

static RNG_SEQ: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(0);

fn days_from_civil(y: i32, m: u32, d: u32) -> i64 {
    let y = y as i64 - if m <= 2 { 1 } else { 0 };
    let era = if y >= 0 { y } else { y - 399 } / 400;
    let yoe = (y - era * 400) as u64;
    let m = m as u64;
    let d = d as u64;
    let doy = (153 * (if m > 2 { m - 3 } else { m + 9 }) + 2) / 5 + d - 1;
    let doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    era * 146_097 + doe as i64 - 719_468
}

fn civil_from_days(z: i64) -> (i32, u32, u32) {
    let z = z + 719_468;
    let era = if z >= 0 { z } else { z - 146_096 } / 146_097;
    let doe = (z - era * 146_097) as u64;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146_096) / 365;
    let y = yoe as i64 + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let m = if mp < 10 { mp + 3 } else { mp - 9 };
    let y = y + if m <= 2 { 1 } else { 0 };
    (y as i32, m as u32, d as u32)
}

fn format_offset_date(now: &LocalNow, days_delta: i64) -> String {
    const WDAYS: [&str; 7] = ["日", "一", "二", "三", "四", "五", "六"];
    let days = days_from_civil(now.year, now.mon as u32, now.day as u32) + days_delta;
    let (y, m, d) = civil_from_days(days);
    let widx = (days + 4).rem_euclid(7) as usize;
    format!("{:04}-{:02}-{:02} ({})", y, m, d, WDAYS[widx])
}

fn days_until_next_monday(now: &LocalNow) -> i64 {
    let days = days_from_civil(now.year, now.mon as u32, now.day as u32);
    let widx = (days + 4).rem_euclid(7);
    let diff = (8 - widx).rem_euclid(7);
    if diff == 0 { 7 } else { diff }
}

fn greeting_for_hour(hour: i32) -> &'static str {
    match hour {
        5..=10 => "早安！",
        11..=13 => "午安！",
        14..=17 => "下午好！",
        18..=21 => "晚安！",
        _ => "夜深了，辛苦了！",
    }
}

fn current_unix_secs() -> Option<i64> {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .ok()
        .map(|d| d.as_secs() as i64)
}

fn current_unix_millis() -> Option<i64> {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .ok()
        .map(|d| d.as_millis() as i64)
}

fn splitmix64(mut x: u64) -> u64 {
    x = x.wrapping_add(0x9e37_79b9_7f4a_7c15);
    x = (x ^ (x >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
    x = (x ^ (x >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
    x ^ (x >> 31)
}

#[cfg(unix)]
fn fill_os_random(buf: &mut [u8]) -> bool {
    use std::io::Read;
    std::fs::File::open("/dev/urandom")
        .and_then(|mut f| f.read_exact(buf))
        .is_ok()
}

#[cfg(windows)]
fn fill_os_random(buf: &mut [u8]) -> bool {
    #[link(name = "bcrypt")]
    extern "system" {
        fn BCryptGenRandom(
            h_algorithm: *mut std::ffi::c_void,
            pb_buffer: *mut u8,
            cb_buffer: u32,
            dw_flags: u32,
        ) -> i32;
    }
    const BCRYPT_USE_SYSTEM_PREFERRED_RNG: u32 = 0x0000_0002;
    let status = unsafe {
        BCryptGenRandom(
            std::ptr::null_mut(),
            buf.as_mut_ptr(),
            buf.len() as u32,
            BCRYPT_USE_SYSTEM_PREFERRED_RNG,
        )
    };
    status == 0
}

fn fill_secure_random(buf: &mut [u8]) {
    if fill_os_random(buf) {
        return;
    }
    use std::collections::hash_map::RandomState;
    use std::hash::{BuildHasher, Hasher};
    let nanos = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_nanos() as u64)
        .unwrap_or(0);
    let mut seed = RandomState::new().build_hasher().finish() ^ nanos;
    for chunk in buf.chunks_mut(8) {
        let seq = RNG_SEQ.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
        seed = splitmix64(seed ^ seq.rotate_left(17));
        let bytes = seed.to_le_bytes();
        for (dst, src) in chunk.iter_mut().zip(bytes.iter()) {
            *dst = *src;
        }
    }
}

fn next_rand_index(bound: usize) -> usize {
    debug_assert!(bound > 0 && bound <= 256);
    let limit = (256 / bound) * bound;
    let mut b = [0u8; 1];
    loop {
        fill_secure_random(&mut b);
        if (b[0] as usize) < limit {
            return (b[0] as usize) % bound;
        }
    }
}

fn generate_uuid_v4() -> String {
    let mut b = [0u8; 16];
    fill_secure_random(&mut b);
    b[6] = (b[6] & 0x0f) | 0x40;
    b[8] = (b[8] & 0x3f) | 0x80;
    format!(
        "{:02x}{:02x}{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}",
        b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
        b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15],
    )
}

fn generate_password(len: usize) -> String {
    const UPPER: &[u8] = b"ABCDEFGHJKLMNPQRSTUVWXYZ";
    const LOWER: &[u8] = b"abcdefghijkmnpqrstuvwxyz";
    const DIGIT: &[u8] = b"23456789";
    const SYM: &[u8] = b"!@#$%^&*-_=+?";
    const ALL: &[u8] = b"ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789!@#$%^&*-_=+?";

    let target = len.max(8);
    let mut chars = Vec::with_capacity(target);
    chars.push(UPPER[next_rand_index(UPPER.len())]);
    chars.push(LOWER[next_rand_index(LOWER.len())]);
    chars.push(DIGIT[next_rand_index(DIGIT.len())]);
    chars.push(SYM[next_rand_index(SYM.len())]);
    while chars.len() < target {
        chars.push(ALL[next_rand_index(ALL.len())]);
    }
    for i in (1..chars.len()).rev() {
        let j = next_rand_index(i + 1);
        chars.swap(i, j);
    }
    String::from_utf8(chars).unwrap_or_default()
}

fn truncate_preview(s: &str, max_chars: usize) -> String {
    let flat = s.replace('\r', "").replace('\n', "↵");
    let mut count = 0usize;
    let mut out = String::new();
    for ch in flat.chars() {
        if count >= max_chars {
            out.push('…');
            break;
        }
        out.push(ch);
        count += 1;
    }
    out
}

fn expand_dynamic_vars(raw: &str) -> String {
    if !raw.contains('{') {
        return raw.to_string();
    }
    let Some(now) = current_local_now() else {
        return raw.to_string();
    };
    raw.replace("{date}", &now.iso_date())
        .replace("{date_zh}", &now.zh_date())
        .replace("{time}", &now.hm_time())
        .replace("{datetime}", &now.datetime())
        .replace("{weekday}", &format!("週{}", now.wday_zh))
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct CedryuRuntimeConfig {
    pub vertical_candidate_list: bool,
    pub auto_switch_english: bool,
    pub enable_autocomplete: bool,
    pub enable_typo_correction: bool,
    pub smart_punctuation: bool,
    pub smart_helpers: bool,
    pub auto_space_zh_en: bool,
    pub enable_quick_punctuation: bool,
    pub candidate_page_size: u32,
    pub feedback_threshold: u32,
    pub enable_japanese: bool,
}

impl Default for CedryuRuntimeConfig {
    fn default() -> Self {
        Self {
            vertical_candidate_list: true,
            auto_switch_english: true,
            enable_autocomplete: true,
            enable_typo_correction: true,
            smart_punctuation: true,
            smart_helpers: true,
            auto_space_zh_en: false,
            enable_quick_punctuation: true,
            candidate_page_size: 9,
            feedback_threshold: 2,
            enable_japanese: true,
        }
    }
}

static GLOBAL_CONFIG: OnceLock<RwLock<CedryuRuntimeConfig>> = OnceLock::new();
static GLOBAL_SNIPPETS: OnceLock<RwLock<Vec<(String, String)>>> = OnceLock::new();
static GLOBAL_USER_WORDS: OnceLock<RwLock<HashMap<String, u32>>> = OnceLock::new();
static GLOBAL_USER_PHRASES: OnceLock<RwLock<HashMap<String, u32>>> = OnceLock::new();
static ENGLISH_DICT: OnceLock<EnglishDict> = OnceLock::new();

fn config_lock() -> &'static RwLock<CedryuRuntimeConfig> {
    GLOBAL_CONFIG.get_or_init(|| RwLock::new(CedryuRuntimeConfig::default()))
}

fn current_config() -> CedryuRuntimeConfig {
    config_lock().read().map(|g| *g).unwrap_or_default()
}

fn config_dir() -> Option<PathBuf> {
    #[cfg(windows)]
    {
        return std::env::var_os("APPDATA")
            .map(PathBuf::from)
            .or_else(|| std::env::var_os("USERPROFILE").map(|h| PathBuf::from(h).join(".config")))
            .map(|p| p.join("cedryu-type"));
    }
    #[cfg(not(windows))]
    {
        std::env::var_os("XDG_CONFIG_HOME")
            .map(PathBuf::from)
            .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")))
            .map(|p| p.join("cedryu-type"))
    }
}

fn load_snippets_from_disk() -> Vec<(String, String)> {
    let Some(dir) = config_dir() else { return Vec::new(); };
    let path = dir.join("snippets.tsv");
    if !path.exists() {
        let _ = fs::create_dir_all(&dir);
        let sample = "# Cedryu Type 自訂快捷詞庫（格式：觸發詞<Tab>展開內容）\n\
                      # 支援動態變數：{date} {date_zh} {time} {datetime} {weekday}\n\
                      sig\tBest regards, Cedryu\n\
                      shrug\t¯\\_(ツ)_/¯\n\
                      arr\t→\n\
                      log\t[{date} {time}] \n";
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
            exact.push((k.clone(), expand_dynamic_vars(v)));
        } else if low.len() >= 2 && k.starts_with(&low) {
            prefixed.push((k.clone(), expand_dynamic_vars(v)));
        }
    }
    exact.extend(prefixed);
    exact.truncate(limit);
    exact
}

fn load_user_words_from_disk() -> HashMap<String, u32> {
    let Some(dir) = config_dir() else { return HashMap::new(); };
    let path = dir.join("user_words.tsv");
    let Ok(content) = fs::read_to_string(&path) else { return HashMap::new(); };
    let mut map = HashMap::new();
    for line in content.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() || trimmed.starts_with('#') { continue; }
        if let Some((w, cnt)) = trimmed.split_once('\t') {
            if let Ok(n) = cnt.parse::<u32>() {
                let lw = w.trim().to_ascii_lowercase();
                if lw.len() >= 3 && lw.len() <= 24 && lw.bytes().all(|b| b.is_ascii_alphabetic()) {
                    map.insert(lw, n);
                }
            }
        }
    }
    map
}

fn user_words_lock() -> &'static RwLock<HashMap<String, u32>> {
    GLOBAL_USER_WORDS.get_or_init(|| RwLock::new(load_user_words_from_disk()))
}

fn is_user_word(word_low: &str) -> bool {
    user_words_lock().read().map_or(false, |g| g.contains_key(word_low))
}

fn complete_user_words(prefix_low: &str, limit: usize) -> Vec<String> {
    if prefix_low.len() < 2 || limit == 0 { return Vec::new(); }
    let Ok(guard) = user_words_lock().read() else { return Vec::new(); };
    let mut hits: Vec<(&String, u32)> = guard
        .iter()
        .filter(|(w, _)| w.as_str() != prefix_low && w.starts_with(prefix_low))
        .map(|(w, &cnt)| (w, cnt))
        .collect();
    hits.sort_unstable_by(|a, b| b.1.cmp(&a.1).then_with(|| a.0.cmp(b.0)));
    hits.into_iter().take(limit).map(|(w, _)| w.clone()).collect()
}

fn learn_user_english_word(raw: &str) {
    if raw.len() < 3 || raw.len() > 24 || !raw.bytes().all(|b| b.is_ascii_alphabetic()) {
        return;
    }
    let low = raw.to_ascii_lowercase();
    if EnglishDict::global().word_rank(&low).is_some() || parse_bopomofo(&low).is_some() {
        return;
    }
    if let Ok(mut guard) = user_words_lock().write() {
        let entry = guard.entry(low).or_insert(0);
        *entry = entry.saturating_add(1);
        if let Some(dir) = config_dir() {
            let _ = fs::create_dir_all(&dir);
            let mut entries: Vec<(&String, &u32)> = guard.iter().collect();
            entries.sort_unstable_by(|a, b| b.1.cmp(&a.1).then_with(|| a.0.cmp(b.0)));
            let mut out = String::from("# Cedryu Type 自動學習的個人英文詞彙\n");
            for (w, cnt) in entries.into_iter().take(2000) {
                out.push_str(&format!("{w}\t{cnt}\n"));
            }
            let _ = fs::write(dir.join("user_words.tsv"), out);
        }
    }
}

/// 延續使用者輸入的大小寫風格（Pyth -> Python, PYTH -> PYTHON）
fn load_user_phrases_from_disk() -> HashMap<String, u32> {
    let Some(dir) = config_dir() else { return HashMap::new(); };
    let path = dir.join("user_phrases.tsv");
    let Ok(content) = fs::read_to_string(&path) else { return HashMap::new(); };
    let mut map = HashMap::new();
    for line in content.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() || trimmed.starts_with('#') { continue; }
        if let Some((phrase, cnt)) = trimmed.split_once('\t') {
            if let Ok(n) = cnt.parse::<u32>() {
                let p = phrase.trim();
                let len = p.chars().count();
                if (2..=12).contains(&len) && p.chars().all(is_cjk_char) {
                    map.insert(p.to_string(), n);
                }
            }
        }
    }
    map
}

fn user_phrases_lock() -> &'static RwLock<HashMap<String, u32>> {
    GLOBAL_USER_PHRASES.get_or_init(|| RwLock::new(load_user_phrases_from_disk()))
}

fn learn_user_chinese_phrase(committed: &str) {
    let mut run = String::new();
    let mut learned: Vec<String> = Vec::new();
    for ch in committed.chars() {
        if is_cjk_char(ch) {
            run.push(ch);
        } else {
            let len = run.chars().count();
            if (2..=12).contains(&len) {
                learned.push(std::mem::take(&mut run));
            } else {
                run.clear();
            }
        }
    }
    let len = run.chars().count();
    if (2..=12).contains(&len) {
        learned.push(run);
    }
    if learned.is_empty() { return; }

    if let Ok(mut guard) = user_phrases_lock().write() {
        for phrase in learned {
            let entry = guard.entry(phrase).or_insert(0);
            *entry = entry.saturating_add(1);
        }
        if let Some(dir) = config_dir() {
            let _ = fs::create_dir_all(&dir);
            let mut entries: Vec<(&String, &u32)> = guard.iter().collect();
            entries.sort_unstable_by(|a, b| b.1.cmp(&a.1).then_with(|| a.0.cmp(b.0)));
            let mut out = String::from("# Cedryu Type 自動學習的個人中文詞句\n");
            for (phrase, cnt) in entries.into_iter().take(2000) {
                out.push_str(&format!("{phrase}\t{cnt}\n"));
            }
            let _ = fs::write(dir.join("user_phrases.tsv"), out);
        }
    }
}

fn predict_chinese_phrases(prefix: &str, limit: usize) -> Vec<String> {
    let pref_len = prefix.chars().count();
    if pref_len == 0 || pref_len >= 12 || limit == 0 || !prefix.chars().all(is_cjk_char) {
        return Vec::new();
    }
    let Ok(guard) = user_phrases_lock().read() else { return Vec::new(); };
    let mut hits: Vec<(&String, u32)> = guard
        .iter()
        .filter(|(p, _)| p.as_str() != prefix && p.starts_with(prefix))
        .map(|(p, &cnt)| (p, cnt))
        .collect();
    hits.sort_unstable_by(|a, b| b.1.cmp(&a.1).then_with(|| a.0.len().cmp(&b.0.len())));
    hits.into_iter().take(limit).map(|(p, _)| p.clone()).collect()
}

fn dachen_slot(ch: char) -> Option<u8> {
    let b = map_dachen(ch)?;
    if "ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙ".contains(b) {
        Some(1)
    } else if matches!(b, 'ㄧ' | 'ㄨ' | 'ㄩ') {
        Some(2)
    } else if "ㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ".contains(b) {
        Some(3)
    } else {
        None
    }
}

/// 亂序注音重排（例如 us -> su「ㄋㄧ」、lc -> cl「ㄏㄠ」、j85 -> 5j8「ㄓㄨㄚ」）
fn reorder_bopomofo(keys: &str) -> Option<String> {
    if !(2..=3).contains(&keys.len()) || !keys.is_ascii() {
        return None;
    }
    let (mut ik, mut mk, mut fk) = (None, None, None);
    for ch in keys.chars() {
        let low = ch.to_ascii_lowercase();
        match dachen_slot(low)? {
            1 => { if ik.is_some() { return None; } ik = Some(low); }
            2 => { if mk.is_some() { return None; } mk = Some(low); }
            3 => { if fk.is_some() { return None; } fk = Some(low); }
            _ => return None,
        }
    }
    let mut out = String::with_capacity(3);
    if let Some(c) = ik { out.push(c); }
    if let Some(c) = mk { out.push(c); }
    if let Some(c) = fk { out.push(c); }
    if is_toneless_complete_syllable_body(&out) { Some(out) } else { None }
}

/// 亂序注音 + 自動刪除單一冗餘誤鍵（例如 dcl -> cl「ㄏㄠ」、sux -> su「ㄋㄧ」）
fn repair_zhuyin_keys(keys: &str) -> Option<String> {
    if !(2..=4).contains(&keys.len()) || !keys.is_ascii() {
        return None;
    }
    let low = keys.to_ascii_lowercase();
    if low.len() <= 3 {
        if let Some(reordered) = reorder_bopomofo(&low) {
            return Some(reordered);
        }
    }
    if (3..=4).contains(&low.len()) {
        let bytes = low.as_bytes();
        // 優先 1：相鄰同位鍵（如 dcl 誤按 d 改按 c），保留較晚輸入的鍵
        for i in 0..bytes.len() - 1 {
            let s1 = dachen_slot(bytes[i] as char);
            let s2 = dachen_slot(bytes[i + 1] as char);
            if s1.is_some() && s1 == s2 {
                let sub = format!("{}{}", &low[..i], &low[i + 1..]);
                if is_toneless_complete_syllable_body(&sub) {
                    return Some(sub);
                }
            }
        }
        // 優先 2：誤觸尾鍵（如 sux -> su、clx -> cl）
        let pref = &low[..low.len() - 1];
        if is_toneless_complete_syllable_body(pref) {
            return Some(pref.to_string());
        }
        // 優先 3：刪除單一誤鍵後成為順序正確的有效音節
        for i in (0..bytes.len()).rev() {
            let sub = format!("{}{}", &low[..i], &low[i + 1..]);
            if is_toneless_complete_syllable_body(&sub) {
                return Some(sub);
            }
        }
        // 優先 4：刪除單一誤鍵後可重排為有效音節
        for i in (0..bytes.len()).rev() {
            let sub = format!("{}{}", &low[..i], &low[i + 1..]);
            if let Some(reordered) = reorder_bopomofo(&sub) {
                return Some(reordered);
            }
        }
    }
    None
}

struct SymbolCategory {
    name: &'static str,
    items: &'static [&'static str],
}

const SYMBOL_CATEGORIES: &[SymbolCategory] = &[
    SymbolCategory {
        name: "標點",
        items: &["，", "。", "、", "？", "！", "：", "；", "……", "——"],
    },
    SymbolCategory {
        name: "括號",
        items: &["「」", "『』", "（）", "【】", "《》", "〈〉", "“”", "‘’", "〔〕"],
    },
    SymbolCategory {
        name: "箭頭數學",
        items: &["→", "←", "↑", "↓", "↔", "±", "×", "÷", "≈"],
    },
    SymbolCategory {
        name: "常用符號",
        items: &["・", "～", "★", "☆", "✅", "⚠️", "❌", "✨", "℃"],
    },
];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum AssistantTab {
    Quick,
    Tools,
    Polish,
    Snippets,
    Symbols(usize),
}

#[derive(Clone)]
struct AssistantItem {
    label: String,
    value: String,
    tag: String,
    preview: String,
}

#[derive(Clone)]
struct SymbolPanelState {
    tab: AssistantTab,
    cursor: usize,
    items: Vec<AssistantItem>,
}

impl SymbolPanelState {
    fn open_tab(tab: AssistantTab) -> Self {
        let mut items = Vec::new();
        let tab = match tab {
            AssistantTab::Symbols(i) => AssistantTab::Symbols(i % SYMBOL_CATEGORIES.len()),
            other => other,
        };
        match tab {
            AssistantTab::Quick => {
                if let Some(now) = current_local_now() {
                    let iso = now.iso_date();
                    let zh = now.zh_date();
                    let hm = now.hm_time();
                    let tomorrow = format_offset_date(&now, 1);
                    let plus3 = format_offset_date(&now, 3);
                    let next_mon = format_offset_date(&now, days_until_next_monday(&now));
                    let greet = greeting_for_hour(now.hour).to_string();
                    items.push(AssistantItem { label: "今日日期".into(), value: iso.clone(), tag: "ISO".into(), preview: iso });
                    items.push(AssistantItem { label: "中文日期".into(), value: zh.clone(), tag: "日期".into(), preview: zh });
                    items.push(AssistantItem { label: "現在時間".into(), value: hm.clone(), tag: "時間".into(), preview: hm });
                    items.push(AssistantItem { label: "明天".into(), value: tomorrow.clone(), tag: "+1天".into(), preview: tomorrow });
                    items.push(AssistantItem { label: "+3 天".into(), value: plus3.clone(), tag: "+3天".into(), preview: plus3 });
                    items.push(AssistantItem { label: "下週一".into(), value: next_mon.clone(), tag: "週一".into(), preview: next_mon });
                    items.push(AssistantItem { label: "時段問候".into(), value: greet.clone(), tag: "問候".into(), preview: greet });
                }
                items.push(AssistantItem {
                    label: "互動教學與試打".into(),
                    value: ACTION_OPEN_GUIDE.into(),
                    tag: "教學".into(),
                    preview: "開啟教學分頁".into(),
                });
                items.push(AssistantItem {
                    label: "開啟設定視窗".into(),
                    value: ACTION_OPEN_SETTINGS.into(),
                    tag: "設定".into(),
                    preview: "介面・更新・遊戲".into(),
                });
            }
            AssistantTab::Tools => {
                items.push(AssistantItem {
                    label: "清理網址追蹤碼".into(),
                    value: ACTION_CLIP_CLEAN_URL.into(),
                    tag: "剪貼簿".into(),
                    preview: "移除 utm/fbclid/si".into(),
                });
                items.push(AssistantItem {
                    label: "剪貼簿轉 MD 連結".into(),
                    value: ACTION_CLIP_MD_LINK.into(),
                    tag: "剪貼簿".into(),
                    preview: "[](clean_url)".into(),
                });
                items.push(AssistantItem {
                    label: "整理剪貼簿空白".into(),
                    value: ACTION_CLIP_TRIM.into(),
                    tag: "剪貼簿".into(),
                    preview: "去除首尾空白與空行".into(),
                });
                items.push(AssistantItem {
                    label: "包成行內程式碼".into(),
                    value: ACTION_CLIP_CODE.into(),
                    tag: "剪貼簿".into(),
                    preview: "`剪貼簿內容`".into(),
                });
                items.push(AssistantItem {
                    label: "安全隨機 UUID v4".into(),
                    value: GEN_UUID_SENTINEL.into(),
                    tag: "產生".into(),
                    preview: "OS 安全亂數產生".into(),
                });
                items.push(AssistantItem {
                    label: "16 碼高強度密碼".into(),
                    value: GEN_PASS_SENTINEL.into(),
                    tag: "產生".into(),
                    preview: "英數符號・避易混淆".into(),
                });
                if let Some(ts) = current_unix_secs() {
                    let s = ts.to_string();
                    items.push(AssistantItem { label: "Unix 時間戳 (秒)".into(), value: s.clone(), tag: "時間".into(), preview: s });
                }
                if let Some(ms) = current_unix_millis() {
                    let s = ms.to_string();
                    items.push(AssistantItem { label: "Unix 時間戳 (毫秒)".into(), value: s.clone(), tag: "時間".into(), preview: s });
                }
            }
            AssistantTab::Polish => {
                items.push(AssistantItem {
                    label: "模仿我的語氣".into(),
                    value: ACTION_STYLE_MIMIC.into(),
                    tag: "語氣".into(),
                    preview: "套用本機個人口癖指紋".into(),
                });
                items.push(AssistantItem {
                    label: "商務禮貌潤飾".into(),
                    value: ACTION_STYLE_BUSINESS.into(),
                    tag: "語氣".into(),
                    preview: "職場敬語・緩衝收尾".into(),
                });
                items.push(AssistantItem {
                    label: "親切柔和口吻".into(),
                    value: ACTION_STYLE_WARM.into(),
                    tag: "語氣".into(),
                    preview: "軟化直白指令・加～".into(),
                });
                items.push(AssistantItem {
                    label: "精簡重點條列".into(),
                    value: ACTION_STYLE_BULLETS.into(),
                    tag: "語氣".into(),
                    preview: "去贅字・自動轉項目".into(),
                });
                items.push(AssistantItem {
                    label: "輕鬆社群風格".into(),
                    value: ACTION_STYLE_CASUAL.into(),
                    tag: "語氣".into(),
                    preview: "活潑口語・去官腔".into(),
                });
                items.push(AssistantItem {
                    label: "英文職場潤飾".into(),
                    value: ACTION_STYLE_EN_PRO.into(),
                    tag: "英文".into(),
                    preview: "修正縮寫・禮貌句型".into(),
                });
            }
            AssistantTab::Snippets => {
                if let Ok(guard) = snippets_lock().read() {
                    for (trig, val) in guard.iter().take(9) {
                        let expanded = expand_dynamic_vars(val);
                        let has_clip = expanded.contains("{clipboard}");
                        let out_val = if has_clip {
                            format!("{ACTION_CLIP_TPL_PREFIX}{expanded}")
                        } else {
                            expanded.clone()
                        };
                        items.push(AssistantItem {
                            label: truncate_preview(&expanded, 22),
                            value: out_val,
                            tag: format!("快捷:{trig}"),
                            preview: if has_clip { "會代入剪貼簿".into() } else { String::new() },
                        });
                    }
                }
                if items.is_empty() {
                    items.push(AssistantItem {
                        label: "尚未設定快捷詞".into(),
                        value: ACTION_OPEN_CONFIG_DIR.into(),
                        tag: "開啟資料夾".into(),
                        preview: "編輯 snippets.tsv".into(),
                    });
                }
            }
            AssistantTab::Symbols(cat_idx) => {
                let cat = &SYMBOL_CATEGORIES[cat_idx];
                for &sym in cat.items.iter().take(9) {
                    items.push(AssistantItem {
                        label: sym.to_string(),
                        value: sym.to_string(),
                        tag: cat.name.to_string(),
                        preview: String::new(),
                    });
                }
            }
        }
        Self { tab, cursor: 0, items }
    }

    fn open_category(cat_idx: usize) -> Self {
        if cat_idx < SYMBOL_CATEGORIES.len() {
            Self::open_tab(AssistantTab::Symbols(cat_idx))
        } else if cat_idx == SYMBOL_CATEGORIES.len() {
            Self::open_tab(AssistantTab::Snippets)
        } else {
            Self::open_tab(AssistantTab::Quick)
        }
    }

    fn next_on_tab(&self) -> AssistantTab {
        match self.tab {
            AssistantTab::Quick => AssistantTab::Tools,
            AssistantTab::Tools => AssistantTab::Polish,
            AssistantTab::Polish => AssistantTab::Snippets,
            AssistantTab::Snippets => AssistantTab::Symbols(0),
            AssistantTab::Symbols(i) if i + 1 < SYMBOL_CATEGORIES.len() => AssistantTab::Symbols(i + 1),
            AssistantTab::Symbols(_) => AssistantTab::Quick,
        }
    }

    fn next_on_space(&self) -> AssistantTab {
        match self.tab {
            AssistantTab::Symbols(_) => AssistantTab::Snippets,
            AssistantTab::Quick => AssistantTab::Tools,
            AssistantTab::Tools => AssistantTab::Polish,
            AssistantTab::Polish => AssistantTab::Snippets,
            AssistantTab::Snippets => AssistantTab::Quick,
        }
    }

    fn header_preedit(&self) -> String {
        match self.tab {
            AssistantTab::Quick => "🤖 Cedryu 小助理［常用］工具｜潤飾｜快捷詞｜符號".to_string(),
            AssistantTab::Tools => "🤖 Cedryu 小助理 常用［工具］潤飾｜快捷詞｜符號".to_string(),
            AssistantTab::Polish => "🤖 Cedryu 小助理 常用｜工具［潤飾］快捷詞｜符號".to_string(),
            AssistantTab::Snippets => "🤖 Cedryu 小助理 常用｜工具｜潤飾［快捷詞］符號".to_string(),
            AssistantTab::Symbols(i) => {
                format!(
                    "🤖 Cedryu 小助理 常用｜工具｜潤飾｜快捷詞［符號·{}］",
                    SYMBOL_CATEGORIES[i].name
                )
            }
        }
    }

    fn display_labels(&self) -> Vec<String> {
        self.items
            .iter()
            .map(|it| {
                let lbl = it.label.replace('\n', "↵");
                if it.preview.is_empty() {
                    format!("{lbl}\t{}", it.tag)
                } else {
                    format!("{lbl}\t{}｜{}", it.tag, it.preview.replace('\n', "↵"))
                }
            })
            .collect()
    }
}

fn apply_case(template: &str, word: &str) -> String {
    if template.is_empty() || word.is_empty() {
        return word.to_string();
    }
    let alphas: Vec<char> = template.chars().filter(|c| c.is_ascii_alphabetic()).collect();
    if alphas.is_empty() {
        return word.to_string();
    }
    if alphas.len() >= 2 && alphas.iter().all(|c| c.is_ascii_uppercase()) {
        return word.to_ascii_uppercase();
    }
    if template.as_bytes()[0].is_ascii_uppercase()
        && alphas.iter().skip(1).all(|c| c.is_ascii_lowercase())
    {
        let mut chars = word.chars();
        if let Some(first) = chars.next() {
            let mut out = String::with_capacity(word.len());
            out.push(first.to_ascii_uppercase());
            out.push_str(chars.as_str());
            return out;
        }
    }
    word.to_string()
}

/// 內建輕量算式解析器（支援 + - * / % 與括號，無外部相依）
struct CalcParser<'a> {
    b: &'a [u8],
    i: usize,
}

impl<'a> CalcParser<'a> {
    fn skip_ws(&mut self) {
        while self.i < self.b.len() && self.b[self.i].is_ascii_whitespace() {
            self.i += 1;
        }
    }

    fn parse_expr(&mut self, depth: u8) -> Option<f64> {
        if depth > 16 { return None; }
        let mut val = self.parse_term(depth + 1)?;
        loop {
            self.skip_ws();
            if self.i < self.b.len() && matches!(self.b[self.i], b'+' | b'-') {
                let op = self.b[self.i];
                self.i += 1;
                let rhs = self.parse_term(depth + 1)?;
                val = if op == b'+' { val + rhs } else { val - rhs };
            } else {
                break;
            }
        }
        Some(val)
    }

    fn parse_term(&mut self, depth: u8) -> Option<f64> {
        let mut val = self.parse_factor(depth + 1)?;
        loop {
            self.skip_ws();
            if self.i < self.b.len() && matches!(self.b[self.i], b'*' | b'/' | b'%') {
                let op = self.b[self.i];
                self.i += 1;
                let rhs = self.parse_factor(depth + 1)?;
                if op == b'*' {
                    val *= rhs;
                } else {
                    if rhs.abs() < 1e-12 { return None; }
                    val = if op == b'/' { val / rhs } else { val % rhs };
                }
            } else {
                break;
            }
        }
        Some(val)
    }

    fn parse_factor(&mut self, depth: u8) -> Option<f64> {
        if depth > 24 { return None; }
        self.skip_ws();
        if self.i >= self.b.len() { return None; }
        match self.b[self.i] {
            b'+' => {
                self.i += 1;
                self.parse_factor(depth + 1)
            }
            b'-' => {
                self.i += 1;
                self.parse_factor(depth + 1).map(|v| -v)
            }
            b'(' => {
                self.i += 1;
                let v = self.parse_expr(depth + 1)?;
                self.skip_ws();
                if self.i >= self.b.len() || self.b[self.i] != b')' {
                    return None;
                }
                self.i += 1;
                Some(v)
            }
            _ => {
                let start = self.i;
                let mut dot = false;
                while self.i < self.b.len() {
                    let c = self.b[self.i];
                    if c.is_ascii_digit() {
                        self.i += 1;
                    } else if c == b'.' && !dot {
                        dot = true;
                        self.i += 1;
                    } else {
                        break;
                    }
                }
                if self.i == start { return None; }
                std::str::from_utf8(&self.b[start..self.i]).ok()?.parse::<f64>().ok()
            }
        }
    }
}

fn eval_calc(expr: &str) -> Option<String> {
    let trimmed = expr.trim();
    if trimmed.len() < 3 || !trimmed.bytes().any(|b| matches!(b, b'+' | b'-' | b'*' | b'/' | b'%')) {
        return None;
    }
    let mut p = CalcParser { b: trimmed.as_bytes(), i: 0 };
    let val = p.parse_expr(0)?;
    p.skip_ws();
    if p.i != p.b.len() || !val.is_finite() {
        return None;
    }
    let rounded = val.round();
    if (val - rounded).abs() < 1e-9 && rounded.abs() < 9e15 {
        return Some(format!("{}", rounded as i64));
    }
    let s = format!("{val:.6}");
    Some(s.trim_end_matches('0').trim_end_matches('.').to_string())
}

const RAW_EN_WORDS: &str = include_str!("../data/en_words.txt");

fn is_damerau_1(a: &[u8], b: &[u8]) -> bool {
    let (la, lb) = (a.len(), b.len());
    if la.abs_diff(lb) > 1 || a == b {
        return false;
    }
    if la == lb {
        let mut d1 = None;
        let mut d2 = None;
        for i in 0..la {
            if a[i] != b[i] {
                if d1.is_none() {
                    d1 = Some(i);
                } else if d2.is_none() {
                    d2 = Some(i);
                } else {
                    return false;
                }
            }
        }
        return match (d1, d2) {
            (Some(_), None) => true,
            (Some(i), Some(j)) => j == i + 1 && a[i] == b[j] && a[j] == b[i],
            _ => false,
        };
    }
    let (short, long) = if la < lb { (a, b) } else { (b, a) };
    let (mut i, mut j, mut skipped) = (0usize, 0usize, false);
    while i < short.len() && j < long.len() {
        if short[i] == long[j] {
            i += 1;
            j += 1;
        } else if !skipped {
            skipped = true;
            j += 1;
        } else {
            return false;
        }
    }
    true
}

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

    fn has_prefix(&self, prefix_low: &str) -> bool {
        let start = self.sorted.partition_point(|(w, _)| *w < prefix_low);
        self.sorted.get(start).map_or(false, |(w, _)| w.starts_with(prefix_low))
    }

    fn complete(&self, prefix: &str, limit: usize) -> Vec<String> {
        if prefix.len() < 2 || limit == 0 { return Vec::new(); }
        let low = prefix.to_ascii_lowercase();
        let mut results = complete_user_words(&low, limit);
        let remain = limit.saturating_sub(results.len());
        if remain == 0 {
            return results;
        }

        let start = self.sorted.partition_point(|(w, _)| *w < low.as_str());
        let mut hits: Vec<(&str, u32)> = Vec::new();
        for &(w, r) in &self.sorted[start..] {
            if !w.starts_with(&low) { break; }
            if w != low && !results.iter().any(|u| u == w) {
                hits.push((w, r));
            }
            if hits.len() >= 128 { break; }
        }
        hits.sort_unstable_by_key(|&(_, r)| r);
        results.extend(hits.into_iter().take(remain).map(|(w, _)| w.to_string()));
        results
    }

    fn suggest_typos(&self, word: &str, limit: usize) -> Vec<String> {
        if word.len() < 3 || limit == 0 || !word.bytes().all(|b| b.is_ascii_alphabetic()) {
            return Vec::new();
        }
        let low = word.to_ascii_lowercase();
        if self.word_rank(&low).is_some() || is_user_word(&low) {
            return Vec::new();
        }
        let target = low.as_bytes();
        let first = target[0];
        let mut matches: Vec<(u8, u32, &str)> = Vec::new();

        for &(cand, rank) in &self.sorted {
            let cb = cand.as_bytes();
            if cb.len().abs_diff(target.len()) > 1 {
                continue;
            }
            if is_damerau_1(target, cb) {
                let first_penalty = u8::from(cb[0] != first);
                matches.push((first_penalty, rank, cand));
            }
        }
        matches.sort_unstable_by_key(|&(p, r, _)| (p, r));
        matches.into_iter().take(limit).map(|(_, _, w)| w.to_string()).collect()
    }
}

const ALWAYS_ENGLISH_2LETTER: &[&str] = &[
    "am", "an", "as", "at", "be", "by", "cd", "cp", "db", "do", "go",
    "he", "hi", "id", "if", "in", "io", "ip", "is", "it", "js", "ls",
    "md", "me", "mv", "my", "no", "of", "ok", "on", "or", "os", "pc",
    "pm", "pr", "py", "rs", "sh", "so", "to", "ts", "tv", "us", "ux",
    "vi", "vs", "we", "yo",
];

const CONTEXT_AMBIGUOUS_2LETTER: &[&str] = &["ai", "up", "ui", "vm", "rm"];

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InputLang {
    Zhuyin,
    English,
    Japanese,
}

#[derive(Debug, Clone, Copy)]
struct ContextHint {
    in_zhuyin_buffer: bool,
    english_streak: u8,
    jp_streak: u8,
    kana_tail: bool,
    app_profile: smart_context::AppProfile,
    before_buf: [u8; 64],
    before_len: u8,
}

impl Default for ContextHint {
    fn default() -> Self {
        Self {
            in_zhuyin_buffer: false,
            english_streak: 0,
            jp_streak: 0,
            kana_tail: false,
            app_profile: smart_context::AppProfile::General,
            before_buf: [0u8; 64],
            before_len: 0,
        }
    }
}

impl ContextHint {
    fn set_before(&mut self, tail: &str) {
        let mut bytes = tail.as_bytes();
        if bytes.len() > 64 {
            let mut start = bytes.len() - 64;
            while start < bytes.len() && !tail.is_char_boundary(start) {
                start += 1;
            }
            bytes = &bytes[start..];
        }
        self.before_buf[..bytes.len()].copy_from_slice(bytes);
        self.before_len = bytes.len() as u8;
    }

    fn before_str(&self) -> &str {
        std::str::from_utf8(&self.before_buf[..self.before_len as usize]).unwrap_or("")
    }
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

/// 非注音鍵位的中文標點：僅在中文語境中直接輸出全形，不干擾英文與程式碼
fn smart_zh_punctuation(ch: char) -> Option<&'static str> {
    match ch {
        '?' => Some("？"),
        '!' => Some("！"),
        ':' => Some("："),
        '[' => Some("「"),
        ']' => Some("」"),
        '{' => Some("『"),
        '}' => Some("』"),
        '(' => Some("（"),
        ')' => Some("）"),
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

fn is_toneless_complete_syllable_body(keys: &str) -> bool {
    let Some(p) = parse_bopomofo(keys) else { return false };
    if p.has_tone { return false; }
    if p.med.is_some() || p.fin.is_some() { return true; }
    matches!(p.init, Some('ㄓ' | 'ㄔ' | 'ㄕ' | 'ㄖ' | 'ㄗ' | 'ㄘ' | 'ㄙ'))
}

fn is_calc_expr_char(ch: char) -> bool {
    ch.is_ascii_digit() || matches!(ch, '+' | '-' | '*' | '/' | '(' | ')' | '.')
}

/// 判斷是否為「正在輸入的算式」（且不與有效大千注音音節衝突）
fn is_calc_expression_token(tok: &str) -> bool {
    let expr = tok.strip_prefix('=').unwrap_or(tok);
    let expr = expr.strip_suffix('=').unwrap_or(expr);
    if expr.len() < 2 || !expr.is_ascii() || !expr.chars().all(is_calc_expr_char) {
        return false;
    }
    let bytes = expr.as_bytes();
    let has_digit = bytes.iter().any(|b| b.is_ascii_digit());
    let has_binary_op = bytes.iter().enumerate().any(|(i, &b)| {
        i > 0
            && matches!(b, b'+' | b'-' | b'*' | b'/')
            && (bytes[i - 1].is_ascii_digit() || bytes[i - 1] == b')')
    });
    if !has_digit || !has_binary_op {
        return false;
    }
    // 避開單純有效的無聲調注音（例如 5/ ㄓㄥ、2. ㄉㄡ）
    !is_toneless_complete_syllable_body(expr)
}

/// 判斷輸入下一個字元 ch 時，是否應該把它留在算式 token 裡（免撞注音聲調或標點）
fn should_continue_calc(token: &str, ch: char) -> bool {
    if token.is_empty() || !token.is_ascii() || token.ends_with('=') {
        return false;
    }
    if token.starts_with('=') {
        return is_calc_expr_char(ch) || ch == '=';
    }
    if !token.chars().all(is_calc_expr_char) {
        return false;
    }
    let has_digit = token.bytes().any(|b| b.is_ascii_digit());
    if !has_digit {
        return false;
    }
    // 已經是算式（已有運算子且非注音）：後續數字（含 3/4/6/7）、運算子、括號與結尾 '=' 全留算式
    if is_calc_expression_token(token) {
        return is_calc_expr_char(ch) || ch == '=';
    }
    // 純數字階段：'+' 與 '*' 絕不可能是注音鍵，直接進入算式
    if matches!(ch, '+' | '*') {
        return true;
    }
    // '-'、'/'、'.' 只有在合起來不是合法注音時才進入算式（例如 10/、5-、100/ 可以；5/、2. 維持注音）
    if matches!(ch, '-' | '/' | '.') {
        let mut combined = String::with_capacity(token.len() + 1);
        combined.push_str(token);
        combined.push(ch);
        return !is_toneless_complete_syllable_body(&combined);
    }
    false
}

/// 抽取可計算的算式（支援 128*4、128*4=、=128*4，並排除 YYYY-MM-DD 日期）
fn extract_calc_expr(tok: &str) -> Option<&str> {
    if let Some(expr) = tok.strip_prefix('=') {
        return Some(expr);
    }
    let expr = tok.strip_suffix('=').unwrap_or(tok);
    if !is_calc_expression_token(expr) {
        return None;
    }
    let dash_count = expr.bytes().filter(|&b| b == b'-').count();
    if dash_count == 2 && expr.len() >= 8 && expr.as_bytes().get(4) == Some(&b'-') {
        return None;
    }
    Some(expr)
}

fn is_literal_tech_token(tok: &str) -> bool {
    if tok.len() < 2 {
        return false;
    }
    if tok.starts_with('=') || is_calc_expression_token(tok) {
        return true;
    }
    let low = tok.to_ascii_lowercase();
    if low.contains("://") || low.starts_with("www.") || tok.contains('@') || tok.contains('_') {
        return true;
    }
    if tok.starts_with("--") || tok.starts_with("./") || tok.starts_with("../") || tok.starts_with("~/") {
        return true;
    }
    if tok.starts_with('/') && tok.bytes().any(|b| b.is_ascii_alphabetic()) {
        return true;
    }
    if tok.bytes().filter(|&b| b == b'.').count() >= 2 {
        return true;
    }
    if let Some(dash) = tok.find('-') {
        if dash >= 2 && tok[..dash].bytes().any(|b| b.is_ascii_alphabetic()) {
            return true;
        }
    }
    false
}

fn is_sep_punct(b: u8) -> bool {
    matches!(
        b,
        b'!' | b'?' | b':' | b'(' | b')' | b'[' | b']' | b'{' | b'}'
            | b'"' | b'\'' | b'`' | b'~' | b'@' | b'#' | b'$' | b'%'
            | b'^' | b'&' | b'*' | b'+' | b'=' | b'|' | b'\\' | b'<'
            | b'>' | b',' | b'.' | b';' | b'/'
    )
}

fn is_cjk_char(ch: char) -> bool {
    matches!(ch as u32, 0x3400..=0x4DBF | 0x4E00..=0x9FFF | 0xF900..=0xFAFF | 0x3105..=0x312F)
}

fn split_english_and_zhuyin(token: &str, is_tone_key: bool) -> Option<(&str, &str)> {
    if !token.is_ascii() || token.len() < 2 || is_literal_tech_token(token) {
        return None;
    }
    let dict = EnglishDict::global();
    let low = token.to_ascii_lowercase();
    if dict.word_rank(&low).is_some() || is_user_word(&low) {
        return None;
    }
    if !is_tone_key {
        if dict.has_prefix(&low) {
            return None;
        }
        if matches!(token.as_bytes()[token.len() - 1], b',' | b'.' | b';' | b'/' | b'-')
            && dict.word_rank(&low[..low.len() - 1]).is_some()
        {
            return None;
        }
    }

    let n = token.len();
    let mut best: Option<(u32, usize)> = None;

    for tail_len in [3usize, 2, 1] {
        if n <= tail_len {
            continue;
        }
        let idx = n - tail_len;
        let prefix = &token[..idx];
        let tail = &token[idx..];

        if tail.bytes().any(|b| b.is_ascii_uppercase()) {
            continue;
        }
        if !is_toneless_complete_syllable_body(tail) {
            continue;
        }
        let pref_last = prefix.as_bytes()[prefix.len() - 1];
        if pref_last.is_ascii_digit() {
            continue;
        }
        if tail_len == 1 && matches!(tail.as_bytes()[0], b',' | b'.' | b';' | b'/' | b'-') {
            continue;
        }

        let tail_all_digits = tail.bytes().all(|b| b.is_ascii_digit());
        let tail_has_non_alpha = tail.bytes().any(|b| !b.is_ascii_alphabetic());
        let tail_low = &low[idx..];

        if !is_tone_key {
            if tail_len < 2 || tail_all_digits {
                continue;
            }
            if tail_len == 2
                && (ALWAYS_ENGLISH_2LETTER.contains(&tail_low)
                    || CONTEXT_AMBIGUOUS_2LETTER.contains(&tail_low))
            {
                continue;
            }
        }

        let pref_low = &low[..idx];
        let pref_known = dict.word_rank(pref_low).is_some() || is_user_word(pref_low);
        let pref_ends_punct = is_sep_punct(pref_last);
        let pref_all_upper = prefix.len() >= 2
            && prefix.bytes().all(|b| b.is_ascii_alphabetic())
            && prefix.bytes().all(|b| b.is_ascii_uppercase());

        let mut score: u32 = 0;
        if pref_ends_punct {
            if prefix.len() < 2 {
                continue;
            }
            score += 90;
        } else if pref_known {
            if tail_all_digits && prefix.len() <= 3 {
                continue;
            }
            score += 85;
        } else if pref_all_upper {
            score += 80;
        } else if is_tone_key && prefix.len() >= 3 && prefix.bytes().all(|b| b.is_ascii_alphabetic()) {
            if tail_len < 2 || tail_all_digits {
                continue;
            }
            score += 55;
        } else {
            continue;
        }

        score += (tail_len as u32) * 12;
        if tail_has_non_alpha && !tail_all_digits {
            score += 15;
        }

        if best.map_or(true, |(best_score, _)| score > best_score) {
            best = Some((score, idx));
        }
    }

    best.map(|(_, idx)| (&token[..idx], &token[idx..]))
}

fn is_common_file_ext_or_tld(ext_low: &str) -> bool {
    matches!(
        ext_low,
        "rs" | "py" | "js" | "ts" | "jsx" | "tsx" | "go" | "sh" | "zsh" | "bash"
            | "md" | "txt" | "json" | "toml" | "yaml" | "yml" | "xml" | "html"
            | "htm" | "css" | "scss" | "c" | "cc" | "cpp" | "h" | "hpp" | "java"
            | "kt" | "swift" | "rb" | "php" | "lua" | "zig" | "sql" | "csv" | "tsv"
            | "pdf" | "doc" | "docx" | "xls" | "xlsx" | "ppt" | "pptx" | "png"
            | "jpg" | "jpeg" | "gif" | "svg" | "webp" | "ico" | "mp3" | "mp4"
            | "zip" | "tar" | "gz" | "xz" | "7z" | "exe" | "dll" | "so" | "dylib"
            | "bin" | "deb" | "rpm" | "msi" | "iso" | "log" | "lock" | "cfg" | "conf"
            | "ini" | "env" | "bak" | "tmp" | "out" | "bat" | "cmd" | "ps1" | "iss"
            | "com" | "org" | "net" | "edu" | "gov" | "io" | "dev" | "app" | "ai"
            | "tw" | "jp" | "uk" | "us" | "cn" | "de" | "fr" | "co"
    )
}

/// 反向跨語言切分：（漏按空白鍵的一聲注音前綴）＋（英文單字尾，如 `v.bug` -> `修 bug`、`d9api` -> `開 api`、`wjogit` -> `推 git`）
fn split_zhuyin_and_english(token: &str) -> Option<(&str, &str)> {
    if !token.is_ascii() || token.len() < 4 || is_literal_tech_token(token) {
        return None;
    }
    let dict = EnglishDict::global();
    let low = token.to_ascii_lowercase();
    if dict.word_rank(&low).is_some()
        || is_user_word(&low)
        || dict.has_prefix(&low)
        || (low.bytes().all(|b| b.is_ascii_lowercase()) && !dict.suggest_typos(&low, 1).is_empty())
        || (current_config().enable_japanese && japanese::is_strong_japanese_romaji(&low, false))
    {
        return None;
    }
    for zh_len in [3usize, 2] {
        if token.len() < zh_len + 2 {
            continue;
        }
        let zh_pref = &token[..zh_len];
        let en_tail = &token[zh_len..];
        if zh_pref.bytes().any(|b| b.is_ascii_uppercase())
            || !zh_pref.bytes().any(|b| b.is_ascii_lowercase())
            || !is_toneless_complete_syllable_body(zh_pref)
        {
            continue;
        }
        if !en_tail.bytes().all(|b| b.is_ascii_alphabetic()) {
            continue;
        }
        let en_low = &low[zh_len..];
        if zh_pref.ends_with('.') && is_common_file_ext_or_tld(en_low) {
            continue;
        }
        let has_dachen_non_alpha = zh_pref.bytes().any(|b| !b.is_ascii_alphabetic());
        let strong_three_alpha = zh_len == 3
            && zh_pref.bytes().all(|b| b.is_ascii_lowercase())
            && dict.word_rank(zh_pref).is_none()
            && !dict.has_prefix(zh_pref);
        if !has_dachen_non_alpha && !strong_three_alpha {
            continue;
        }
        let known_en = dict.word_rank(en_low).map_or(false, |r| r <= 8000)
            || is_user_word(en_low)
            || smart_context::is_tech_short_word(en_low);
        if known_en {
            return Some((zh_pref, en_tail));
        }
    }
    None
}

/// 拆解漏打一聲（空白鍵）的 2～3 音節連續注音（如 `rupwu0` -> `今天`、`05j;` -> `安裝`、`d9g`+`3` -> `開始`、`ej/yji`+`4` -> `工作`）
fn split_toneless_zhuyin_syllables(token: &str, for_tone_key: bool) -> Option<Vec<&str>> {
    if !token.is_ascii()
        || !(2..=9).contains(&token.len())
        || token.bytes().any(|b| b.is_ascii_uppercase())
        || !token.bytes().any(|b| b.is_ascii_lowercase())
        || is_literal_tech_token(token)
    {
        return None;
    }
    let low = token.to_ascii_lowercase();
    if is_toneless_complete_syllable_body(&low) {
        return None;
    }
    let dict = EnglishDict::global();
    if dict.word_rank(&low).is_some()
        || is_user_word(&low)
        || dict.has_prefix(&low)
        || (!for_tone_key
            && low.bytes().all(|b| b.is_ascii_lowercase())
            && !dict.suggest_typos(&low, 1).is_empty())
        || (current_config().enable_japanese && japanese::is_strong_japanese_romaji(&low, false))
    {
        return None;
    }
    if !for_tone_key && token.bytes().all(|b| b.is_ascii_lowercase()) && token.len() < 5 {
        return None;
    }

    let valid_piece = |piece: &str, is_last: bool| -> bool {
        if !is_toneless_complete_syllable_body(piece) {
            return false;
        }
        if piece.bytes().all(|b| b.is_ascii_digit()) {
            if piece.len() > 1 {
                return for_tone_key;
            }
            if piece == "5" {
                return for_tone_key && is_last;
            }
            return matches!(piece, "0" | "8" | "9");
        }
        true
    };

    let n = token.len();
    for l1 in [3usize, 2, 1] {
        if l1 >= n || n - l1 > 3 {
            continue;
        }
        let s1 = &token[..l1];
        let s2 = &token[l1..];
        if valid_piece(s1, false) && valid_piece(s2, true) {
            return Some(vec![s1, s2]);
        }
    }
    for l1 in [3usize, 2, 1] {
        if l1 >= n {
            continue;
        }
        let s1 = &token[..l1];
        if !valid_piece(s1, false) {
            continue;
        }
        for l2 in [3usize, 2, 1] {
            if l1 + l2 >= n || n - (l1 + l2) > 3 {
                continue;
            }
            let s2 = &token[l1..l1 + l2];
            let s3 = &token[l1 + l2..];
            if valid_piece(s2, false) && valid_piece(s3, true) {
                return Some(vec![s1, s2, s3]);
            }
        }
    }
    None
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
    bias: HashMap<String, (u32, u32, u32)>,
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
                        let jp = parts.next().and_then(|j| j.parse::<u32>().ok()).unwrap_or(0);
                        bias.insert(k.to_string(), (zh, en, jp));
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
        self.record_weight(raw, lang, 1);
    }

    fn record_weight(&mut self, raw: &str, lang: InputLang, weight: u32) {
        if raw.is_empty() || weight == 0 {
            return;
        }
        let entry = self.bias.entry(raw.to_ascii_lowercase()).or_insert((0, 0, 0));
        match lang {
            InputLang::Zhuyin => entry.0 = entry.0.saturating_add(weight),
            InputLang::English => entry.1 = entry.1.saturating_add(weight),
            InputLang::Japanese => entry.2 = entry.2.saturating_add(weight),
        }
        if let Some(path) = &self.prefs_path {
            if let Some(dir) = path.parent() { let _ = fs::create_dir_all(dir); }
            let mut out = String::new();
            for (k, (z, e, j)) in &self.bias {
                if *j > 0 {
                    out.push_str(&format!("{k}\t{z}\t{e}\t{j}\n"));
                } else {
                    out.push_str(&format!("{k}\t{z}\t{e}\n"));
                }
            }
            let _ = fs::write(path, out);
        }
    }

    fn classify(
        &self,
        raw: &str,
        is_commit: bool,
        cfg: CedryuRuntimeConfig,
        ctx: ContextHint,
    ) -> InputLang {
        if raw.is_empty() { return InputLang::Zhuyin; }
        if raw.chars().any(|c| c.is_ascii_uppercase()) {
            return InputLang::English;
        }
        if !cfg.auto_switch_english {
            return InputLang::Zhuyin;
        }
        if is_literal_tech_token(raw) || raw.chars().any(|c| "_@=+*&^%$#!~\\|\":?<>".contains(c)) {
            return InputLang::English;
        }
        let low = raw.to_ascii_lowercase();
        let threshold = cfg.feedback_threshold.max(1);
        if let Some(&(zh, en, jp)) = self.bias.get(&low) {
            if cfg.enable_japanese {
                if jp >= zh.saturating_add(threshold) && jp >= en.saturating_add(threshold) {
                    return InputLang::Japanese;
                }
                if en >= zh.saturating_add(threshold) && en >= jp.saturating_add(threshold) {
                    return InputLang::English;
                }
                if zh >= en.saturating_add(threshold) && zh >= jp.saturating_add(threshold) {
                    return InputLang::Zhuyin;
                }
            } else {
                if en >= zh.saturating_add(threshold) {
                    return InputLang::English;
                }
                if zh >= en.saturating_add(threshold) {
                    return InputLang::Zhuyin;
                }
            }
        }
        let has_en = EnglishDict::global().word_rank(&low).is_some()
            || is_user_word(&low)
            || style_engine::is_tech_acronym(&low);
        let in_ide_comment = ctx.app_profile == smart_context::AppProfile::Coding
            && style_engine::is_ide_comment_context(ctx.before_str());
        let after_sentence_end = style_engine::is_sentence_boundary(ctx.before_str());
        let effective_profile = if in_ide_comment {
            smart_context::AppProfile::General
        } else {
            ctx.app_profile
        };
        let effective_en_streak = if after_sentence_end || in_ide_comment {
            0
        } else {
            ctx.english_streak
        };
        let bigram = smart_context::evaluate_bigram(ctx.before_str(), &low, has_en, effective_profile);
        let in_jp_ctx = cfg.enable_japanese
            && (ctx.kana_tail || (!after_sentence_end && ctx.jp_streak > 0) || bigram.jp_boost >= 50);
        if cfg.enable_japanese
            && in_jp_ctx
            && ctx.english_streak == 0
            && bigram.en_boost < 60
            && !ctx.in_zhuyin_buffer
            && japanese::is_contextual_japanese_particle(&low)
        {
            return InputLang::Japanese;
        }
        if cfg.enable_japanese
            && japanese::is_strong_japanese_romaji(&low, has_en)
            && (!ctx.in_zhuyin_buffer || parse_bopomofo(&low).is_none())
        {
            return InputLang::Japanese;
        }
        if parse_bopomofo(&low).is_none() {
            return InputLang::English;
        }
        if is_commit {
            if !is_complete_syllable_body(&low) { return InputLang::English; }
            if low == "i" && (effective_en_streak > 0 || bigram.en_boost >= 60) && !ctx.in_zhuyin_buffer {
                return InputLang::English;
            }
            if low.len() == 2 {
                if ALWAYS_ENGLISH_2LETTER.contains(&low.as_str()) {
                    return InputLang::English;
                }
                if !ctx.in_zhuyin_buffer && !in_ide_comment && bigram.en_boost >= 40 {
                    return InputLang::English;
                }
                if CONTEXT_AMBIGUOUS_2LETTER.contains(&low.as_str()) {
                    if ctx.in_zhuyin_buffer || in_ide_comment {
                        return InputLang::Zhuyin;
                    }
                    if effective_en_streak > 0 {
                        return InputLang::English;
                    }
                    if effective_profile == smart_context::AppProfile::Chat && bigram.en_boost < 0 {
                        return InputLang::Zhuyin;
                    }
                    return if matches!(low.as_str(), "ai" | "up" | "ui") {
                        InputLang::English
                    } else {
                        InputLang::Zhuyin
                    };
                }
                return InputLang::Zhuyin;
            }
            if has_en {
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
    PredictedZhuyin(String),
    Japanese(String),
    Completion(String),
    TypoFix(String),
    Snippet(String),
    SmartHelper { value: String, tag: &'static str },
}

impl TokenCandidate {
    /// 以 `\t` 分隔主字與右側淡色提示標籤，由 C++ 轉成 Fcitx 5 原生 Comment 顯示
    fn display_label(&self) -> String {
        match self {
            Self::RawEnglish(s) => format!("{s}\t英文"),
            Self::RawZhuyin(s) => format!("{s}\t注音"),
            Self::PredictedZhuyin(s) => format!("{s}\t連打"),
            Self::Japanese(s) => format!("{s}\t日文"),
            Self::Completion(s) => format!("{s}\t補全"),
            Self::TypoFix(s) => format!("{s}\t糾錯"),
            Self::Snippet(s) => format!("{}\t快捷", s.replace('\n', "↵")),
            Self::SmartHelper { value, tag } => format!("{value}\t{tag}"),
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
    probe_chewing: ChewingBridge,
    app_profile: smart_context::AppProfile,
    surrounding_tail: String,
    retype: smart_context::RetypeTracker,
    style_profile: style_engine::UserStyleProfile,
    token: String,
    token_cands: Vec<TokenCandidate>,
    selecting_token_cands: bool,
    token_cursor: usize,
    chewing_cursor: usize,
    symbol_panel: Option<SymbolPanelState>,
    phrase_preds: Vec<String>,
    english_streak: u8,
    jp_streak: u8,
    last_committed_tail: Option<InputLang>,
    last_committed_text: String,
    last_raw: String,
    last_lang: Option<InputLang>,
}

impl CedryuSession {
    fn new() -> Self {
        let cfg = current_config();
        let _ = EnglishDict::global();
        let _ = snippets_lock();
        let _ = user_words_lock();
        let _ = user_phrases_lock();
        Self {
            clf: Classifier::new(),
            chewing: ChewingBridge::new(cfg.candidate_page_size),
            probe_chewing: ChewingBridge::new(5),
            app_profile: smart_context::AppProfile::General,
            surrounding_tail: String::new(),
            retype: smart_context::RetypeTracker::new(),
            style_profile: style_engine::UserStyleProfile::load(config_dir().map(|p| p.join("user_style.tsv"))),
            token: String::new(),
            token_cands: Vec::new(),
            selecting_token_cands: false,
            token_cursor: 0,
            chewing_cursor: 0,
            symbol_panel: None,
            phrase_preds: Vec::new(),
            english_streak: 0,
            jp_streak: 0,
            last_committed_tail: None,
            last_committed_text: String::new(),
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
        self.symbol_panel = None;
        self.phrase_preds.clear();
        self.english_streak = 0;
        self.jp_streak = 0;
        self.last_committed_tail = None;
        self.last_committed_text.clear();
        self.surrounding_tail.clear();
        self.retype = smart_context::RetypeTracker::new();
        self.chewing.clear();
        self.probe_chewing.clear();
    }

    fn set_app(&mut self, app: &str) {
        self.app_profile = smart_context::AppProfile::from_app_name(app);
    }

    fn lang_tag(lang: InputLang) -> u8 {
        match lang {
            InputLang::Zhuyin => 0,
            InputLang::English => 1,
            InputLang::Japanese => 2,
        }
    }

    fn note_commit_for_learning(&mut self, raw: &str, lang: InputLang, committed: &str) {
        if self.retype.check_and_consume_retype(raw, Self::lang_tag(lang)) {
            let boost = current_config().feedback_threshold.max(2);
            self.clf.record_weight(raw, lang, boost);
        }
        self.retype.record_commit(raw, Self::lang_tag(lang), committed);
    }

    fn preview_toneless_zhuyin_phrase(&mut self, syllables: &[&str]) -> Option<String> {
        if syllables.len() < 2 {
            return None;
        }
        self.probe_chewing.clear();
        let mut out = String::new();
        for syl in syllables {
            out.push_str(&self.probe_chewing.feed_syllable(&format!("{syl} ")));
        }
        out.push_str(&self.probe_chewing.commit_all());
        self.probe_chewing.clear();
        if out.chars().count() >= 2 && out.chars().all(is_cjk_char) {
            Some(out)
        } else {
            None
        }
    }

    fn context_hint(&self) -> ContextHint {
        let mut ctx = ContextHint {
            in_zhuyin_buffer: self.chewing.has_buffer(),
            english_streak: self.english_streak,
            jp_streak: self.jp_streak,
            kana_tail: self.last_committed_tail == Some(InputLang::Japanese),
            app_profile: self.app_profile,
            ..Default::default()
        };
        ctx.set_before(&self.surrounding_tail);
        ctx
    }

    fn update_tail_from_text(&mut self, committed: &str) {
        if let Some(last) = committed.chars().last() {
            if japanese::is_kana_char(last) {
                self.last_committed_tail = Some(InputLang::Japanese);
            } else if is_cjk_char(last) {
                self.last_committed_tail = Some(InputLang::Zhuyin);
            } else if last.is_ascii_alphanumeric() {
                self.last_committed_tail = Some(InputLang::English);
            } else {
                self.last_committed_tail = None;
            }
        }
    }

    fn mark_japanese_tail(&mut self, committed: &str) {
        if let Some(last) = committed.chars().last() {
            if japanese::is_kana_char(last) || is_cjk_char(last) {
                self.last_committed_tail = Some(InputLang::Japanese);
            }
        }
    }

    fn record_committed_text(&mut self, committed: &str) {
        if committed.is_empty() { return; }
        self.style_profile.observe_committed(committed);
        if style_engine::is_sentence_boundary(committed) {
            self.english_streak = 0;
            self.jp_streak = 0;
        }
        self.last_committed_text.push_str(committed);
        let cnt = self.last_committed_text.chars().count();
        if cnt > 16 {
            let cut = char_to_byte(&self.last_committed_text, cnt - 16);
            self.last_committed_text.drain(..cut);
        }
        self.surrounding_tail.push_str(committed);
        if let Some(pos) = self.surrounding_tail.rfind(['\n', '\r']) {
            self.surrounding_tail.drain(..=pos);
        }
        let scnt = self.surrounding_tail.chars().count();
        if scnt > 16 {
            let cut = char_to_byte(&self.surrounding_tail, scnt - 16);
            self.surrounding_tail.drain(..cut);
        }
    }

    fn set_surrounding(&mut self, before: &str) {
        if !self.token.is_empty() || self.chewing.has_buffer() { return; }
        if before.is_empty() {
            self.last_committed_tail = None;
            self.english_streak = 0; self.jp_streak = 0;
            self.last_committed_text.clear();
            self.surrounding_tail.clear();
            return;
        }
        let after_nl = before.rsplit(['\n', '\r']).next().unwrap_or(before);
        let cnt = after_nl.chars().count();
        let tail = if cnt > 16 { &after_nl[char_to_byte(after_nl, cnt - 16)..] } else { after_nl };
        self.surrounding_tail = tail.to_string();
        if !self.last_committed_text.is_empty() && before.ends_with(&self.last_committed_text) { return; }
        self.last_committed_text.clear();
        let Some(last) = tail.chars().last() else {
            self.last_committed_tail = None; self.english_streak = 0; self.jp_streak = 0; return;
        };
        if last == ' ' || last == '\t' {
            let tr = tail.trim_end_matches([' ', '\t']);
            if let Some(prev) = tr.chars().last() {
                if prev.is_ascii_alphanumeric() {
                    self.last_committed_tail = Some(InputLang::English);
                    self.english_streak = self.english_streak.max(1); self.jp_streak = 0; return;
                }
                if japanese::is_kana_char(prev) {
                    self.last_committed_tail = Some(InputLang::Japanese);
                    self.jp_streak = self.jp_streak.max(1); self.english_streak = 0; return;
                }
            }
            self.last_committed_tail = None; self.english_streak = 0; self.jp_streak = 0; return;
        }
        if japanese::is_kana_char(last) {
            self.last_committed_tail = Some(InputLang::Japanese);
            self.jp_streak = self.jp_streak.max(1); self.english_streak = 0;
        } else if is_cjk_char(last) {
            let cs: Vec<char> = tail.chars().collect();
            let win: String = cs[cs.len().saturating_sub(4)..cs.len() - 1].iter().collect();
            if japanese::has_kana(&win) {
                self.last_committed_tail = Some(InputLang::Japanese);
                self.jp_streak = self.jp_streak.max(1); self.english_streak = 0;
            } else {
                self.last_committed_tail = Some(InputLang::Zhuyin);
                self.english_streak = 0; self.jp_streak = 0;
            }
        } else if last.is_ascii_alphanumeric() {
            self.last_committed_tail = Some(InputLang::English);
            self.english_streak = self.english_streak.max(1); self.jp_streak = 0;
        } else {
            self.last_committed_tail = None; self.english_streak = 0; self.jp_streak = 0;
        }
    }

    fn join_zh_en(&self, cfg: CedryuRuntimeConfig, base: &mut String, en_word: &str) {
        if cfg.auto_space_zh_en && en_word.chars().next().map_or(false, |c| c.is_ascii_alphanumeric()) {
            let need_space = if let Some(last) = base.chars().last() {
                is_cjk_char(last)
            } else {
                self.last_committed_tail == Some(InputLang::Zhuyin)
            };
            if need_space {
                base.push(' ');
            }
        }
        base.push_str(en_word);
    }

    fn append_smart_helpers(&mut self) {
        if let Some(expr) = extract_calc_expr(&self.token) {
            if let Some(ans) = eval_calc(expr) {
                self.token_cands.push(TokenCandidate::SmartHelper {
                    value: ans.clone(),
                    tag: "計算",
                });
                self.token_cands.push(TokenCandidate::SmartHelper {
                    value: format!("{} = {}", expr.trim(), ans),
                    tag: "算式",
                });
            }
            return;
        }
        let low = self.token.to_ascii_lowercase();
        let Some(now) = current_local_now() else { return; };
        match low.as_str() {
            "today" | "date" => {
                self.token_cands.push(TokenCandidate::SmartHelper {
                    value: now.iso_date(),
                    tag: "日期",
                });
                self.token_cands.push(TokenCandidate::SmartHelper {
                    value: now.zh_date(),
                    tag: "日期",
                });
            }
            "time" => {
                self.token_cands.push(TokenCandidate::SmartHelper {
                    value: now.hm_time(),
                    tag: "時間",
                });
            }
            "now" => {
                self.token_cands.push(TokenCandidate::SmartHelper {
                    value: now.datetime(),
                    tag: "日期時間",
                });
            }
            _ => {}
        }
    }

    fn rebuild_token_candidates(&mut self, cfg: CedryuRuntimeConfig) -> (String, Vec<String>) {
        self.token_cands.clear();
        if self.token.is_empty() {
            return (String::new(), Vec::new());
        }
        let max_cands = cfg.candidate_page_size.clamp(5, 9) as usize;
        let ctx = self.context_hint();
        let lang = self.clf.classify(&self.token, false, cfg, ctx);
        let bpmf = keys_to_bopomofo(&self.token);

        let tok_view = match lang {
            InputLang::English => {
                let multi_zh = split_toneless_zhuyin_syllables(&self.token, false)
                    .map(|v| v.into_iter().map(str::to_string).collect::<Vec<_>>());
                if let Some(owned) = multi_zh {
                    let refs: Vec<&str> = owned.iter().map(String::as_str).collect();
                    if let Some(phrase) = self.preview_toneless_zhuyin_phrase(&refs) {
                        self.token_cands.push(TokenCandidate::PredictedZhuyin(phrase));
                    }
                }
                self.token_cands.push(TokenCandidate::RawEnglish(self.token.clone()));
                if cfg.smart_helpers {
                    self.append_smart_helpers();
                }
                if cfg.enable_autocomplete {
                    for (_, val) in find_snippets(&self.token, 2) {
                        self.token_cands.push(TokenCandidate::Snippet(val));
                    }
                    let remain = max_cands.saturating_sub(self.token_cands.len() + usize::from(bpmf.is_some()));
                    let comps = EnglishDict::global().complete(&self.token, remain);
                    let had_comps = !comps.is_empty();
                    for comp in comps {
                        let cased = apply_case(&self.token, &comp);
                        self.token_cands.push(TokenCandidate::Completion(cased));
                    }
                    if cfg.enable_typo_correction && !had_comps && !is_literal_tech_token(&self.token) {
                        let typo_budget = max_cands.saturating_sub(self.token_cands.len() + usize::from(bpmf.is_some())).min(3);
                        for fix in EnglishDict::global().suggest_typos(&self.token, typo_budget) {
                            let cased = apply_case(&self.token, &fix);
                            self.token_cands.push(TokenCandidate::TypoFix(cased));
                        }
                    }
                }
                if let Some(zh) = bpmf {
                    if self.token_cands.len() < max_cands {
                        self.token_cands.push(TokenCandidate::RawZhuyin(zh));
                    }
                }
                if cfg.enable_japanese
                    && !ctx.in_zhuyin_buffer
                    && self.token_cands.len() < max_cands
                    && self.token.chars().all(|c| c.is_ascii_alphabetic())
                    && japanese::is_contextual_japanese_particle(&self.token.to_ascii_lowercase())
                {
                    for jp in japanese::build_japanese_candidates(&self.token, 1) {
                        if self.token_cands.len() < max_cands {
                            self.token_cands.push(TokenCandidate::Japanese(jp));
                        }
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
                        let cased = apply_case(&self.token, &comp);
                        self.token_cands.push(TokenCandidate::Completion(cased));
                    }
                }
                if cfg.enable_japanese && !ctx.in_zhuyin_buffer && self.token.chars().all(|c| c.is_ascii_alphabetic()) {
                    for jp in japanese::build_japanese_candidates(&self.token, 2) {
                        if self.token_cands.len() < max_cands {
                            self.token_cands.push(TokenCandidate::Japanese(jp));
                        }
                    }
                }
                zh
            }
            InputLang::Japanese => {
                let jp_cands = japanese::build_japanese_candidates(&self.token, max_cands);
                let primary = jp_cands.first().cloned().unwrap_or_else(|| japanese::romaji_to_hiragana(&self.token));
                for jp in jp_cands {
                    self.token_cands.push(TokenCandidate::Japanese(jp));
                }
                if self.token_cands.len() < max_cands {
                    self.token_cands.push(TokenCandidate::RawEnglish(self.token.clone()));
                }
                primary
            }
        };

        self.token_cands.truncate(max_cands);
        let labels = self.token_cands.iter().map(TokenCandidate::display_label).collect();
        (tok_view, labels)
    }

    fn render(&mut self, commit_text: String) -> EngineOutput {
        self.update_tail_from_text(&commit_text);
        self.record_committed_text(&commit_text);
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

        if let Some(panel) = &self.symbol_panel {
            let preedit = panel.header_preedit();
            let cursor_pos = preedit.len() as i32;
            let candidates = panel.display_labels();
            let cand_cursor = panel.cursor.min(candidates.len().saturating_sub(1)) as i32;
            return EngineOutput {
                handled: true,
                cursor_pos,
                candidate_cursor: cand_cursor,
                commit_text,
                preedit_text: preedit,
                candidates,
            };
        }

        if self.token.is_empty() {
            self.token_cands.clear();
            self.selecting_token_cands = false;
            self.token_cursor = 0;
            self.phrase_preds.clear();
            let mut pred_labels = Vec::new();
            if cfg.enable_autocomplete && !buf.is_empty() {
                self.phrase_preds = predict_chinese_phrases(&buf, 3);
                for pred in &self.phrase_preds {
                    pred_labels.push(format!("{pred}\t預測"));
                }
            }
            return EngineOutput {
                handled: true,
                cursor_pos: cur_byte as i32,
                candidate_cursor: 0,
                commit_text,
                preedit_text: buf,
                candidates: pred_labels,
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


    #[cfg(test)]
    fn flush_all_for_test(&mut self, raw: &str) -> String {
        self.token = raw.to_string();
        self.flush_all("").commit_text
    }

    fn flush_all(&mut self, trailing: &str) -> EngineOutput {
        let cfg = current_config();
        let ctx = self.context_hint();
        self.selecting_token_cands = false;
        self.token_cursor = 0;
        self.chewing_cursor = 0;
        self.token_cands.clear();
        let mut commit = String::new();
        let mut skip_zh_learn = false;
        if !self.token.is_empty() {
            let raw = std::mem::take(&mut self.token);
            let zh_en_split = split_zhuyin_and_english(&raw)
                .map(|(z, e)| (z.to_string(), e.to_string()));
            let multi_zh = if zh_en_split.is_none() {
                split_toneless_zhuyin_syllables(&raw, false).and_then(|v| {
                    let owned: Vec<String> = v.into_iter().map(str::to_string).collect();
                    let refs: Vec<&str> = owned.iter().map(String::as_str).collect();
                    self.preview_toneless_zhuyin_phrase(&refs).map(|_| owned)
                })
            } else {
                None
            };

            if let Some((zh_part, en_part)) = zh_en_split {
                self.jp_streak = 0;
                learn_user_english_word(&en_part);
                self.english_streak = if trailing == " " { 1 } else { 0 };
                if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                    commit.push(' ');
                }
                commit.push_str(&self.chewing.feed_syllable(&format!("{zh_part} ")));
                let zh_committed = self.chewing.commit_all();
                learn_user_chinese_phrase(&zh_committed);
                commit.push_str(&zh_committed);
                self.join_zh_en(cfg, &mut commit, &en_part);
                commit.push_str(trailing);
                skip_zh_learn = true;
                self.last_raw = en_part;
                self.last_lang = Some(InputLang::English);
            } else if let Some(syls) = multi_zh {
                self.english_streak = 0;
                self.jp_streak = 0;
                if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                    commit.push(' ');
                }
                for s in &syls {
                    commit.push_str(&self.chewing.feed_syllable(&format!("{s} ")));
                }
                commit.push_str(&self.chewing.commit_all());
                if trailing != " " { commit.push_str(trailing); }
                self.last_raw = raw.clone();
                self.last_lang = Some(InputLang::Zhuyin);
                self.note_commit_for_learning(&raw, InputLang::Zhuyin, &commit);
            } else {
                let lang = self.clf.classify(&raw, true, cfg, ctx);
                self.last_raw = raw.clone();
                self.last_lang = Some(lang);
                match lang {
                    InputLang::Zhuyin => {
                        self.english_streak = 0;
                        self.jp_streak = 0;
                        if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) {
                            commit.push(' ');
                        }
                        let src = if trailing == " " { format!("{raw} ") } else { raw.clone() };
                        commit.push_str(&self.chewing.feed_syllable(&src));
                        commit.push_str(&self.chewing.commit_all());
                        if trailing != " " { commit.push_str(trailing); }
                        self.note_commit_for_learning(&raw, InputLang::Zhuyin, &commit);
                    }
                    InputLang::Japanese => {
                        skip_zh_learn = true;
                        self.english_streak = 0;
                        self.jp_streak = self.jp_streak.saturating_add(1).min(8);
                        commit.push_str(&self.chewing.commit_all());
                        let jp = japanese::build_japanese_candidates(&raw, 1)
                            .into_iter()
                            .next()
                            .unwrap_or_else(|| japanese::romaji_to_hiragana(&raw));
                        commit.push_str(&jp);
                        if trailing != " " { commit.push_str(trailing); }
                        self.note_commit_for_learning(&raw, InputLang::Japanese, &jp);
                    }
                    InputLang::English => {
                        self.jp_streak = 0;
                        learn_user_english_word(&raw);
                        if trailing == " " {
                            self.english_streak = self.english_streak.saturating_add(1).min(8);
                        } else {
                            self.english_streak = 0;
                        }
                        commit.push_str(&self.chewing.commit_all());
                        self.join_zh_en(cfg, &mut commit, &raw);
                        commit.push_str(trailing);
                        self.note_commit_for_learning(&raw, InputLang::English, &raw);
                    }
                }
            }
        } else {
            self.english_streak = 0;
            self.jp_streak = 0;
            if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) {
                commit.push(' ');
            }
            commit.push_str(&self.chewing.commit_all());
            commit.push_str(trailing);
        }
        if !skip_zh_learn { learn_user_chinese_phrase(&commit); }
        self.phrase_preds.clear();
        self.update_tail_from_text(&commit);
        if skip_zh_learn { self.mark_japanese_tail(&commit); }
        self.record_committed_text(&commit);
        EngineOutput { handled: true, commit_text: commit, ..Default::default() }
    }

    fn select_candidate(&mut self, local_idx: usize) -> EngineOutput {
        let cfg = current_config();
        if let Some(panel) = self.symbol_panel.take() {
            if let Some(item) = panel.items.get(local_idx) {
                if item.tag == "提示" {
                    return self.render(String::new());
                }
                if item.value.starts_with("\x01@") {
                    return self.render(item.value.clone());
                }
                let out_text = if item.value == GEN_UUID_SENTINEL {
                    generate_uuid_v4()
                } else if item.value == GEN_PASS_SENTINEL {
                    generate_password(16)
                } else {
                    item.value.clone()
                };
                self.english_streak = 0;
                self.jp_streak = 0;
                self.update_tail_from_text(&out_text);
                self.record_committed_text(&out_text);
                if self.token.is_empty() && !self.chewing.has_buffer() {
                    return EngineOutput {
                        handled: true,
                        commit_text: out_text,
                        ..Default::default()
                    };
                }
                let mut out = self.flush_all("");
                out.handled = true;
                out.commit_text.push_str(&out_text);
                return out;
            }
            return self.render(String::new());
        }
        if self.token.is_empty() && !self.chewing.is_selecting() && !self.phrase_preds.is_empty() {
            if let Some(pred) = self.phrase_preds.get(local_idx).cloned() {
                self.phrase_preds.clear();
                self.chewing.clear();
                self.english_streak = 0;
                self.jp_streak = 0;
                learn_user_chinese_phrase(&pred);
                self.update_tail_from_text(&pred);
                self.record_committed_text(&pred);
                return EngineOutput { handled: true, commit_text: pred, ..Default::default() };
            }
        }
        if self.chewing.is_selecting() {
            self.chewing.choose_in_page(local_idx);
            self.chewing_cursor = 0;
            self.english_streak = 0;
            self.jp_streak = 0;
            let commit = self.chewing.drain_commit();
            return self.render(commit);
        }
        if let Some(cand) = self.token_cands.get(local_idx).cloned() {
            let raw = std::mem::take(&mut self.token);
            self.token_cands.clear();
            self.selecting_token_cands = false;
            self.token_cursor = 0;
            return match cand {
                TokenCandidate::RawZhuyin(zh_view) => {
                    if local_idx > 0 { self.clf.record(&raw, InputLang::Zhuyin); }
                    self.english_streak = 0;
                    self.jp_streak = 0;
                    self.last_raw = raw.clone();
                    self.last_lang = Some(InputLang::Zhuyin);
                    let mut c = String::new();
                    if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                        c.push(' ');
                    }
                    c.push_str(&self.chewing.feed_syllable(&format!("{raw} ")));
                    self.note_commit_for_learning(&raw, InputLang::Zhuyin, &zh_view);
                    self.render(c)
                }
                TokenCandidate::PredictedZhuyin(phrase) => {
                    self.english_streak = 0;
                    self.jp_streak = 0;
                    self.last_raw = raw.clone();
                    self.last_lang = Some(InputLang::Zhuyin);
                    let mut c = String::new();
                    if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                        c.push(' ');
                    }
                    if let Some(syls) = split_toneless_zhuyin_syllables(&raw, false) {
                        for s in syls {
                            c.push_str(&self.chewing.feed_syllable(&format!("{s} ")));
                        }
                        self.note_commit_for_learning(&raw, InputLang::Zhuyin, &phrase);
                        self.render(c)
                    } else {
                        c.push_str(&self.chewing.commit_all());
                        c.push_str(&phrase);
                        learn_user_chinese_phrase(&phrase);
                        self.update_tail_from_text(&c);
                        self.record_committed_text(&c);
                        self.note_commit_for_learning(&raw, InputLang::Zhuyin, &phrase);
                        EngineOutput { handled: true, commit_text: c, ..Default::default() }
                    }
                }
                TokenCandidate::RawEnglish(w) => {
                    if local_idx > 0 { self.clf.record(&raw, InputLang::English); }
                    learn_user_english_word(&w);
                    self.english_streak = self.english_streak.saturating_add(1).min(8);
                    self.jp_streak = 0;
                    self.last_raw = raw.clone();
                    self.last_lang = Some(InputLang::English);
                    let mut c = self.chewing.commit_all();
                    self.join_zh_en(cfg, &mut c, &w);
                    self.update_tail_from_text(&c);
                    self.record_committed_text(&c);
                    self.note_commit_for_learning(&raw, InputLang::English, &w);
                    EngineOutput { handled: true, commit_text: c, ..Default::default() }
                }
                TokenCandidate::Completion(w) | TokenCandidate::TypoFix(w) => {
                    self.english_streak = self.english_streak.saturating_add(1).min(8);
                    self.jp_streak = 0;
                    self.last_raw = w.clone();
                    self.last_lang = Some(InputLang::English);
                    let mut c = self.chewing.commit_all();
                    self.join_zh_en(cfg, &mut c, &w);
                    c.push(' ');
                    self.update_tail_from_text(&c);
                    self.record_committed_text(&c);
                    self.note_commit_for_learning(&raw, InputLang::English, &w);
                    EngineOutput { handled: true, commit_text: c, ..Default::default() }
                }
                TokenCandidate::Japanese(jp) => {
                    if local_idx > 0 { self.clf.record(&raw, InputLang::Japanese); }
                    self.english_streak = 0;
                    self.jp_streak = self.jp_streak.saturating_add(1).min(8);
                    self.last_raw = raw.clone();
                    self.last_lang = Some(InputLang::Japanese);
                    let mut c = self.chewing.commit_all();
                    c.push_str(&jp);
                    self.update_tail_from_text(&c);
                    self.mark_japanese_tail(&c);
                    self.record_committed_text(&c);
                    self.note_commit_for_learning(&raw, InputLang::Japanese, &jp);
                    EngineOutput { handled: true, commit_text: c, ..Default::default() }
                }
                TokenCandidate::Snippet(text) | TokenCandidate::SmartHelper { value: text, .. } => {
                    self.english_streak = 0;
                    self.jp_streak = 0;
                    let mut c = self.chewing.commit_all();
                    c.push_str(&text);
                    self.update_tail_from_text(&c);
                    self.record_committed_text(&c);
                    EngineOutput { handled: true, commit_text: c, ..Default::default() }
                }
            };
        }
        EngineOutput::default()
    }

    fn move_chewing_cursor(&mut self, forward: bool) {
        let (_, total_pages, page_len) = self.chewing.page_info();
        let (next, wrapped) = step_cursor(self.chewing_cursor, page_len, forward);
        if wrapped && total_pages > 1 {
            if forward {
                self.chewing.page_next();
                self.chewing_cursor = 0;
            } else {
                self.chewing.page_prev();
                let (_, _, new_len) = self.chewing.page_info();
                self.chewing_cursor = new_len.saturating_sub(1);
            }
        } else {
            self.chewing_cursor = next;
        }
    }

    fn toggle_assistant_panel(&mut self) -> EngineOutput {
        if self.symbol_panel.is_some() {
            self.symbol_panel = None;
        } else {
            self.symbol_panel = Some(SymbolPanelState::open_tab(AssistantTab::Quick));
        }
        self.render(String::new())
    }

    fn switch_assistant_tab(&mut self, tab_idx: u32) -> EngineOutput {
        let next = match tab_idx {
            0 => AssistantTab::Quick,
            1 => AssistantTab::Tools,
            2 => AssistantTab::Polish,
            3 => AssistantTab::Snippets,
            _ => match self.symbol_panel.as_ref().map(|p| p.tab) {
                Some(AssistantTab::Symbols(i)) => AssistantTab::Symbols((i + 1) % SYMBOL_CATEGORIES.len()),
                _ => AssistantTab::Symbols(0),
            },
        };
        self.symbol_panel = Some(SymbolPanelState::open_tab(next));
        self.render(String::new())
    }

    fn process(&mut self, kind: u32, cp: u32, ctrl: bool) -> EngineOutput {
        let cfg = current_config();
        self.chewing.sync_page_size(cfg.candidate_page_size);

        if kind == 12 {
            return self.toggle_assistant_panel();
        }
        if (13..=17).contains(&kind) {
            return self.switch_assistant_tab(kind - 13);
        }

        if ctrl {
            if cfg.enable_quick_punctuation && kind == 0 {
                if let Some(p) = char::from_u32(cp).and_then(quick_punctuation) {
                    self.english_streak = 0;
                    let mut out = if self.token.is_empty() && !self.chewing.has_buffer() {
                        EngineOutput { handled: true, ..Default::default() }
                    } else {
                        self.flush_all("")
                    };
                    out.commit_text.push_str(p);
                    self.last_committed_tail = None;
                    return out;
                }
            }
            return EngineOutput::default();
        }

        // 重音鍵（`）符號表／快捷文字本／🤖 小助理氣泡開啟中
        if self.symbol_panel.is_some() {
            match kind {
                0 => {
                    if let Some(ch) = char::from_u32(cp) {
                        if ch == '`' {
                            self.symbol_panel = None;
                            return EngineOutput { handled: true, commit_text: "`".to_string(), ..Default::default() };
                        }
                        if ('1'..='9').contains(&ch) {
                            let idx = (ch as u8 - b'1') as usize;
                            let len = self.symbol_panel.as_ref().map_or(0, |p| p.items.len());
                            if idx < len {
                                return self.select_candidate(idx);
                            }
                        }
                    }
                    return self.render(String::new());
                }
                3 => { // Tab 切換分頁／符號子類
                    if let Some(panel) = &self.symbol_panel {
                        let next_tab = panel.next_on_tab();
                        self.symbol_panel = Some(SymbolPanelState::open_tab(next_tab));
                    }
                    return self.render(String::new());
                }
                4 => { // Space 快切（符號→快捷詞；其他分頁依序切換）
                    if let Some(panel) = &self.symbol_panel {
                        let next_tab = panel.next_on_space();
                        self.symbol_panel = Some(SymbolPanelState::open_tab(next_tab));
                    }
                    return self.render(String::new());
                }
                6 | 8 => {
                    if let Some(panel) = &mut self.symbol_panel {
                        panel.cursor = step_cursor(panel.cursor, panel.items.len(), false).0;
                    }
                    return self.render(String::new());
                }
                7 | 9 => {
                    if let Some(panel) = &mut self.symbol_panel {
                        panel.cursor = step_cursor(panel.cursor, panel.items.len(), true).0;
                    }
                    return self.render(String::new());
                }
                2 => {
                    let cur = self.symbol_panel.as_ref().map_or(0, |p| p.cursor);
                    return self.select_candidate(cur);
                }
                1 | 5 => {
                    self.symbol_panel = None;
                    return self.render(String::new());
                }
                _ => return self.render(String::new()),
            }
        }

        // 中文選字窗開啟中：依直式／橫式自動對應「逐項移動」與「整頁翻頁」
        if self.chewing.is_selecting() {
            let (_, total_pages, _) = self.chewing.page_info();
            match kind {
                0 => {
                    if let Some(ch @ '1'..='9') = char::from_u32(cp) {
                        return self.select_candidate((ch as u8 - b'1') as usize);
                    }
                    return self.render(String::new());
                }
                8 => { // Up
                    if !cfg.vertical_candidate_list && total_pages > 1 {
                        self.chewing.page_prev();
                        self.chewing_cursor = 0;
                    } else {
                        self.move_chewing_cursor(false);
                    }
                }
                9 => { // Down
                    if !cfg.vertical_candidate_list && total_pages > 1 {
                        self.chewing.page_next();
                        self.chewing_cursor = 0;
                    } else {
                        self.move_chewing_cursor(true);
                    }
                }
                6 => { // Left
                    if cfg.vertical_candidate_list && total_pages > 1 {
                        self.chewing.page_prev();
                        self.chewing_cursor = 0;
                    } else {
                        self.move_chewing_cursor(false);
                    }
                }
                7 => { // Right
                    if cfg.vertical_candidate_list && total_pages > 1 {
                        self.chewing.page_next();
                        self.chewing_cursor = 0;
                    } else {
                        self.move_chewing_cursor(true);
                    }
                }
                10 => {
                    self.chewing.page_prev();
                    self.chewing_cursor = 0;
                }
                11 => {
                    self.chewing.page_next();
                    self.chewing_cursor = 0;
                }
                3 => {
                    unsafe { chewing_handle_Down(self.chewing.ctx); }
                    self.chewing_cursor = 0;
                }
                2 | 4 => {
                    return self.select_candidate(self.chewing_cursor);
                }
                1 | 5 => {
                    unsafe { chewing_handle_Esc(self.chewing.ctx); }
                    self.chewing_cursor = 0;
                }
                _ => {}
            }
            return self.render(String::new());
        }

        // 英文補全／拼字糾錯／快捷詞／小幫手選單開啟中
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
                6 | 8 => {
                    self.token_cursor = step_cursor(self.token_cursor, len, false).0;
                    return self.render(String::new());
                }
                7 | 9 => {
                    self.token_cursor = step_cursor(self.token_cursor, len, true).0;
                    return self.render(String::new());
                }
                2 | 3 | 4 => {
                    let target = self.token_cursor.min(len - 1);
                    return self.select_candidate(target);
                }
                5 => {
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

        let ctx = self.context_hint();

        match kind {
            1 => { // BackSpace
                if !self.token.is_empty() {
                    self.token.pop();
                    return self.render(String::new());
                }
                if self.chewing.has_buffer() {
                    self.retype.on_passthrough_backspace();
                    unsafe { chewing_handle_Backspace(self.chewing.ctx); }
                    return self.render(String::new());
                }
                self.retype.on_passthrough_backspace();
                self.english_streak = 0;
                self.last_committed_tail = None;
                if !self.surrounding_tail.is_empty() {
                    self.surrounding_tail.pop();
                }
                EngineOutput::default()
            }
            2 => { // Enter
                if self.token.is_empty() && !self.chewing.has_buffer() {
                    self.english_streak = 0;
                    self.last_committed_tail = None;
                    EngineOutput::default()
                } else {
                    self.flush_all("")
                }
            }
            3 => { // Tab：快捷詞 → 小幫手／補全／糾錯 → 歧義翻轉學習
                if !self.token.is_empty() {
                    if cfg.enable_autocomplete {
                        if let Some((_, val)) = find_snippets(&self.token, 1)
                            .into_iter()
                            .find(|(k, _)| k == &self.token.to_ascii_lowercase())
                        {
                            self.token.clear();
                            self.token_cands.clear();
                            self.english_streak = 0;
                            let mut c = self.chewing.commit_all();
                            c.push_str(&val);
                            self.update_tail_from_text(&c);
                            return EngineOutput { handled: true, commit_text: c, ..Default::default() };
                        }
                    }
                    if parse_bopomofo(&self.token).is_none() {
                        if let Some(idx) = self.token_cands.iter().position(|c| {
                            matches!(
                                c,
                                TokenCandidate::PredictedZhuyin(_)
                                    | TokenCandidate::SmartHelper { .. }
                                    | TokenCandidate::Snippet(_)
                                    | TokenCandidate::Completion(_)
                                    | TokenCandidate::TypoFix(_)
                            )
                        }) {
                            return self.select_candidate(idx);
                        }
                    }
                    let cur = self.clf.classify(&self.token, true, cfg, ctx);
                    let low_tok = self.token.to_ascii_lowercase();
                    let flipped = if cur == InputLang::English {
                        if parse_bopomofo(&self.token).is_some() {
                            InputLang::Zhuyin
                        } else if cfg.enable_japanese
                            && (japanese::is_strong_japanese_romaji(&low_tok, false)
                                || japanese::is_contextual_japanese_particle(&low_tok))
                        {
                            InputLang::Japanese
                        } else {
                            InputLang::English
                        }
                    } else {
                        InputLang::English
                    };
                    let raw = std::mem::take(&mut self.token);
                    self.token_cands.clear();
                    if flipped != cur {
                        self.clf.record(&raw, flipped);
                    }
                    self.last_raw = raw.clone();
                    self.last_lang = Some(flipped);
                    return match flipped {
                        InputLang::English => {
                            self.jp_streak = 0;
                            learn_user_english_word(&raw);
                            self.english_streak = self.english_streak.saturating_add(1).min(8);
                            let mut c = self.chewing.commit_all();
                            self.join_zh_en(cfg, &mut c, &raw);
                            self.update_tail_from_text(&c);
                            self.record_committed_text(&c);
                            self.note_commit_for_learning(&raw, InputLang::English, &raw);
                            EngineOutput { handled: true, commit_text: c, ..Default::default() }
                        }
                        InputLang::Zhuyin => {
                            self.english_streak = 0;
                            self.jp_streak = 0;
                            let mut c = String::new();
                            if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                                c.push(' ');
                            }
                            c.push_str(&self.chewing.feed_syllable(&format!("{raw} ")));
                            let snap = self.chewing.buffer_text();
                            self.note_commit_for_learning(&raw, InputLang::Zhuyin, if snap.is_empty() { &raw } else { &snap });
                            self.render(c)
                        }
                        InputLang::Japanese => {
                            self.english_streak = 0;
                            self.jp_streak = self.jp_streak.saturating_add(1).min(8);
                            let mut c = self.chewing.commit_all();
                            let jp = japanese::build_japanese_candidates(&raw, 1)
                                .into_iter()
                                .next()
                                .unwrap_or_else(|| japanese::romaji_to_hiragana(&raw));
                            c.push_str(&jp);
                            self.update_tail_from_text(&c);
                            self.mark_japanese_tail(&c);
                            self.record_committed_text(&c);
                            self.note_commit_for_learning(&raw, InputLang::Japanese, &jp);
                            EngineOutput { handled: true, commit_text: c, ..Default::default() }
                        }
                    };
                }
                if self.chewing.has_buffer() {
                    if !self.phrase_preds.is_empty() {
                        return self.select_candidate(0);
                    }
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
                    let lang = self.clf.classify(&self.token, true, cfg, ctx);
                    if lang == InputLang::Japanese {
                        return self.flush_all(" ");
                    }
                    if lang == InputLang::Zhuyin && is_toneless_complete_syllable_body(&self.token) {
                        let raw = std::mem::take(&mut self.token);
                        self.english_streak = 0;
                        self.jp_streak = 0;
                        self.last_raw = raw.clone();
                        self.last_lang = Some(InputLang::Zhuyin);
                        let mut c = String::new();
                        if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                            c.push(' ');
                        }
                        c.push_str(&self.chewing.feed_syllable(&format!("{raw} ")));
                        let snap = self.chewing.buffer_text();
                        self.note_commit_for_learning(&raw, InputLang::Zhuyin, if snap.is_empty() { &raw } else { &snap });
                        return self.render(c);
                    }
                    if let Some((zh_pref, en_tail)) = split_zhuyin_and_english(&self.token) {
                        let zh_part = zh_pref.to_string();
                        let en_part = en_tail.to_string();
                        self.token.clear();
                        self.token_cands.clear();
                        self.selecting_token_cands = false;
                        self.token_cursor = 0;
                        self.jp_streak = 0;
                        self.english_streak = 1;
                        learn_user_english_word(&en_part);
                        let mut committed = String::new();
                        if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                            committed.push(' ');
                        }
                        committed.push_str(&self.chewing.feed_syllable(&format!("{zh_part} ")));
                        let zh_committed = self.chewing.commit_all();
                        learn_user_chinese_phrase(&zh_committed);
                        committed.push_str(&zh_committed);
                        self.join_zh_en(cfg, &mut committed, &en_part);
                        committed.push(' ');
                        self.last_raw = en_part;
                        self.last_lang = Some(InputLang::English);
                        return self.render(committed);
                    }
                    if let Some((en_prefix, zh_tail)) = split_english_and_zhuyin(&self.token, false) {
                        let en_part = en_prefix.to_string();
                        let raw_zh = zh_tail.to_string();
                        self.token.clear();
                        self.token_cands.clear();
                        self.selecting_token_cands = false;
                        self.token_cursor = 0;
                        self.english_streak = 0;
                        self.jp_streak = 0;
                        learn_user_english_word(&en_part);

                        let mut committed = self.chewing.commit_all();
                        self.join_zh_en(cfg, &mut committed, &en_part);
                        if cfg.auto_space_zh_en {
                            committed.push(' ');
                        }
                        self.last_raw = raw_zh.clone();
                        self.last_lang = Some(InputLang::Zhuyin);
                        committed.push_str(&self.chewing.feed_syllable(&format!("{raw_zh} ")));
                        return self.render(committed);
                    }
                    let multi_zh_space = split_toneless_zhuyin_syllables(&self.token, false)
                        .map(|v| v.into_iter().map(str::to_string).collect::<Vec<_>>());
                    if let Some(owned) = multi_zh_space {
                        let refs: Vec<&str> = owned.iter().map(String::as_str).collect();
                        if let Some(phrase) = self.preview_toneless_zhuyin_phrase(&refs) {
                            let raw_all = std::mem::take(&mut self.token);
                            self.token_cands.clear();
                            self.selecting_token_cands = false;
                            self.token_cursor = 0;
                            self.english_streak = 0;
                            self.jp_streak = 0;
                            self.last_raw = raw_all.clone();
                            self.last_lang = Some(InputLang::Zhuyin);
                            let mut c = String::new();
                            if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                                c.push(' ');
                            }
                            for s_part in &owned {
                                c.push_str(&self.chewing.feed_syllable(&format!("{s_part} ")));
                            }
                            self.note_commit_for_learning(&raw_all, InputLang::Zhuyin, &phrase);
                            return self.render(c);
                        }
                    }
                    let low = self.token.to_ascii_lowercase();
                    if !is_literal_tech_token(&self.token)
                        && !self.token.bytes().any(|b| b.is_ascii_uppercase())
                        && EnglishDict::global().word_rank(&low).is_none()
                        && !is_user_word(&low)
                        && !EnglishDict::global().has_prefix(&low)
                    {
                        if let Some(reordered) = reorder_bopomofo(&self.token) {
                            self.token.clear();
                            self.token_cands.clear();
                            self.english_streak = 0;
                            self.jp_streak = 0;
                            self.last_raw = reordered.clone();
                            self.last_lang = Some(InputLang::Zhuyin);
                            let mut c = String::new();
                            if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                                c.push(' ');
                            }
                            c.push_str(&self.chewing.feed_syllable(&format!("{reordered} ")));
                            return self.render(c);
                        }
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
            6 => { // Left
                if self.token.is_empty() && self.chewing.has_buffer() {
                    unsafe { chewing_handle_Left(self.chewing.ctx); }
                    return self.render(String::new());
                }
                EngineOutput::default()
            }
            7 => { // Right
                if self.token.is_empty() && self.chewing.has_buffer() {
                    unsafe { chewing_handle_Right(self.chewing.ctx); }
                    return self.render(String::new());
                }
                EngineOutput::default()
            }
            9 => { // Down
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

                // 空狀態按重音鍵（`）開啟直式分類符號表（再按 Space 切快捷文字本，連按兩次輸出 `）
                if ch == '`' && self.token.is_empty() && !self.chewing.has_buffer() {
                    self.symbol_panel = Some(SymbolPanelState::open_category(0));
                    return self.render(String::new());
                }

                // 中文語境下直接輸出自然全形標點（? ! : [ ] { } ( )），免按 Ctrl
                if cfg.smart_punctuation
                    && self.token.is_empty()
                    && (self.chewing.has_buffer()
                        || (self.last_committed_tail == Some(InputLang::Zhuyin) && self.english_streak == 0))
                {
                    if let Some(zh_p) = smart_zh_punctuation(ch) {
                        self.english_streak = 0;
                        let mut commit = self.chewing.commit_all();
                        commit.push_str(zh_p);
                        self.last_committed_tail = Some(InputLang::Zhuyin);
                        return EngineOutput { handled: true, commit_text: commit, ..Default::default() };
                    }
                }

                // 自然計算機攔截：偵測到正在打算式時，把數字／運算子／結尾 '=' 留在算式裡即時預覽
                if cfg.smart_helpers && should_continue_calc(&self.token, ch) {
                    let finalize_with_eq = ch == '=' && eval_calc(&self.token).is_some();
                    self.token.push(ch);
                    self.selecting_token_cands = finalize_with_eq;
                    self.token_cursor = 0;
                    return self.render(String::new());
                }

                if matches!(ch, '3' | '4' | '6' | '7') && !self.token.is_empty() {
                    if self.clf.classify(&self.token, false, cfg, ctx) == InputLang::Zhuyin
                        && is_toneless_complete_syllable_body(&self.token)
                    {
                        let mut syl = std::mem::take(&mut self.token);
                        syl.push(ch);
                        self.english_streak = 0;
                        self.last_raw = syl.clone();
                        self.last_lang = Some(InputLang::Zhuyin);
                        let mut c = String::new();
                        if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                            c.push(' ');
                        }
                        c.push_str(&self.chewing.feed_syllable(&syl));
                        return self.render(c);
                    }
                    if let Some((en_prefix, zh_tail)) = split_english_and_zhuyin(&self.token, true) {
                        let en_part = en_prefix.to_string();
                        let mut syl = zh_tail.to_string();
                        syl.push(ch);
                        self.token.clear();
                        self.token_cands.clear();
                        self.selecting_token_cands = false;
                        self.token_cursor = 0;
                        self.english_streak = 0;
                        learn_user_english_word(&en_part);

                        let mut committed = self.chewing.commit_all();
                        self.join_zh_en(cfg, &mut committed, &en_part);
                        if cfg.auto_space_zh_en {
                            committed.push(' ');
                        }
                        self.last_raw = syl.clone();
                        self.last_lang = Some(InputLang::Zhuyin);
                        committed.push_str(&self.chewing.feed_syllable(&syl));
                        return self.render(committed);
                    }
                    let multi_zh_tone = split_toneless_zhuyin_syllables(&self.token, true)
                        .map(|v| v.into_iter().map(str::to_string).collect::<Vec<_>>());
                    if let Some(owned) = multi_zh_tone {
                        self.token.clear();
                        self.token_cands.clear();
                        self.selecting_token_cands = false;
                        self.token_cursor = 0;
                        self.english_streak = 0;
                        self.jp_streak = 0;
                        let mut c = String::new();
                        if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                            c.push(' ');
                        }
                        let last_idx = owned.len() - 1;
                        for (i, part) in owned.iter().enumerate() {
                            if i == last_idx {
                                let mut toned = part.clone();
                                toned.push(ch);
                                self.last_raw = toned.clone();
                                c.push_str(&self.chewing.feed_syllable(&toned));
                            } else {
                                c.push_str(&self.chewing.feed_syllable(&format!("{part} ")));
                            }
                        }
                        self.last_lang = Some(InputLang::Zhuyin);
                        return self.render(c);
                    }
                    let low = self.token.to_ascii_lowercase();
                    if !is_literal_tech_token(&self.token)
                        && !self.token.bytes().any(|b| b.is_ascii_uppercase())
                        && EnglishDict::global().word_rank(&low).is_none()
                        && !is_user_word(&low)
                    {
                        if let Some(repaired) = repair_zhuyin_keys(&self.token) {
                            let mut syl = repaired;
                            syl.push(ch);
                            self.token.clear();
                            self.token_cands.clear();
                            self.selecting_token_cands = false;
                            self.token_cursor = 0;
                            self.english_streak = 0;
                            self.last_raw = syl.clone();
                            self.last_lang = Some(InputLang::Zhuyin);
                            let mut c = String::new();
                            if cfg.auto_space_zh_en && self.last_committed_tail == Some(InputLang::English) && !self.chewing.has_buffer() {
                                c.push(' ');
                            }
                            c.push_str(&self.chewing.feed_syllable(&syl));
                            return self.render(c);
                        }
                    }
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
    if let Ok(mut guard) = user_words_lock().write() {
        *guard = load_user_words_from_disk();
    }
    if let Ok(mut guard) = user_phrases_lock().write() {
        *guard = load_user_phrases_from_disk();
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
pub extern "C" fn cedryu_session_set_surrounding(s: *mut CedryuSession, before_utf8: *const c_char) {
    let Some(s) = (unsafe { s.as_mut() }) else { return; };
    if before_utf8.is_null() { return; }
    let Ok(text) = (unsafe { CStr::from_ptr(before_utf8) }).to_str() else { return; };
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| { s.set_surrounding(text); }));
}

#[no_mangle]
pub extern "C" fn cedryu_session_set_app(s: *mut CedryuSession, app_utf8: *const c_char) {
    let Some(s) = (unsafe { s.as_mut() }) else { return; };
    if app_utf8.is_null() { return; }
    let Ok(app) = (unsafe { CStr::from_ptr(app_utf8) }).to_str() else { return; };
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| { s.set_app(app); }));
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
    fn test_english_10k_dict_autocomplete_and_typos() {
        let dict = EnglishDict::global();
        assert!(dict.sorted.len() >= 9000);
        assert!(dict.complete("pyth", 5).iter().any(|w| w == "python"));
        assert_eq!(dict.suggest_typos("pyhton", 3).first().map(String::as_str), Some("python"));
        assert_eq!(dict.suggest_typos("teh", 3).first().map(String::as_str), Some("the"));
        assert_eq!(dict.suggest_typos("githbu", 3).first().map(String::as_str), Some("github"));
        assert_eq!(dict.suggest_typos("lnux", 3).first().map(String::as_str), Some("linux"));
    }

    #[test]
    fn test_case_preservation_and_calc() {
        assert_eq!(apply_case("pyth", "python"), "python");
        assert_eq!(apply_case("Pyth", "python"), "Python");
        assert_eq!(apply_case("PYTH", "python"), "PYTHON");
        assert_eq!(eval_calc("128*4").as_deref(), Some("512"));
        assert_eq!(eval_calc("(50+30)/2").as_deref(), Some("40"));
        assert_eq!(eval_calc("10/4").as_deref(), Some("2.5"));
        assert_eq!(eval_calc("1/0"), None);
        assert_eq!(eval_calc("123"), None);
        assert_eq!(extract_calc_expr("128*4"), Some("128*4"));
        assert_eq!(extract_calc_expr("128*4="), Some("128*4"));
        assert_eq!(extract_calc_expr("=128*4"), Some("128*4"));
        assert_eq!(extract_calc_expr("2026-12-25"), None);
        assert!(should_continue_calc("128", '*'));
        assert!(should_continue_calc("128*", '4'));
        assert!(should_continue_calc("128*4", '='));
        assert!(should_continue_calc("58", '+'));
        assert!(should_continue_calc("58+", '3'));
        assert!(should_continue_calc("10", '/'));
        assert!(!should_continue_calc("5", '/'));   // ㄓㄥ 維持注音
        assert!(!should_continue_calc("2", '.'));   // ㄉㄡ 維持注音
        assert!(!should_continue_calc("58", '3'));  // ㄓㄚˇ(眨) 維持注音
        assert!(!should_continue_calc("10", '3'));  // ㄅㄢˇ(板) 維持注音
    }

    #[test]
    fn test_context_momentum_and_smart_punctuation() {
        let cfg = CedryuRuntimeConfig::default();
        assert!(cfg.vertical_candidate_list);
        assert_eq!(smart_zh_punctuation('?'), Some("？"));
        assert_eq!(smart_zh_punctuation('!'), Some("！"));
        assert_eq!(smart_zh_punctuation('['), Some("「"));

        let clf = Classifier::in_memory();
        let in_zh = ContextHint { in_zhuyin_buffer: true, english_streak: 0, jp_streak: 0, kana_tail: false, ..Default::default() };
        let in_en = ContextHint { in_zhuyin_buffer: false, english_streak: 2, jp_streak: 0, kana_tail: false, ..Default::default() };
        assert_eq!(clf.classify("up", true, cfg, in_zh), InputLang::Zhuyin);
        assert_eq!(clf.classify("linux", true, cfg, in_zh), InputLang::English);
        assert_eq!(clf.classify("i", true, cfg, in_en), InputLang::English);
    }

    #[test]
    fn test_smart_split_and_literal_protection() {
        assert_eq!(split_english_and_zhuyin("hellosu", true), Some(("hello", "su")));
        assert_eq!(split_english_and_zhuyin("linuxc0", true), Some(("linux", "c0")));
        assert_eq!(split_english_and_zhuyin("hellogj", false), Some(("hello", "gj")));
        assert_eq!(split_english_and_zhuyin("gpt-", true), None);
        assert_eq!(split_english_and_zhuyin("=128*4", true), None);
        assert!(is_literal_tech_token("=128*4"));
        assert!(is_literal_tech_token("gpt-4"));
        assert!(!is_literal_tech_token("-4"));
    }

    #[test]
    fn test_out_of_order_and_redundant_zhuyin_repair() {
        assert_eq!(reorder_bopomofo("us").as_deref(), Some("su"));   // ㄧㄋ -> ㄋㄧ
        assert_eq!(reorder_bopomofo("lc").as_deref(), Some("cl"));   // ㄠㄏ -> ㄏㄠ
        assert_eq!(reorder_bopomofo("j85").as_deref(), Some("5j8")); // ㄨㄚㄓ -> ㄓㄨㄚ
        assert_eq!(repair_zhuyin_keys("dcl").as_deref(), Some("cl")); // ㄎㄏㄠ -> ㄏㄠ
        assert_eq!(repair_zhuyin_keys("sux").as_deref(), Some("su")); // ㄋㄧㄌ -> ㄋㄧ
        assert_eq!(repair_zhuyin_keys("clx").as_deref(), Some("cl")); // ㄏㄠㄌ -> ㄏㄠ

        let panel = SymbolPanelState::open_category(0);
        assert!(!panel.items.is_empty());
        assert!(panel.header_preedit().contains("標點"));
    }
}

#[test]
fn test_japanese_romaji_and_kana_context_detection() {
    let mut s = CedryuSession::new();
    s.reset();
    let out = s.flush_all_for_test("konnichiha");
    assert!(out.contains("今日") || out.contains("こん"), "unexpected konnichiha output: {out}");

    // Kana context should bias short particles like "wa" toward Japanese
    s.update_tail_from_text("わたし");
    let cfg = current_config();
    let ctx = s.context_hint();
    assert_eq!(s.clf.classify("wa", true, cfg, ctx), InputLang::Japanese);

    // Tone key in Zhuyin must still lock to Zhuyin
    assert_eq!(japanese::romaji_to_hiragana("arigatou"), "ありがとう");
    assert_eq!(japanese::hiragana_to_katakana("ぱそこん"), "パソコン");
}

#[cfg(test)]
#[test]
fn test_surrounding_text_and_jp_phrase_isolation() {
    let mut s = CedryuSession::new();
    s.clf = Classifier::in_memory();
    s.reset();
    let cfg = current_config();
    s.set_surrounding("こんにちは");
    for p in ["wa", "no", "to", "desu"] {
        assert_eq!(s.clf.classify(p, true, cfg, s.context_hint()), InputLang::Japanese, "particle {p}");
    }
    s.set_surrounding("hello ");
    assert_eq!(s.clf.classify("to", true, cfg, s.context_hint()), InputLang::English);
    s.set_surrounding("今天天氣");
    assert_ne!(s.clf.classify("ni", true, cfg, s.context_hint()), InputLang::Japanese);
    s.set_surrounding("わたしは今");
    assert_eq!(s.clf.classify("de", true, cfg, s.context_hint()), InputLang::Japanese);
    s.token = "w".to_string();
    s.set_surrounding("hello ");
    assert_eq!(s.last_committed_tail, Some(InputLang::Japanese));
    s.token.clear();
    s.reset();
    assert_eq!(s.flush_all_for_test("watashi"), "私");
    s.set_surrounding("私");
    assert_eq!(s.clf.classify("wa", true, cfg, s.context_hint()), InputLang::Japanese);
    s.reset();
    s.set_surrounding("私");
    assert_ne!(s.clf.classify("wa", true, cfg, s.context_hint()), InputLang::Japanese);
    let before = user_phrases_lock().read().unwrap().get("大丈夫").copied();
    assert_eq!(s.flush_all_for_test("daijoubu"), "大丈夫");
    assert_eq!(before, user_phrases_lock().read().unwrap().get("大丈夫").copied());
}

#[cfg(test)]
#[test]
fn test_v060_five_intelligence_upgrades() {
    let cfg = current_config();

    // 1. Japanese DP sentence segmentation & verb conjugations
    let cands1 = japanese::build_japanese_candidates("watashiwagakuseidesu", 5);
    assert_eq!(cands1.first().map(String::as_str), Some("私は学生です"));
    assert!(cands1.iter().any(|c| c == "わたしはがくせいです"));
    let cands2 = japanese::build_japanese_candidates("nihongowohanasemasu", 5);
    assert_eq!(cands2.first().map(String::as_str), Some("日本語を話せます"));
    let cands3 = japanese::build_japanese_candidates("tabemasen", 5);
    assert_eq!(cands3.first().map(String::as_str), Some("食べません"));

    // 2. App-Aware weighting (Coding vs Chat vs General)
    let mut s = CedryuSession::new();
    s.clf = Classifier::in_memory();
    s.reset();
    s.set_app("GeneralApp");
    assert_eq!(s.clf.classify("vm", true, cfg, s.context_hint()), InputLang::Zhuyin);
    assert_eq!(s.clf.classify("up", true, cfg, s.context_hint()), InputLang::English);
    s.set_app("C:\\Program Files\\Microsoft VS Code\\Code.exe");
    assert_eq!(s.clf.classify("vm", true, cfg, s.context_hint()), InputLang::English);
    assert_eq!(s.clf.classify("cp", true, cfg, s.context_hint()), InputLang::English);
    s.set_app("LINE.exe");
    assert_eq!(s.clf.classify("up", true, cfg, s.context_hint()), InputLang::Zhuyin);

    // 3. Bigram context (ZH tech verb + EN short token, EN grammar lock, JP Kanji/Kana tail)
    s.set_app("");
    s.reset();
    s.set_surrounding("開");
    assert_eq!(s.clf.classify("vm", true, cfg, s.context_hint()), InputLang::English);
    s.set_surrounding("今天");
    assert_eq!(s.clf.classify("vm", true, cfg, s.context_hint()), InputLang::Zhuyin);
    s.set_surrounding("sudo ");
    assert_eq!(s.clf.classify("rm", true, cfg, s.context_hint()), InputLang::English);
    s.set_surrounding("日本語");
    assert_eq!(s.clf.classify("wo", true, cfg, s.context_hint()), InputLang::Japanese);
    s.set_surrounding("私は学生");
    assert_eq!(s.clf.classify("desu", true, cfg, s.context_hint()), InputLang::Japanese);

    // 4. Bidirectional cross-language splitting & multi-syllable toneless Zhuyin
    assert_eq!(split_zhuyin_and_english("vu.bug"), Some(("vu.", "bug")));
    assert_eq!(split_zhuyin_and_english("d9api"), Some(("d9", "api")));
    assert_eq!(split_zhuyin_and_english("wjogit"), Some(("wjo", "git")));
    assert_eq!(split_zhuyin_and_english("u.ts"), None);
    assert_eq!(split_zhuyin_and_english("10px"), None);
    assert_eq!(split_zhuyin_and_english("suport"), None);

    assert_eq!(
        split_toneless_zhuyin_syllables("rupwu0", false),
        Some(vec!["rup", "wu0"])
    );
    assert_eq!(
        split_toneless_zhuyin_syllables("05j;", false),
        Some(vec!["0", "5j;"])
    );
    assert_eq!(
        split_toneless_zhuyin_syllables("d9g", true),
        Some(vec!["d9", "g"])
    );
    assert_eq!(split_toneless_zhuyin_syllables("2.5", false), None);

    s.reset();
    for b in b"d9g3" {
        s.process(0, *b as u32, false);
    }
    let buf_d9g3 = s.chewing.buffer_text();
    assert_eq!(buf_d9g3.chars().count(), 2, "expected 2-char phrase for d9g3, got {buf_d9g3}");

    // 5. Backspace-Retype behavioral learning
    s.clf = Classifier::in_memory();
    s.set_app("");
    s.reset();
    // Type "vm" (ㄒㄩ) + Space -> defaults to Zhuyin in General app
    s.process(0, b'v' as u32, false);
    s.process(0, b'm' as u32, false);
    s.process(4, 0, false);
    assert!(s.chewing.has_buffer());
    // User immediately Backspaces the wrong Zhuyin syllable, retypes "vm", and presses Tab -> English
    s.process(1, 0, false);
    s.process(0, b'v' as u32, false);
    s.process(0, b'm' as u32, false);
    let tab_out = s.process(3, 0, false);
    assert!(tab_out.commit_text.contains("vm"));
    // Next time in cold General context, "vm" is automatically remembered as English
    s.english_streak = 0;
    s.surrounding_tail.clear();
    assert_eq!(s.clf.classify("vm", true, cfg, s.context_hint()), InputLang::English);
}


#[no_mangle]
pub extern "C" fn cedryu_rewrite_text(
    s: *mut CedryuSession,
    mode: u32,
    input_utf8: *const c_char,
) -> *mut c_char {
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let input = if input_utf8.is_null() {
            ""
        } else {
            unsafe { CStr::from_ptr(input_utf8) }.to_str().unwrap_or("")
        };
        let fallback_prof;
        let prof = match unsafe { s.as_ref() } {
            Some(sess) => &sess.style_profile,
            None => {
                fallback_prof = style_engine::UserStyleProfile::default();
                &fallback_prof
            }
        };
        let rw = style_engine::rewrite_text(mode, input, prof);
        let payload = format!("{}\x1f{}", rw.status, rw.output);
        CString::new(payload.replace('\0', "")).ok().map_or(ptr::null_mut(), CString::into_raw)
    }));
    res.unwrap_or(ptr::null_mut())
}

#[no_mangle]
pub extern "C" fn cedryu_string_free(s: *mut c_char) {
    if !s.is_null() {
        unsafe { let _ = CString::from_raw(s); }
    }
}

#[cfg(test)]
mod assistant_bubble_tests {
    use super::*;

    #[test]
    fn civil_date_math_and_greeting() {
        let sample = LocalNow {
            year: 2026,
            mon: 12,
            day: 26,
            hour: 0,
            min: 54,
            wday_zh: "六",
        };
        assert_eq!(civil_from_days(days_from_civil(1970, 1, 1)), (1970, 1, 1));
        assert_eq!(civil_from_days(days_from_civil(2026, 12, 26)), (2026, 12, 26));
        assert_eq!(format_offset_date(&sample, 1), "2026-12-27 (日)");
        assert_eq!(format_offset_date(&sample, 3), "2026-12-29 (二)");
        assert_eq!(days_until_next_monday(&sample), 2);
        assert_eq!(format_offset_date(&sample, days_until_next_monday(&sample)), "2026-12-28 (一)");
        assert_eq!(greeting_for_hour(8), "早安！");
        assert_eq!(greeting_for_hour(12), "午安！");
        assert_eq!(greeting_for_hour(15), "下午好！");
        assert_eq!(greeting_for_hour(20), "晚安！");
        assert_eq!(greeting_for_hour(0), "夜深了，辛苦了！");
    }

    #[test]
    fn csprng_uuid_and_password_quality() {
        let a = generate_uuid_v4();
        let b = generate_uuid_v4();
        assert_eq!(a.len(), 36);
        assert_eq!(a.as_bytes()[14], b'4');
        assert!(matches!(a.as_bytes()[19], b'8' | b'9' | b'a' | b'b'));
        assert_ne!(a, b);

        let pw = generate_password(16);
        assert_eq!(pw.len(), 16);
        assert!(pw.bytes().any(|c| c.is_ascii_uppercase()));
        assert!(pw.bytes().any(|c| c.is_ascii_lowercase()));
        assert!(pw.bytes().any(|c| c.is_ascii_digit()));
        assert!(pw.bytes().any(|c| b"!@#$%^&*-_=+?".contains(&c)));
        assert!(!pw.bytes().any(|c| b"IOlo01".contains(&c)));
    }

    #[test]
    fn assistant_tabs_actions_and_buffer_preservation() {
        for tab in [
            AssistantTab::Quick,
            AssistantTab::Tools,
            AssistantTab::Polish,
            AssistantTab::Snippets,
            AssistantTab::Symbols(0),
        ] {
            let p = SymbolPanelState::open_tab(tab);
            assert!(!p.items.is_empty() && p.items.len() <= 9);
            assert!(p.header_preedit().contains("Cedryu 小助理"));
        }

        let mut s = CedryuSession::new();
        s.clf = Classifier::in_memory();
        s.style_profile = style_engine::UserStyleProfile::in_memory();
        s.reset();
        s.process(0, b'a' as u32, false);
        s.process(0, b'b' as u32, false);
        assert_eq!(s.token, "ab");

        // 5 分頁切換：13=常用, 14=工具, 15=潤飾, 16=快捷詞, 17=符號
        let o0 = s.process(12, 0, false);
        assert!(o0.preedit_text.contains("［常用］"));
        let o1 = s.process(14, 0, false);
        assert!(o1.preedit_text.contains("［工具］"));
        let o2 = s.process(15, 0, false);
        assert!(o2.preedit_text.contains("［潤飾］"));
        let o3 = s.process(16, 0, false);
        assert!(o3.preedit_text.contains("［快捷詞］"));
        let o4 = s.process(17, 0, false);
        assert!(o4.preedit_text.contains("［符號·"));
        let o4b = s.process(17, 0, false);
        assert_ne!(o4.preedit_text, o4b.preedit_text);
        let o_close = s.process(12, 0, false);
        assert_eq!(s.token, "ab");
        assert!(o_close.preedit_text.contains("ab"));

        // 點「互動教學與試打」不送出或清掉原本的 "ab"
        s.process(12, 0, false);
        let idx_guide = s.symbol_panel.as_ref().unwrap().items
            .iter().position(|it| it.value == ACTION_OPEN_GUIDE).unwrap();
        let og = s.select_candidate(idx_guide);
        assert_eq!(og.commit_text, ACTION_OPEN_GUIDE);
        assert_eq!(s.token, "ab");
        assert!(s.symbol_panel.is_none());
    }

    #[test]
    fn judgment_ide_comment_and_sentence_boundary_decay() {
        let clf = Classifier::in_memory();
        let cfg = current_config();

        // 在 IDE 寫註解（// ）時，歧義 2 碼 "su" 不應被當成英文指令
        let mut ctx_comment = ContextHint {
            app_profile: smart_context::AppProfile::Coding,
            english_streak: 3,
            ..Default::default()
        };
        ctx_comment.set_before("// 測試 ");
        assert_eq!(clf.classify("su", true, cfg, ctx_comment), InputLang::Zhuyin);

        // 完整中文句號後，英文動量應自然衰減
        let mut ctx_after_period = ContextHint {
            english_streak: 4,
            ..Default::default()
        };
        ctx_after_period.set_before("剛剛測完 API 了。");
        assert_eq!(clf.classify("su", true, cfg, ctx_after_period), InputLang::Zhuyin);

        // 技術縮寫（如 tui / wasm / kubectl）應穩定判為英文
        let ctx_gen = ContextHint::default();
        assert_eq!(clf.classify("tui", true, cfg, ctx_gen), InputLang::English);
        assert_eq!(clf.classify("wasm", true, cfg, ctx_gen), InputLang::English);
        assert_eq!(clf.classify("kubectl", true, cfg, ctx_gen), InputLang::English);
    }

    #[test]
    fn style_mimic_and_tone_rewriter() {
        let mut prof = style_engine::UserStyleProfile::in_memory();
        for _ in 0..6 {
            prof.observe_committed("好的沒問題喔，感謝～");
            prof.observe_committed("這個 API 我晚點看喔～");
        }
        assert_eq!(prof.preferred_ending(), "～");
        assert_eq!(prof.preferred_particle(), Some("喔"));
        assert!(prof.prefers_pangu_space());

        let mimic = style_engine::rewrite_text(
            style_engine::MODE_STYLE_MIMIC,
            "煩請您協助確認這份API文件。",
            &prof,
        );
        assert!(mimic.ok);
        assert!(mimic.output.contains("API 文件"));
        assert!(mimic.output.ends_with('～'));

        let biz = style_engine::rewrite_text(
            style_engine::MODE_BUSINESS_POLITE,
            "幫我看一下這份檔案可以嗎",
            &prof,
        );
        assert!(biz.ok);
        assert!(biz.output.starts_with("您好，"));
        assert!(biz.output.contains("撥冗協助確認"));

        let bullets = style_engine::rewrite_text(
            style_engine::MODE_CONCISE_BULLETS,
            "其實就是先改登入流程，然後再補測試，最後部署上去。",
            &prof,
        );
        assert!(bullets.ok);
        assert!(bullets.output.lines().count() >= 3);
        assert!(bullets.output.starts_with("• "));

        let en = style_engine::rewrite_text(
            style_engine::MODE_ENGLISH_PRO,
            "pls check this asap thx",
            &prof,
        );
        assert!(en.ok);
        assert!(en.output.contains("earliest convenience"));

        // 網址與程式碼保護：不亂改
        let url_skip = style_engine::rewrite_text(
            style_engine::MODE_BUSINESS_POLITE,
            "https://github.com/cedryu-dev/cedryu-type?utm_source=x",
            &prof,
        );
        assert!(!url_skip.ok);
        assert!(url_skip.output.is_empty());
    }
}

#[cfg(test)]
mod bilingual_mode_tests {
    use super::*;

    #[test]
    fn bilingual_mode_blocks_japanese_classify() {
        let mut cfg = CedryuRuntimeConfig::default();
        cfg.enable_japanese = true;
        let mut s = CedryuSession::new();
        s.clf = Classifier::in_memory();
        s.reset();
        let ctx = s.context_hint();

        assert_eq!(s.clf.classify("arigatou", true, cfg, ctx), InputLang::Japanese);

        let mut jp_ctx = ctx;
        jp_ctx.kana_tail = true;
        jp_ctx.jp_streak = 3;
        assert_eq!(s.clf.classify("wa", true, cfg, jp_ctx), InputLang::Japanese);

        for _ in 0..5 {
            s.clf.record("neko", InputLang::Japanese);
        }
        assert_eq!(s.clf.classify("neko", true, cfg, ctx), InputLang::Japanese);

        cfg.enable_japanese = false;
        assert_ne!(s.clf.classify("arigatou", true, cfg, ctx), InputLang::Japanese);
        assert_ne!(s.clf.classify("wa", true, cfg, jp_ctx), InputLang::Japanese);
        assert_ne!(s.clf.classify("neko", true, cfg, ctx), InputLang::Japanese);
    }
}
