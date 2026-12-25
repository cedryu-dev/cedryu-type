// Copyright 2026 Cedryu Type Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

//! Lightweight Romaji -> Kana/Kanji engine and context scoring for Cedryu Type.

pub fn is_kana_char(ch: char) -> bool {
    matches!(ch as u32,
        0x3040..=0x309F | // Hiragana
        0x30A0..=0x30FF | // Katakana
        0x31F0..=0x31FF | // Katakana Phonetic Extensions
        0xFF66..=0xFF9F   // Halfwidth Katakana
    )
}

pub fn has_kana(s: &str) -> bool {
    s.chars().any(is_kana_char)
}

pub fn hiragana_to_katakana(s: &str) -> String {
    s.chars()
        .map(|c| {
            let u = c as u32;
            if (0x3041..=0x3096).contains(&u) {
                char::from_u32(u + 0x60).unwrap_or(c)
            } else {
                c
            }
        })
        .collect()
}

pub fn romaji_to_hiragana(input: &str) -> String {
    let bytes: Vec<u8> = input
        .bytes()
        .map(|b| b.to_ascii_lowercase())
        .filter(|b| b.is_ascii_alphabetic() || *b == b'-' || *b == b'\'')
        .collect();

    let mut out = String::new();
    let mut i = 0usize;
    let n = bytes.len();

    while i < n {
        let b = bytes[i];
        if b == b'\'' {
            i += 1;
            continue;
        }
        if b == b'-' {
            out.push('ー');
            i += 1;
            continue;
        }

        // Sokuon (geminate consonant -> っ)
        if i + 1 < n && b == bytes[i + 1] && b != b'n' && is_consonant(b) {
            out.push('っ');
            i += 1;
            continue;
        }

        // Hatsun (n -> ん before non-vowel/non-y or at end or n')
        if b == b'n' {
            if i + 1 == n {
                out.push('ん');
                break;
            }
            let next = bytes[i + 1];
            if next == b'\'' {
                out.push('ん');
                i += 2;
                continue;
            }
            if next == b'n' && (i + 2 == n || !is_vowel(bytes[i + 2])) {
                out.push('ん');
                i += 2;
                continue;
            }
            if !is_vowel(next) && next != b'y' {
                out.push('ん');
                i += 1;
                continue;
            }
        }

        // Try 3-char, 2-char, 1-char Romaji tables
        if i + 3 <= n {
            if let Some(kana) = lookup_romaji(&bytes[i..i + 3]) {
                out.push_str(kana);
                i += 3;
                continue;
            }
        }
        if i + 2 <= n {
            if let Some(kana) = lookup_romaji(&bytes[i..i + 2]) {
                out.push_str(kana);
                i += 2;
                continue;
            }
        }
        if let Some(kana) = lookup_romaji(&bytes[i..i + 1]) {
            out.push_str(kana);
            i += 1;
            continue;
        }

        out.push(b as char);
        i += 1;
    }

    out
}

fn is_vowel(b: u8) -> bool {
    matches!(b, b'a' | b'i' | b'u' | b'e' | b'o')
}

fn is_consonant(b: u8) -> bool {
    b.is_ascii_alphabetic() && !is_vowel(b)
}

