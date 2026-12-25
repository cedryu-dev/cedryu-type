<p align="center">
  <img src="data/icons/cedryu-type-logo.png" width="96" alt="Cedryu Type Icon" />
</p>

<h1 align="center">Cedryu Type</h1>

<p align="center">
  A zero-Shift smart Zhuyin (Bopomofo) & English input method engine for <b>Fcitx 5</b>, written in <b>Rust</b> and C++.
</p>

## Quick Install (All Major Linux Distros)

Automatically installs dependencies (Debian / Ubuntu / Mint / Arch / Fedora / openSUSE), builds from source, adds **Cedryu Type** to Fcitx 5, and restarts the input method:

~~~bash
curl -fsSL https://raw.githubusercontent.com/cedryu-dev/cedryu-type/main/install.sh | bash
~~~

Press **`Ctrl + Space`** to start typing immediately.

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
- **Zero-Shift Auto Switching (10,000+ English Words)**: Context-aware language momentum with seamless Chinese ↔ English transitions on standard US QWERTY (`KB_DEFAULT`).
- **Smart Typo Correction & Autocomplete**: Real-time Damerau-Levenshtein typo fixes (`pyhton` → `python`) and prefix completions via `Tab`.
- **Personal Vocabulary & Feedback Learning**: Automatically learns custom English words (`user_words.tsv`) and remembers `Tab` language flips (`user_prefs.tsv`).
- **Arrow-Key Candidate Navigation**: Full arrow-key selection with auto-paging for both Zhuyin and English/snippet suggestions (`↓`, `←/→/↑/↓`, `Enter`/`Space`, `1–9`).
- **Smart Technical Literal Protection**: Preserves URLs, paths, emails, versions, and hyphenated terms (`gpt-4`, `v0.3.1`, `cedryu-type`).
- **Native Bilingual GUI Config**: Toggle auto-switch, autocomplete, typo correction, auto ZH/EN spacing, quick punctuation (`Ctrl + , . ; : ? ! ' [ ]`), and page size in `fcitx5-configtool`.

## Manual Build (For Packagers)

~~~bash
./build_and_install.sh
# Stage install: DESTDIR=/path/to/pkg ./build_and_install.sh
# Uninstall:     ./build_and_install.sh --uninstall
~~~

## License
Licensed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`).
The embedded English word frequency list is derived from `google-10000-english` (MIT License).
