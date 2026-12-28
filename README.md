<p align="center">
  <img src="data/icons/cedryu-type-logo.png" width="96" alt="Cedryu Type Icon" />
</p>

<h1 align="center">Cedryu Type</h1>

<p align="center">
  A zero-Shift smart Zhuyin (Bopomofo), English & Japanese Romaji input method engine for <b>Fcitx 5</b> and <b>Windows (TSF)</b>, written in <b>Rust</b> and C++.
</p>

<p align="center">
  <b>English</b> | <a href="README.zh-TW.md">繁體中文</a>
</p>

## Quick Install (All Major Linux Distros)

Automatically installs dependencies (Debian / Ubuntu / Mint / Arch / Fedora / openSUSE), builds from source, adds **Cedryu Type** to Fcitx 5, and restarts the input method:

~~~bash
curl -fsSL https://raw.githubusercontent.com/cedryu-dev/cedryu-type/main/install.sh | bash
~~~

Press **`Ctrl + Space`** to start typing immediately.

<!-- cedryu-windows-install:start -->
### Windows (Early Preview)

> **Status**: A native Windows TSF input method installer is available as an early preview and has not yet undergone extensive real-device testing. The Winget package manifest is currently awaiting review in `microsoft/winget-pkgs` (`winget install` is not yet available), so please install directly from GitHub Releases in the meantime.