fn lookup_romaji(slice: &[u8]) -> Option<&'static str> {
    match slice {
        b"kya" => Some("きゃ"), b"kyi" => Some("きぃ"), b"kyu" => Some("きゅ"), b"kye" => Some("きぇ"), b"kyo" => Some("きょ"),
        b"sha" => Some("しゃ"), b"shu" => Some("しゅ"), b"she" => Some("しぇ"), b"sho" => Some("しょ"),
        b"sya" => Some("しゃ"), b"syu" => Some("しゅ"), b"sye" => Some("しぇ"), b"syo" => Some("しょ"),
        b"cha" => Some("ちゃ"), b"chu" => Some("ちゅ"), b"che" => Some("ちぇ"), b"cho" => Some("ちょ"),
        b"tya" => Some("ちゃ"), b"tyu" => Some("ちゅ"), b"tye" => Some("ちぇ"), b"tyo" => Some("ちょ"),
        b"nya" => Some("にゃ"), b"nyu" => Some("にゅ"), b"nye" => Some("にぇ"), b"nyo" => Some("にょ"),
        b"hya" => Some("ひゃ"), b"hyu" => Some("ひゅ"), b"hye" => Some("ひぇ"), b"hyo" => Some("ひょ"),
        b"mya" => Some("みゃ"), b"myu" => Some("みゅ"), b"mye" => Some("みぇ"), b"myo" => Some("みょ"),
        b"rya" => Some("りゃ"), b"ryu" => Some("りゅ"), b"rye" => Some("りぇ"), b"ryo" => Some("りょ"),
        b"gya" => Some("ぎゃ"), b"gyu" => Some("ぎゅ"), b"gye" => Some("ぎぇ"), b"gyo" => Some("ぎょ"),
        b"ja"  => Some("じゃ"), b"ju"  => Some("じゅ"), b"je"  => Some("じぇ"), b"jo"  => Some("じょ"),
        b"jya" => Some("じゃ"), b"jyu" => Some("じゅ"), b"jye" => Some("じぇ"), b"jyo" => Some("じょ"),
        b"bya" => Some("びゃ"), b"byu" => Some("びゅ"), b"bye" => Some("びぇ"), b"byo" => Some("びょ"),
        b"pya" => Some("ぴゃ"), b"pyu" => Some("ぴゅ"), b"pye" => Some("ぴぇ"), b"pyo" => Some("ぴょ"),
        b"fa"  => Some("ふぁ"), b"fi"  => Some("ふぃ"), b"fe"  => Some("ふぇ"), b"fo"  => Some("ふぉ"),
        b"tsa" => Some("つぁ"), b"tsi" => Some("つぃ"), b"tse" => Some("つぇ"), b"tso" => Some("つぉ"),
        b"wi"  => Some("うぃ"), b"we"  => Some("うぇ"), b"wo"  => Some("を"),

        b"ka" => Some("か"), b"ki" => Some("き"), b"ku" => Some("く"), b"ke" => Some("け"), b"ko" => Some("こ"),
        b"sa" => Some("さ"), b"si" => Some("し"), b"shi" => Some("し"), b"su" => Some("す"), b"se" => Some("せ"), b"so" => Some("そ"),
        b"ta" => Some("た"), b"ti" => Some("ち"), b"chi" => Some("ち"), b"tsu" => Some("つ"), b"tu" => Some("つ"), b"te" => Some("て"), b"to" => Some("と"),
        b"na" => Some("な"), b"ni" => Some("に"), b"nu" => Some("ぬ"), b"ne" => Some("ね"), b"no" => Some("の"),
        b"ha" => Some("は"), b"hi" => Some("ひ"), b"fu" => Some("ふ"), b"hu" => Some("ふ"), b"he" => Some("へ"), b"ho" => Some("ほ"),
        b"ma" => Some("ま"), b"mi" => Some("み"), b"mu" => Some("む"), b"me" => Some("め"), b"mo" => Some("も"),
        b"ya" => Some("や"), b"yu" => Some("ゆ"), b"yo" => Some("よ"),
        b"ra" => Some("ら"), b"ri" => Some("り"), b"ru" => Some("る"), b"re" => Some("れ"), b"ro" => Some("ろ"),
        b"wa" => Some("わ"),
        b"ga" => Some("が"), b"gi" => Some("ぎ"), b"gu" => Some("ぐ"), b"ge" => Some("げ"), b"go" => Some("ご"),
        b"za" => Some("ざ"), b"ji" => Some("じ"), b"zi" => Some("じ"), b"zu" => Some("ず"), b"ze" => Some("ぜ"), b"zo" => Some("ぞ"),
        b"da" => Some("だ"), b"di" => Some("ぢ"), b"du" => Some("づ"), b"de" => Some("で"), b"do" => Some("ど"),
        b"ba" => Some("ば"), b"bi" => Some("び"), b"bu" => Some("ぶ"), b"be" => Some("べ"), b"bo" => Some("ぼ"),
        b"pa" => Some("ぱ"), b"pi" => Some("ぴ"), b"pu" => Some("ぷ"), b"pe" => Some("ぺ"), b"po" => Some("ぽ"),

        b"xa" => Some("ぁ"), b"xi" => Some("ぃ"), b"xu" => Some("ぅ"), b"xe" => Some("ぇ"), b"xo" => Some("ぉ"),
        b"xtu" => Some("っ"), b"ltu" => Some("っ"),

        b"a" => Some("あ"), b"i" => Some("い"), b"u" => Some("う"), b"e" => Some("え"), b"o" => Some("お"),
        b"n" => Some("ん"),
        _ => None,
    }
}

