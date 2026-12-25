<p align="center">
  <img src="data/icons/cedryu-type-logo.png" width="96" alt="Cedryu Type Icon" />
</p>

<h1 align="center">Cedryu Type</h1>

<p align="center">
  A zero-Shift hybrid Zhuyin (Bopomofo) & English input method engine for <b>Fcitx 5</b>, written in <b>Rust</b> and C++.
</p>

## Features
- **Zero-Shift Auto Switching (10,000+ English Words)**: Embedded frequency-ranked English dictionary with phonotactic Zhuyin filtering on standard US QWERTY (`KB_DEFAULT`).
- **Sentence Composition & Candidates**: Full sentence input, cursor editing (`←` / `→`), and candidate paging (`↓` + `1–9`) powered by `libchewing`.
- **Autocomplete & Custom Snippets**: Type an English prefix (e.g. `pyth`) or snippet trigger (e.g. `sig`) and press `Tab` to complete/expand, or `↓` + `1–9` to choose. Customize `~/.config/cedryu-type/snippets.tsv`.
- **Feedback Learning**: Press `Tab` on ambiguous words to flip language and save personal preferences in `~/.config/cedryu-type/user_prefs.tsv`.
- **Native Fcitx 5 Config GUI**: Configure all options directly inside `fcitx5-configtool`.
- **Quick Full-Width Punctuation**: `Ctrl + , . ; : ? ! ' [ ] { } ( )`

## Prerequisites

Install **Rust** via [rustup](https://rustup.rs/) (or your distro package) and system dependencies:

### Debian / Ubuntu / Linux Mint
~~~bash
sudo apt update
sudo apt install -y build-essential pkg-config fcitx5 fcitx5-configtool \
    libfcitx5core-dev libfcitx5config-dev libfcitx5utils-dev libchewing3-dev
~~~

### Arch Linux / Manjaro / EndeavourOS
~~~bash
sudo pacman -S --needed base-devel pkgconf fcitx5 fcitx5-configtool libchewing
~~~

### Fedora
~~~bash
sudo dnf install -y gcc-c++ pkgconf-pkg-config fcitx5 fcitx5-configtool \
    fcitx5-devel libchewing-devel
~~~

### openSUSE (Tumbleweed / Leap)
~~~bash
sudo zypper install -y gcc-c++ pkg-config fcitx5 fcitx5-configtool \
    fcitx5-devel libchewing-devel
~~~

## Build & Install

~~~bash
./build_and_install.sh
~~~

Open `fcitx5-configtool`, add **Cedryu Type**, and click the gear icon to customize settings.

### Uninstall
~~~bash
./build_and_install.sh --uninstall
~~~

## License
Licensed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`).
The embedded English word frequency list is derived from `google-10000-english` (MIT License).
