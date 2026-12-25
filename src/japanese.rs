// Copyright 2026 Cedryu Type Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

//! Lightweight Romaji -> Kana/Kanji engine, DP sentence segmenter,
//! verb conjugation matcher, and context scoring for Cedryu Type.

pub fn is_kana_char(ch: char) -> bool {
    matches!(
        ch as u32,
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

fn is_vowel(b: u8) -> bool {
    matches!(b, b'a' | b'i' | b'u' | b'e' | b'o')
}

fn is_consonant(b: u8) -> bool {
    b.is_ascii_lowercase() && !is_vowel(b)
}

fn lookup_romaji(seq: &[u8]) -> Option<&'static str> {
    match seq {
        b"a" => Some("あ"), b"i" => Some("い"), b"u" => Some("う"), b"e" => Some("え"), b"o" => Some("お"),
        b"ka" => Some("か"), b"ki" => Some("き"), b"ku" => Some("く"), b"ke" => Some("け"), b"ko" => Some("こ"),
        b"sa" => Some("さ"), b"si" | b"shi" => Some("し"), b"su" => Some("す"), b"se" => Some("せ"), b"so" => Some("そ"),
        b"ta" => Some("た"), b"ti" | b"chi" => Some("ち"), b"tu" | b"tsu" => Some("つ"), b"te" => Some("て"), b"to" => Some("と"),
        b"na" => Some("な"), b"ni" => Some("に"), b"nu" => Some("ぬ"), b"ne" => Some("ね"), b"no" => Some("の"),
        b"ha" => Some("は"), b"hi" => Some("ひ"), b"hu" | b"fu" => Some("ふ"), b"he" => Some("へ"), b"ho" => Some("ほ"),
        b"ma" => Some("ま"), b"mi" => Some("み"), b"mu" => Some("む"), b"me" => Some("め"), b"mo" => Some("も"),
        b"ya" => Some("や"), b"yu" => Some("ゆ"), b"yo" => Some("よ"),
        b"ra" => Some("ら"), b"ri" => Some("り"), b"ru" => Some("る"), b"re" => Some("れ"), b"ro" => Some("ろ"),
        b"wa" => Some("わ"), b"wi" => Some("うぃ"), b"we" => Some("うぇ"), b"wo" => Some("を"),
        b"ga" => Some("が"), b"gi" => Some("ぎ"), b"gu" => Some("ぐ"), b"ge" => Some("げ"), b"go" => Some("ご"),
        b"za" => Some("ざ"), b"zi" | b"ji" => Some("じ"), b"zu" => Some("ず"), b"ze" => Some("ぜ"), b"zo" => Some("ぞ"),
        b"da" => Some("だ"), b"di" => Some("ぢ"), b"du" => Some("づ"), b"de" => Some("で"), b"do" => Some("ど"),
        b"ba" => Some("ば"), b"bi" => Some("び"), b"bu" => Some("ぶ"), b"be" => Some("べ"), b"bo" => Some("ぼ"),
        b"pa" => Some("ぱ"), b"pi" => Some("ぴ"), b"pu" => Some("ぷ"), b"pe" => Some("ぺ"), b"po" => Some("ぽ"),
        b"ja" | b"jya" | b"zya" => Some("じゃ"), b"ju" | b"jyu" | b"zyu" => Some("じゅ"), b"jo" | b"jyo" | b"zyo" => Some("じょ"), b"je" => Some("じぇ"),
        b"sha" | b"sya" => Some("しゃ"), b"shu" | b"syu" => Some("しゅ"), b"sho" | b"syo" => Some("しょ"), b"she" => Some("しぇ"),
        b"cha" | b"tya" | b"cya" => Some("ちゃ"), b"chu" | b"tyu" | b"cyu" => Some("ちゅ"), b"cho" | b"tyo" | b"cyo" => Some("ちょ"), b"che" => Some("ちぇ"),
        b"kya" => Some("きゃ"), b"kyu" => Some("きゅ"), b"kyo" => Some("きょ"),
        b"gya" => Some("ぎゃ"), b"gyu" => Some("ぎゅ"), b"gyo" => Some("ぎょ"),
        b"nya" => Some("にゃ"), b"nyu" => Some("にゅ"), b"nyo" => Some("にょ"),
        b"hya" => Some("ひゃ"), b"hyu" => Some("ひゅ"), b"hyo" => Some("ひょ"),
        b"bya" => Some("びゃ"), b"byu" => Some("びゅ"), b"byo" => Some("びょ"),
        b"pya" => Some("ぴゃ"), b"pyu" => Some("ぴゅ"), b"pyo" => Some("ぴょ"),
        b"mya" => Some("みゃ"), b"myu" => Some("みゅ"), b"myo" => Some("みょ"),
        b"rya" => Some("りゃ"), b"ryu" => Some("りゅ"), b"ryo" => Some("りょ"),
        b"dya" => Some("ぢゃ"), b"dyu" => Some("ぢゅ"), b"dyo" => Some("ぢょ"),
        b"fa" => Some("ふぁ"), b"fi" => Some("ふぃ"), b"fe" => Some("ふぇ"), b"fo" => Some("ふぉ"),
        b"va" => Some("ゔぁ"), b"vi" => Some("ゔぃ"), b"vu" => Some("ゔ"), b"ve" => Some("ゔぇ"), b"vo" => Some("ゔぉ"),
        b"tsa" => Some("つぁ"), b"tsi" => Some("つぃ"), b"tse" => Some("つぇ"), b"tso" => Some("つぉ"),
        b"thi" => Some("てぃ"), b"dhi" => Some("でぃ"),
        b"xtu" | b"ltu" => Some("っ"),
        b"xya" | b"lya" => Some("ゃ"), b"xyu" | b"lyu" => Some("ゅ"), b"xyo" | b"lyo" => Some("ょ"),
        b"la" | b"xa" => Some("ぁ"), b"li" | b"xi" => Some("ぃ"), b"lu" | b"xu" => Some("ぅ"), b"le" | b"xe" => Some("ぇ"), b"lo" | b"xo" => Some("ぉ"),
        _ => None,
    }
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
        if i + 2 < n && b == b't' && bytes[i + 1] == b'c' && bytes[i + 2] == b'h' {
            out.push('っ');
            i += 1;
            continue;
        }
        if i + 1 < n && b == bytes[i + 1] && b != b'n' && is_consonant(b) {
            out.push('っ');
            i += 1;
            continue;
        }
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
        } else {
            out.push(b as char);
        }
        i += 1;
    }
    out
}