pub fn kanji_candidates_for_hiragana(hira: &str) -> &'static [&'static str] {
    match hira {
        "こんにちは" => &["今日は", "こんにちは", "コンニチハ"],
        "こんばんは" => &["今晩は", "こんばんは", "コンバンハ"],
        "おはよう" => &["お早う", "おはよう", "オハヨウ"],
        "ありがとう" => &["有難う", "ありがとう", "アリガトウ"],
        "すみません" => &["済みません", "すみません", "スミマセン"],
        "よろしく" => &["宜しく", "よろしく", "ヨロシク"],
        "わたし" => &["私", "わたし", "ワタシ"],
        "あなた" => &["貴方", "あなた", "アナタ"],
        "きょう" => &["今日", "きょう", "キョウ"],
        "きのう" => &["昨日", "きのう", "キノウ"],
        "あした" => &["明日", "あした", "アシタ"],
        "いま" => &["今", "いま", "イマ"],
        "にほん" | "にっぽん" => &["日本", "にほん", "ニホン"],
        "ご" => &["語", "ご", "ゴ"],
        "は" => &["は", "葉", "歯"],
        "の" => &["の", "野", "乃"],
        "を" => &["を"],
        "に" => &["に", "二", "荷"],
        "で" => &["で", "出", "手"],
        "と" => &["と", "都", "戸"],
        "も" => &["も", "茂", "毛"],
        "が" => &["が", "画", "我"],
        "です" => &["です", "デス"],
        "ます" => &["ます", "マス"],
        "かわいい" => &["可愛い", "かわいい", "カワイイ"],
        "すごい" => &["凄い", "すごい", "スゴイ"],
        "だいじょうぶ" => &["大丈夫", "だいじょうぶ", "ダイジョウブ"],
        "わかった" => &["分かった", "わかった", "ワカッタ"],
        "おねがい" => &["お願い", "おねがい", "オネガイ"],
        "ぱそこん" => &["パソコン", "ぱそこん"],
        "あにめ" => &["アニメ", "あにめ"],
        "さくら" => &["桜", "さくら", "サクラ"],
        "ねこ" => &["猫", "ねこ", "ネコ"],
        "いぬ" => &["犬", "いぬ", "イヌ"],
        "たべる" => &["食べる", "たべる"],
        "いく" => &["行く", "いく"],
        "くる" => &["来る", "くる"],
        "みる" => &["見る", "みる"],
        _ => &[],
    }
}

pub fn build_japanese_candidates(raw: &str, limit: usize) -> Vec<String> {
    if limit == 0 {
        return Vec::new();
    }
    let hira = romaji_to_hiragana(raw);
    if hira.is_empty() {
        return Vec::new();
    }
    let mut out = Vec::new();
    let push_uniq = |out: &mut Vec<String>, s: String| {
        if !s.is_empty() && !out.contains(&s) && out.len() < limit {
            out.push(s);
        }
    };
    for &c in kanji_candidates_for_hiragana(&hira) {
        push_uniq(&mut out, c.to_string());
    }
    push_uniq(&mut out, hira.clone());
    let kata = hiragana_to_katakana(&hira);
    push_uniq(&mut out, kata);
    out
}

/// Returns true when `raw` looks strongly like Japanese Romaji and is unlikely to be a common English word.
pub fn is_strong_japanese_romaji(raw: &str, has_english_dict_hit: bool) -> bool {
    if raw.len() < 4 || !raw.bytes().all(|b| b.is_ascii_lowercase()) {
        return false;
    }
    if has_english_dict_hit {
        return false;
    }
    let hira = romaji_to_hiragana(raw);
    let kana_count = hira.chars().filter(|&c| is_kana_char(c)).count();
    let leftover = hira.chars().filter(|&c| !is_kana_char(c)).count();
    kana_count >= 3 && leftover <= 1
}

/// Returns true for short Japanese particles/endings when context is already Kana.
pub fn is_contextual_japanese_particle(raw_low: &str) -> bool {
    matches!(
        raw_low,
        "wa" | "wo" | "no" | "to" | "ni" | "de" | "ga" | "mo" | "ka" | "ne" | "yo" | "desu" | "masu"
    )
}
