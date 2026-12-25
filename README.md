<p align="center">
  <img src="data/icons/fcitx-cedryu-type.svg" width="96" alt="Cedryu Type Icon" />
</p>

<h1 align="center">Cedryu Type</h1>

<p align="center">
  A zero-Shift hybrid Zhuyin (Bopomofo) & English input method engine for <b>Fcitx 5</b>, written in <b>Rust</b> and C++.
</p>

## Features
- **Zero-Shift Auto Switching**: Automatically detects English words while typing Zhuyin on a standard US QWERTY keyboard (`KB_DEFAULT`).
- **Sentence Composition & Candidates**: Powered by `libchewing` (compatible with 0.4–0.13+) for full sentence input, cursor editing (`←` / `→`), and candidate selection (`↓` + `1–9`).
- **Feedback Learning**: Press `Tab` to flip language prediction and save personal preferences to `~/.config/cedryu-type/user_prefs.tsv`.
- **Quick Full-Width Punctuation**: `Ctrl + , . ; : ? ! ' [ ] { } ( )`

## Prerequisites

Install **Rust** via [rustup](https://rustup.rs/) (or your distro package) and the system dependencies for your Linux distribution:

### Debian / Ubuntu / Linux Mint
~~~bash
sudo apt update
sudo apt install -y build-essential pkg-config fcitx5 fcitx5-configtool \
    libfcitx5core-dev libfcitx5utils-dev libchewing3-dev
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

Then open `fcitx5-configtool`, add **Cedryu Type** to your active input methods, and switch with `Ctrl + Space`.

### Uninstall
~~~bash
./build_and_install.sh --uninstall
~~~

## License
Licensed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`).
