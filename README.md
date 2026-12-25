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

<!-- cedryu-windows-install:start -->
### Windows（早期預覽版 / Early Preview）

> **狀態說明**：Windows 原生 TSF 輸入法目前已提供可用安裝檔，但尚未經過大量實機驗證，屬於早期預覽階段。Winget 套件清單目前仍在 `microsoft/winget-pkgs` 排隊審核中（尚未開放 `winget install`），現階段請直接下載安裝檔。

#### 方式一：直接下載安裝檔
1. 前往 [v0.5.1 Release 頁面](https://github.com/cedryu-dev/cedryu-type/releases/tag/v0.5.1) 下載 **`cedryu-type-setup-x64.exe`**（支援 Windows 10 / 11 64 位元；安裝至 `C:\Program Files\CedryuType\` 並自動註冊繁體中文輸入法）。
2. 預期 SHA-256：`CA40794E7E977589C7CF2D45A0A4DA9C3A077C81B6FEA91F3DEE11F5F35A545D`
3. 雙擊執行安裝檔。因為本開源安裝檔尚未進行程式碼簽章，若出現 **「Windows 已保護您的電腦」**（SmartScreen）提示，請先確認來源為官方 GitHub Release（並核對上方 SHA-256），再點選 **「其他資訊」→「仍要執行」**。
4. 安裝完成後，若語言列沒有立即出現 **Cedryu Type**，請重開應用程式，或登出後重新登入 Windows。

#### 方式二：使用 PowerShell 下載並核對雜湊值
```powershell
$out = "$env:TEMP\cedryu-type-setup-x64.exe"
Invoke-WebRequest "[https://github.com/cedryu-dev/cedryu-type/releases/download/v0.5.1/cedryu-type-setup-x64.exe](https://github.com/cedryu-dev/cedryu-type/releases/download/v0.5.1/cedryu-type-setup-x64.exe)" -OutFile $out
Get-FileHash $out -Algorithm SHA256
# 預期 SHA-256：CA40794E7E977589C7CF2D45A0A4DA9C3A077C81B6FEA91F3DEE11F5F35A545D
Start-Process $out -Verb RunAs -Wait
```

#### 疑難排解與解除安裝
- **找不到 DLL 或無法啟動輸入法**：請先安裝微軟官方 [Visual C++ v14 可轉散發套件 (x64)](https://aka.ms/vc14/vc_redist.x64.exe)（含 x64 與 ARM64 執行檔），再重開應用程式。
- **問題回報**：歡迎至 [GitHub Issues](https://github.com/cedryu-dev/cedryu-type/issues) 回報並附上 Windows 版本與發生問題的應用程式名稱。
- **解除安裝**：開啟 Windows **設定 → 應用程式 → 已安裝的應用程式**，移除 **Cedryu Type**。
- **授權說明**：本專案採 `GPL-3.0-or-later`，安裝目錄內附帶 `LICENSE`、`THIRD_PARTY_NOTICES.md` 與 `LICENSES\LGPL-2.1.txt`。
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