pub fn kanji_candidates_for_hiragana(hira: &str) -> &'static [&'static str] {
    match hira {
        "こんにちは" => &["今日は", "こんにちは", "コンニチハ"],
        "こんばんは" => &["今晩は", "こんばんは", "コンバンハ"],
        "おはよう" => &["お早う", "おはよう", "オハヨウ"],
        "ありがとう" => &["有難う", "ありがとう", "アリガトウ"],
        "ありがとうございます" => &["ありがとうございます", "有難うございます"],
        "すみません" => &["済みません", "すみません", "スミマセン"],
        "よろしく" => &["宜しく", "よろしく", "ヨロシク"],
        "よろしくおねがいします" => &["よろしくお願いします", "宜しくお願いします"],
        "わたし" => &["私", "わたし", "ワタシ"],
        "ぼく" => &["僕", "ぼく", "ボク"],
        "あなた" => &["貴方", "あなた", "アナタ"],
        "きょう" => &["今日", "きょう", "キョウ"],
        "きのう" => &["昨日", "きのう", "キノウ"],
        "あした" => &["明日", "あした", "アシタ"],
        "いま" => &["今", "いま", "イマ"],
        "にほん" | "にっぽん" => &["日本", "にほん", "ニホン"],
        "にほんご" => &["日本語", "にほんご"],
        "えいご" => &["英語", "えいご"],
        "ちゅうごくご" => &["中国語", "ちゅうごくご"],
        "たいわん" => &["台湾", "たいわん"],
        "がくせい" => &["学生", "がくせい"],
        "せんせい" => &["先生", "せんせい"],
        "しごと" => &["仕事", "しごと"],
        "じかん" => &["時間", "じかん"],
        "てんき" => &["天気", "てんき"],
        "げんき" => &["元気", "げんき"],
        "でんしゃ" => &["電車", "でんしゃ"],
        "がっこう" => &["学校", "がっこう"],
        "かいしゃ" => &["会社", "かいしゃ"],
        "ともだち" => &["友達", "ともだち"],
        "ご" => &["語", "ご", "ゴ"],
        "わ" => &["は", "わ", "ワ"],
        "は" => &["は", "葉", "歯"],
        "の" => &["の", "野", "乃"],
        "を" => &["を"],
        "に" => &["に", "二", "荷"],
        "で" => &["で", "出", "手"],
        "と" => &["と", "都", "戸"],
        "も" => &["も", "茂", "毛"],
        "が" => &["が", "画", "我"],
        "へ" => &["へ"],
        "か" => &["か"],
        "ね" => &["ね"],
        "よ" => &["よ"],
        "です" => &["です", "デス"],
        "でした" => &["でした"],
        "ます" => &["ます", "マス"],
        "ません" => &["ません"],
        "ました" => &["ました"],
        "かわいい" => &["可愛い", "かわいい", "カワイイ"],
        "すごい" => &["凄い", "すごい", "スゴイ"],
        "おいしい" => &["美味しい", "おいしい"],
        "たのしい" => &["楽しい", "たのしい"],
        "だいじょうぶ" => &["大丈夫", "だいじょうぶ", "ダイジョウブ"],
        "わかった" => &["分かった", "わかった", "ワカッタ"],
        "わかりました" => &["分かりました", "わかりました"],
        "わかりません" => &["分かりません", "わかりません"],
        "おねがい" => &["お願い", "おねがい", "オネガイ"],
        "おねがいします" => &["お願いします", "おねがいします"],
        "ぱそこん" => &["パソコン", "ぱそこん"],
        "すまほ" => &["スマホ", "すまほ"],
        "あにめ" => &["アニメ", "あにめ"],
        "さくら" => &["桜", "さくら", "サクラ"],
        "ねこ" => &["猫", "ねこ", "ネコ"],
        "いぬ" => &["犬", "いぬ", "イヌ"],
        "たべる" => &["食べる", "たべる"],
        "いく" => &["行く", "いく"],
        "くる" => &["来る", "くる"],
        "みる" => &["見る", "みる"],
        "はなす" => &["話す", "はなす"],
        _ => &[],
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum JpPos {
    Start,
    Content,
    VerbStem,
    VerbSuffix,
    Particle,
    Copula,
    RawKana,
}

struct JpLexEntry {
    hira: &'static str,
    surface: &'static str,
    pos: JpPos,
    score: i32,
}

const JP_LEXICON: &[JpLexEntry] = &[
    // Content words (nouns, pronouns, adjectives, adverbs)
    JpLexEntry { hira: "よろしくおねがいします", surface: "よろしくお願いします", pos: JpPos::Content, score: 150 },
    JpLexEntry { hira: "ありがとうございます", surface: "ありがとうございます", pos: JpPos::Content, score: 135 },
    JpLexEntry { hira: "おねがいします", surface: "お願いします", pos: JpPos::Content, score: 98 },
    JpLexEntry { hira: "だいじょうぶ", surface: "大丈夫", pos: JpPos::Content, score: 86 },
    JpLexEntry { hira: "ちゅうごくご", surface: "中国語", pos: JpPos::Content, score: 86 },
    JpLexEntry { hira: "にほんご", surface: "日本語", pos: JpPos::Content, score: 68 },
    JpLexEntry { hira: "がくせい", surface: "学生", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "せんせい", surface: "先生", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "がっこう", surface: "学校", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "かいしゃ", surface: "会社", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "でんしゃ", surface: "電車", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "ともだち", surface: "友達", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "たいわん", surface: "台湾", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "とうきょう", surface: "東京", pos: JpPos::Content, score: 68 },
    JpLexEntry { hira: "べんきょう", surface: "勉強", pos: JpPos::Content, score: 66 },
    JpLexEntry { hira: "ほんとう", surface: "本当", pos: JpPos::Content, score: 56 },
    JpLexEntry { hira: "もんだい", surface: "問題", pos: JpPos::Content, score: 56 },
    JpLexEntry { hira: "まいにち", surface: "毎日", pos: JpPos::Content, score: 56 },
    JpLexEntry { hira: "らいしゅう", surface: "来週", pos: JpPos::Content, score: 64 },
    JpLexEntry { hira: "ぱそこん", surface: "パソコン", pos: JpPos::Content, score: 60 },
    JpLexEntry { hira: "かわいい", surface: "可愛い", pos: JpPos::Content, score: 56 },
    JpLexEntry { hira: "おいしい", surface: "美味しい", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "たのしい", surface: "楽しい", pos: JpPos::Content, score: 56 },
    JpLexEntry { hira: "うれしい", surface: "嬉しい", pos: JpPos::Content, score: 56 },
    JpLexEntry { hira: "いそがしい", surface: "忙しい", pos: JpPos::Content, score: 66 },
    JpLexEntry { hira: "おもしろい", surface: "面白い", pos: JpPos::Content, score: 66 },
    JpLexEntry { hira: "むずかしい", surface: "難しい", pos: JpPos::Content, score: 66 },
    JpLexEntry { hira: "あたらしい", surface: "新しい", pos: JpPos::Content, score: 66 },
    JpLexEntry { hira: "わたし", surface: "私", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "あなた", surface: "貴方", pos: JpPos::Content, score: 44 },
    JpLexEntry { hira: "きょう", surface: "今日", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "きのう", surface: "昨日", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "あした", surface: "明日", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "にほん", surface: "日本", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "えいご", surface: "英語", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "しごと", surface: "仕事", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "じかん", surface: "時間", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "てんき", surface: "天気", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "げんき", surface: "元気", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "でんわ", surface: "電話", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "えいが", surface: "映画", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "おんがく", surface: "音楽", pos: JpPos::Content, score: 56 },
    JpLexEntry { hira: "ごはん", surface: "ご飯", pos: JpPos::Content, score: 44 },
    JpLexEntry { hira: "おちゃ", surface: "お茶", pos: JpPos::Content, score: 44 },
    JpLexEntry { hira: "あにめ", surface: "アニメ", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "すまほ", surface: "スマホ", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "さくら", surface: "桜", pos: JpPos::Content, score: 44 },
    JpLexEntry { hira: "すごい", surface: "凄い", pos: JpPos::Content, score: 44 },
    JpLexEntry { hira: "きれい", surface: "綺麗", pos: JpPos::Content, score: 44 },
    JpLexEntry { hira: "べんり", surface: "便利", pos: JpPos::Content, score: 44 },
    JpLexEntry { hira: "みんな", surface: "皆", pos: JpPos::Content, score: 42 },
    JpLexEntry { hira: "ぼく", surface: "僕", pos: JpPos::Content, score: 30 },
    JpLexEntry { hira: "いま", surface: "今", pos: JpPos::Content, score: 30 },
    JpLexEntry { hira: "なに", surface: "何", pos: JpPos::Content, score: 30 },
    JpLexEntry { hira: "なん", surface: "何", pos: JpPos::Content, score: 28 },
    JpLexEntry { hira: "だれ", surface: "誰", pos: JpPos::Content, score: 30 },
    JpLexEntry { hira: "どこ", surface: "どこ", pos: JpPos::Content, score: 28 },
    JpLexEntry { hira: "これ", surface: "これ", pos: JpPos::Content, score: 28 },
    JpLexEntry { hira: "それ", surface: "それ", pos: JpPos::Content, score: 28 },
    JpLexEntry { hira: "いい", surface: "良い", pos: JpPos::Content, score: 30 },
    JpLexEntry { hira: "すき", surface: "好き", pos: JpPos::Content, score: 32 },
    JpLexEntry { hira: "ねこ", surface: "猫", pos: JpPos::Content, score: 30 },
    JpLexEntry { hira: "いぬ", surface: "犬", pos: JpPos::Content, score: 30 },
    JpLexEntry { hira: "みず", surface: "水", pos: JpPos::Content, score: 30 },
    JpLexEntry { hira: "いえ", surface: "家", pos: JpPos::Content, score: 28 },
    JpLexEntry { hira: "えき", surface: "駅", pos: JpPos::Content, score: 28 },
    JpLexEntry { hira: "ほん", surface: "本", pos: JpPos::Content, score: 28 },
    // Full / inflected verbs (dictionary, te/ta, negative, potential)
    JpLexEntry { hira: "はなせます", surface: "話せます", pos: JpPos::Content, score: 78 },
    JpLexEntry { hira: "はなせません", surface: "話せません", pos: JpPos::Content, score: 92 },
    JpLexEntry { hira: "はなせない", surface: "話せない", pos: JpPos::Content, score: 76 },
    JpLexEntry { hira: "わかりました", surface: "分かりました", pos: JpPos::Content, score: 90 },
    JpLexEntry { hira: "わかりません", surface: "分かりません", pos: JpPos::Content, score: 90 },
    JpLexEntry { hira: "わからない", surface: "分からない", pos: JpPos::Content, score: 76 },
    JpLexEntry { hira: "わかった", surface: "分かった", pos: JpPos::Content, score: 62 },
    JpLexEntry { hira: "しっています", surface: "知っています", pos: JpPos::Content, score: 90 },
    JpLexEntry { hira: "たべない", surface: "食べない", pos: JpPos::Content, score: 60 },
    JpLexEntry { hira: "たべて", surface: "食べて", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "たべた", surface: "食べた", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "たべる", surface: "食べる", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "いかない", surface: "行かない", pos: JpPos::Content, score: 60 },
    JpLexEntry { hira: "いって", surface: "行って", pos: JpPos::Content, score: 44 },
    JpLexEntry { hira: "いった", surface: "行った", pos: JpPos::Content, score: 44 },
    JpLexEntry { hira: "いく", surface: "行く", pos: JpPos::Content, score: 32 },
    JpLexEntry { hira: "こない", surface: "来ない", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "きて", surface: "来て", pos: JpPos::Content, score: 32 },
    JpLexEntry { hira: "くる", surface: "来る", pos: JpPos::Content, score: 32 },
    JpLexEntry { hira: "みて", surface: "見て", pos: JpPos::Content, score: 32 },
    JpLexEntry { hira: "みる", surface: "見る", pos: JpPos::Content, score: 32 },
    JpLexEntry { hira: "はなして", surface: "話して", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "はなす", surface: "話す", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "のんで", surface: "飲んで", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "のむ", surface: "飲む", pos: JpPos::Content, score: 32 },
    JpLexEntry { hira: "よんで", surface: "読んで", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "よむ", surface: "読む", pos: JpPos::Content, score: 32 },
    JpLexEntry { hira: "かいて", surface: "書いて", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "かく", surface: "書く", pos: JpPos::Content, score: 32 },
    JpLexEntry { hira: "つかって", surface: "使って", pos: JpPos::Content, score: 58 },
    JpLexEntry { hira: "つかう", surface: "使う", pos: JpPos::Content, score: 46 },
    JpLexEntry { hira: "できる", surface: "出来る", pos: JpPos::Content, score: 46 },
    // Verb Masu-stems (must be followed by VerbSuffix)
    JpLexEntry { hira: "はなせ", surface: "話せ", pos: JpPos::VerbStem, score: 44 },
    JpLexEntry { hira: "はなし", surface: "話し", pos: JpPos::VerbStem, score: 44 },
    JpLexEntry { hira: "わかり", surface: "分かり", pos: JpPos::VerbStem, score: 44 },
    JpLexEntry { hira: "つかい", surface: "使い", pos: JpPos::VerbStem, score: 44 },
    JpLexEntry { hira: "かえり", surface: "帰り", pos: JpPos::VerbStem, score: 44 },
    JpLexEntry { hira: "おもい", surface: "思い", pos: JpPos::VerbStem, score: 44 },
    JpLexEntry { hira: "たべ", surface: "食べ", pos: JpPos::VerbStem, score: 34 },
    JpLexEntry { hira: "のみ", surface: "飲み", pos: JpPos::VerbStem, score: 32 },
    JpLexEntry { hira: "いき", surface: "行き", pos: JpPos::VerbStem, score: 32 },
    JpLexEntry { hira: "よみ", surface: "読み", pos: JpPos::VerbStem, score: 32 },
    JpLexEntry { hira: "かき", surface: "書き", pos: JpPos::VerbStem, score: 32 },
    JpLexEntry { hira: "かい", surface: "買い", pos: JpPos::VerbStem, score: 32 },
    JpLexEntry { hira: "まち", surface: "待ち", pos: JpPos::VerbStem, score: 32 },
    JpLexEntry { hira: "しり", surface: "知り", pos: JpPos::VerbStem, score: 32 },
    JpLexEntry { hira: "でき", surface: "出来", pos: JpPos::VerbStem, score: 34 },
    JpLexEntry { hira: "あり", surface: "あり", pos: JpPos::VerbStem, score: 28 },
    JpLexEntry { hira: "き", surface: "来", pos: JpPos::VerbStem, score: 18 },
    JpLexEntry { hira: "み", surface: "見", pos: JpPos::VerbStem, score: 18 },
    JpLexEntry { hira: "し", surface: "し", pos: JpPos::VerbStem, score: 18 },
    // Verb Suffixes (only valid right after VerbStem)
    JpLexEntry { hira: "ませんでした", surface: "ませんでした", pos: JpPos::VerbSuffix, score: 78 },
    JpLexEntry { hira: "ましょう", surface: "ましょう", pos: JpPos::VerbSuffix, score: 54 },
    JpLexEntry { hira: "たいです", surface: "たいです", pos: JpPos::VerbSuffix, score: 54 },
    JpLexEntry { hira: "たくない", surface: "たくない", pos: JpPos::VerbSuffix, score: 54 },
    JpLexEntry { hira: "ません", surface: "ません", pos: JpPos::VerbSuffix, score: 42 },
    JpLexEntry { hira: "ました", surface: "ました", pos: JpPos::VerbSuffix, score: 42 },
    JpLexEntry { hira: "ます", surface: "ます", pos: JpPos::VerbSuffix, score: 30 },
    JpLexEntry { hira: "たい", surface: "たい", pos: JpPos::VerbSuffix, score: 28 },
    // Copulas & Sentence endings (valid after non-Start, non-VerbStem)
    JpLexEntry { hira: "でした", surface: "でした", pos: JpPos::Copula, score: 38 },
    JpLexEntry { hira: "じゃない", surface: "じゃない", pos: JpPos::Copula, score: 46 },
    JpLexEntry { hira: "です", surface: "です", pos: JpPos::Copula, score: 28 },
    // Particles (valid after non-Start, non-VerbStem; note Romaji `wa` -> `は`)
    JpLexEntry { hira: "から", surface: "から", pos: JpPos::Particle, score: 24 },
    JpLexEntry { hira: "まで", surface: "まで", pos: JpPos::Particle, score: 24 },
    JpLexEntry { hira: "けど", surface: "けど", pos: JpPos::Particle, score: 24 },
    JpLexEntry { hira: "わ", surface: "は", pos: JpPos::Particle, score: 17 },
    JpLexEntry { hira: "は", surface: "は", pos: JpPos::Particle, score: 18 },
    JpLexEntry { hira: "を", surface: "を", pos: JpPos::Particle, score: 19 },
    JpLexEntry { hira: "が", surface: "が", pos: JpPos::Particle, score: 16 },
    JpLexEntry { hira: "の", surface: "の", pos: JpPos::Particle, score: 16 },
    JpLexEntry { hira: "に", surface: "に", pos: JpPos::Particle, score: 16 },
    JpLexEntry { hira: "で", surface: "で", pos: JpPos::Particle, score: 16 },
    JpLexEntry { hira: "と", surface: "と", pos: JpPos::Particle, score: 16 },
    JpLexEntry { hira: "も", surface: "も", pos: JpPos::Particle, score: 16 },
    JpLexEntry { hira: "へ", surface: "へ", pos: JpPos::Particle, score: 15 },
    JpLexEntry { hira: "か", surface: "か", pos: JpPos::Particle, score: 15 },
    JpLexEntry { hira: "ね", surface: "ね", pos: JpPos::Particle, score: 15 },
    JpLexEntry { hira: "よ", surface: "よ", pos: JpPos::Particle, score: 15 },
];

fn can_follow(prev: JpPos, next: JpPos) -> bool {
    match next {
        JpPos::VerbSuffix => prev == JpPos::VerbStem,
        JpPos::Particle | JpPos::Copula => {
            !matches!(prev, JpPos::Start | JpPos::VerbStem)
        }
        JpPos::Content | JpPos::VerbStem | JpPos::RawKana => prev != JpPos::VerbStem,
        JpPos::Start => false,
    }
}

fn pos_idx(p: JpPos) -> usize {
    match p {
        JpPos::Start => 0,
        JpPos::Content => 1,
        JpPos::VerbStem => 2,
        JpPos::VerbSuffix => 3,
        JpPos::Particle => 4,
        JpPos::Copula => 5,
        JpPos::RawKana => 6,
    }
}

/// DP lattice segmenter turning continuous Hiragana (from Romaji) into Kanji+Kana sentence
/// and normalized Hiragana (converting particle `わ` -> `は`).
pub fn segment_japanese_sentence(hira: &str) -> Option<(String, String)> {
    if hira.chars().count() < 3 || hira.chars().any(|c| !is_kana_char(c) && c != 'ー') {
        return None;
    }
    let offsets: Vec<usize> = hira
        .char_indices()
        .map(|(b, _)| b)
        .chain(std::iter::once(hira.len()))
        .collect();
    let m = offsets.len() - 1;

    #[derive(Clone, Copy)]
    struct Cell {
        score: i32,
        prev_i: usize,
        prev_p: usize,
        surface: &'static str,
        norm_hira: &'static str,
        matched_lex: bool,
    }

    let neg_inf = i32::MIN / 4;
    let mut dp = vec![
        [Cell {
            score: neg_inf,
            prev_i: 0,
            prev_p: 0,
            surface: "",
            norm_hira: "",
            matched_lex: false,
        }; 7];
        m + 1
    ];
    dp[0][pos_idx(JpPos::Start)].score = 0;

    for i in 0..m {
        for p_prev in [
            JpPos::Start,
            JpPos::Content,
            JpPos::VerbStem,
            JpPos::VerbSuffix,
            JpPos::Particle,
            JpPos::Copula,
            JpPos::RawKana,
        ] {
            let base = dp[i][pos_idx(p_prev)];
            if base.score <= neg_inf / 2 {
                continue;
            }
            let tail = &hira[offsets[i]..];

            for entry in JP_LEXICON {
                if !can_follow(p_prev, entry.pos) || !tail.starts_with(entry.hira) {
                    continue;
                }
                let end_byte = offsets[i] + entry.hira.len();
                let Ok(j) = offsets[i + 1..].binary_search(&end_byte) else {
                    continue;
                };
                let next_i = i + 1 + j;
                let ns = base.score + entry.score;
                let dst = &mut dp[next_i][pos_idx(entry.pos)];
                if ns > dst.score {
                    let norm_h = if entry.pos == JpPos::Particle && entry.surface == "は" {
                        "は"
                    } else {
                        entry.hira
                    };
                    *dst = Cell {
                        score: ns,
                        prev_i: i,
                        prev_p: pos_idx(p_prev),
                        surface: entry.surface,
                        norm_hira: norm_h,
                        matched_lex: true,
                    };
                }
            }

            if can_follow(p_prev, JpPos::RawKana) {
                let ns = base.score + 2;
                let dst = &mut dp[i + 1][pos_idx(JpPos::RawKana)];
                if ns > dst.score {
                    *dst = Cell {
                        score: ns,
                        prev_i: i,
                        prev_p: pos_idx(p_prev),
                        surface: "",
                        norm_hira: "",
                        matched_lex: base.matched_lex,
                    };
                }
            }
        }
    }

    let mut best_p = None;
    let mut best_score = neg_inf;
    for p_end in [
        JpPos::Content,
        JpPos::VerbSuffix,
        JpPos::Particle,
        JpPos::Copula,
        JpPos::RawKana,
    ] {
        let c = dp[m][pos_idx(p_end)];
        if c.matched_lex && c.score > best_score {
            best_score = c.score;
            best_p = Some(pos_idx(p_end));
        }
    }

    let mut cur_p = best_p?;
    let mut cur_i = m;
    let mut surf_parts: Vec<&str> = Vec::new();
    let mut hira_parts: Vec<&str> = Vec::new();

    while cur_i > 0 {
        let cell = dp[cur_i][cur_p];
        if cell.surface.is_empty() {
            let ch_slice = &hira[offsets[cell.prev_i]..offsets[cur_i]];
            surf_parts.push(ch_slice);
            hira_parts.push(ch_slice);
        } else {
            surf_parts.push(cell.surface);
            hira_parts.push(cell.norm_hira);
        }
        cur_i = cell.prev_i;
        cur_p = cell.prev_p;
    }
    surf_parts.reverse();
    hira_parts.reverse();

    let surface: String = surf_parts.concat();
    let norm_hira: String = hira_parts.concat();
    if surface == hira && norm_hira == hira {
        return None;
    }
    Some((surface, norm_hira))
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
    let mut push_uniq = |s: String| {
        if !s.is_empty() && !out.contains(&s) && out.len() < limit {
            out.push(s);
        }
    };

    for &c in kanji_candidates_for_hiragana(&hira) {
        push_uniq(c.to_string());
    }
    if let Some((seg_surface, seg_hira)) = segment_japanese_sentence(&hira) {
        push_uniq(seg_surface);
        push_uniq(seg_hira);
    }
    push_uniq(hira.clone());
    let kata = hiragana_to_katakana(&hira);
    push_uniq(kata);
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

/// Returns true for short Japanese particles/endings when context is already Japanese.
pub fn is_contextual_japanese_particle(raw_low: &str) -> bool {
    matches!(
        raw_low,
        "wa" | "wo"
            | "no"
            | "to"
            | "ni"
            | "de"
            | "ga"
            | "mo"
            | "ka"
            | "ne"
            | "yo"
            | "he"
            | "desu"
            | "deshita"
            | "masu"
            | "masen"
            | "mashita"
    )
}