#### Option 1: Direct Installer Download
1. Download **`cedryu-type-setup-x64.exe`** from the [v0.8.0 Release page](https://github.com/cedryu-dev/cedryu-type/releases/tag/v0.8.0) (Windows 10 / 11, 64-bit; installs to `C:\Program Files\CedryuType\` and automatically registers the Traditional Chinese TSF profile).
2. Expected SHA-256: `EB3A35A2C690F5F8CF7D9DBA195E3CF53736304C9D799ECF6DF334E964CA8096`
3. Run the installer. Because this open-source build is not yet code-signed, Windows SmartScreen may display **"Windows protected your PC."** Verify the file came from the official GitHub Release (and match the SHA-256 above), then click **More info → Run anyway**.
4. If **Cedryu Type** does not appear in the language bar right away, restart your target application or sign out and back in to Windows.

#### Option 2: Download & Verify via PowerShell
```powershell
$out = "$env:TEMP\cedryu-type-setup-x64.exe"
Invoke-WebRequest "https://github.com/cedryu-dev/cedryu-type/releases/download/v0.8.0/cedryu-type-setup-x64.exe" -OutFile $out
Get-FileHash $out -Algorithm SHA256
# Expected SHA-256: EB3A35A2C690F5F8CF7D9DBA195E3CF53736304C9D799ECF6DF334E964CA8096
Start-Process $out -Verb RunAs -Wait
```

#### Troubleshooting & Uninstall
- **Missing DLL / IME fails to load**: Install the latest official [Microsoft Visual C++ v14 Redistributable (x64)](https://aka.ms/vc14/vc_redist.x64.exe) (includes both x64 and ARM64 binaries), then restart your app.
- **Feedback**: Report candidate window positioning, high-DPI rendering, or compatibility issues on [GitHub Issues](https://github.com/cedryu-dev/cedryu-type/issues) with your Windows version and the affected app name.
- **Uninstall**: Open Windows **Settings → Apps → Installed apps** and remove **Cedryu Type** to cleanly remove files and unregister the TSF profile.
- **Licensing**: Licensed under `GPL-3.0-or-later`. Full license texts and third-party notices (`LICENSE`, `THIRD_PARTY_NOTICES.md`, and `LICENSES\LGPL-2.1.txt`) are bundled in the installation directory.
<!-- cedryu-windows-install:end -->

## Settings & Management (`cedryu-ctl`)

Open **"Cedryu Type Settings"** from your desktop app menu, or run `cedryu-ctl` in your terminal:

| Command | Action |
| :--- | :--- |
| `cedryu-ctl` | Open interactive settings & management menu |
| `cedryu-ctl gui` | Jump straight to the `fcitx5-configtool` settings page |
| `cedryu-ctl snippets` | Edit custom shortcuts (`~/.config/cedryu-type/snippets.tsv`) with auto-reload |
| `cedryu-ctl doctor` | Verify Fcitx 5, module status, and dictionary counts |
| `cedryu-ctl update` | Update to the latest version in one step |
| `cedryu-ctl uninstall` | Cleanly uninstall Cedryu Type |

## Features
- **Zero-Shift Trilingual Auto Switching (Zhuyin / English / Japanese)**: Context-aware switching across Zhuyin, English (10,000+ words), and Japanese Romaji (auto Kana/Kanji conversion with contextual particle detection such as `wa`, `wo`, `no`, `to`, `ni`, `de`, `ga`, `mo`, `ka`, `ne`, `yo`, `desu`, `masu`) on standard US QWERTY (`KB_DEFAULT`).
- **Two-Layer Surrounding Text Context**: Reads text before the cursor via Fcitx 5 `surroundingText` (Linux) and TSF `ITfRange::GetText` (Windows) when not composing, falling back to session momentum so mid-sentence continuations stay accurate without disturbing preedit.
- **Japanese DP Sentence Segmentation & Phrase Isolation**: Converts continuous Romaji sentences and verb conjugations (`watashiwagakuseidesu`, `nihongowohanasemasu`, `tabemasen`) via dynamic programming while keeping Japanese Kanji out of `user_phrases.tsv`.
- **App-Aware Weighting & Bigram Context**: Adapts short-code scoring by active app (IDEs/terminals vs. chat apps) and surrounding word pairs (e.g., English grammar locks and Chinese tech verbs followed by `git`/`api`/`vm`).
- **Bidirectional Splitting & Toneless Multi-Syllable Zhuyin**: Splits glued Zhuyin+English / English+Zhuyin tokens (`vu.bug`, `d9api`, `hellosu`) and predicts 2–3 syllable Zhuyin phrases when first-tone spaces are missed (`rupwu0`, `d9g3`).
- **Backspace-Retype Behavioral Learning**: Automatically adapts per-token trilingual preferences when you backspace a recent commit and retype it in another language.
- **Interactive Assistant Bubble & Upgraded Settings UI**: Click the vector robot icon on the candidate bar (or press `Ctrl + /` / `` ` ``) to open a 4-tab bubble (`Quick` / `Tools` / `Snippets` / `Symbols`) with date math, OS-CSPRNG UUID/password generators, safe clipboard URL tracking-param cleanup & Markdown formatting, `{clipboard}` snippet expansion, and toast feedback—plus a Per-Monitor DPI v2 Windows settings window with dark theme sync and an interactive guide/sandbox tab (`--guide`).
- **Offline AI-Like Tone Polish, Style Mimic & Built-In Updater**: Adds a dedicated 5th `Polish` tab in the assistant bubble (Style Mimic using anonymous local `user_style.tsv` fingerprints, Business Polite, Warm Friendly, Concise Bullets, Casual Social, and English Pro), smarter IDE comment & sentence-boundary judgment, a redesigned Fluent-sidebar Windows Settings Center, and a zero-dependency HTTPS + BCrypt SHA-256 updater (strictly isolated from `cedryu_tsf.dll`).
- **Smart Typo Correction & Autocomplete**: Real-time Damerau-Levenshtein typo fixes (`pyhton` → `python`) and prefix completions via `Tab`.
- **Personal Vocabulary & Feedback Learning**: Automatically learns custom English words (`user_words.tsv`) and remembers `Tab` language flips (`user_prefs.tsv`).
- **Arrow-Key Candidate Navigation**: Full arrow-key selection with auto-paging for both Zhuyin and English/snippet suggestions (`↓`, `←/→/↑/↓`, `Enter`/`Space`, `1–9`).
- **Smart Technical Literal Protection**: Preserves URLs, paths, emails, versions, and hyphenated terms (`gpt-4`, `v0.3.1`, `cedryu-type`).
- **Native Bilingual GUI Config**: Toggle auto-switch, autocomplete, typo correction, auto ZH/EN spacing, quick punctuation (`Ctrl + , . ; : ? ! ' [ ]` — fixed for Windows TSF and Linux Chromium/Electron), and page size in `fcitx5-configtool`.
- **Windows TSF Modern UI & Gaming Compatibility**: Includes a Windows 11 Acrylic rounded candidate window, standalone settings GUI (`cedryu-settings.exe`), `Shift` mode toggle, and gaming WASD pass-through handling.

## Manual Build (For Packagers)

~~~bash
./build_and_install.sh
# Stage install: DESTDIR=/path/to/pkg ./build_and_install.sh
# Uninstall:     ./build_and_install.sh --uninstall
~~~

## License
Licensed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`); see [LICENSE](LICENSE).
For bundled third-party components (`libchewing`, `libchewing-data`, and the derived `data/en_words.txt` word list based on `google-10000-english`, including upstream usage restrictions), see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
