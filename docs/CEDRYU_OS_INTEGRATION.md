# Cedryu OS 整合與 `systemd-sysext` 打包規範

本文件說明 **Cedryu Type**（Fcitx 5 模組）作為 **Cedryu OS**（不可變底座，Layer 4 預設輸入法，Wayland `text-input-v3` + `labwc` / `niri`）整合時的命名隔離、唯讀 RootFS 適配、`.raw` 打包結構、`/home noexec` 規範與外部設定同步接口。

---

## 1. 控制指令命名與不可變系統偵測

### 指令隔離（避免與系統 `cedryu-ctl` 撞名）
* Cedryu Type 的管理指令統一命名為 **`cedryu-type-ctl`**（安裝於 `/usr/bin/cedryu-type-ctl`）。
* **`build_and_install.sh`**（供發行版與 `.raw` 打包使用）：**絕不建立** `cedryu-ctl` 軟連結。
* **`install.sh`**（供一般 Linux 發行版獨立安裝使用）：僅在 `/etc/cedryu/cedryu.toml` **不存在**，且目標路徑未被其他系統程式佔用時，才建立相容軟連結 `/usr/bin/cedryu-ctl -> cedryu-type-ctl`。
* **`cedryu-settings`**：一律直接呼叫 `cedryu-type-ctl enable`，不 fallback 至 `cedryu-ctl`。

### 不可變系統偵測行為
`cedryu-type-ctl` 在啟動時透過 `is_immutable_system()` 判斷環境：
1. `/etc/cedryu/cedryu.toml` 存在，**或**
2. `/usr`（或其所屬掛載點）為唯讀掛載（`ro`）。

判定為不可變系統時：
* 互動選單與 `--help` 自動隱藏 `update` 與 `uninstall`。
* 手動執行 `cedryu-type-ctl update` 或 `cedryu-type-ctl uninstall` 會直接以非零狀態碼退出，並提示改用 Cedryu OS 系統模組管理器（`cedryu-ctl`）操作。
* 使用者層級指令（`gui`、`enable`、`snippets`、`words`、`doctor`、`reset-learning`）維持正常可用。

---

## 2. `systemd-sysext`（`.raw`）打包規範

### 建置與暫存安裝
透過 `DESTDIR`、`PREFIX` 與 `LIBDIR` 將產物乾淨安裝至暫存根目錄（執行過程不觸碰宿主機 `/usr`，也不執行 `sudo`、`gtk-update-icon-cache` 或重啟 `fcitx5`）：

```bash
# 依目標架構／發行版調整 LIBDIR（如 /usr/lib、/usr/lib64 或 /usr/lib/x86_64-linux-gnu）
DESTDIR=/tmp/cedryu-type-sysext PREFIX=/usr LIBDIR=/usr/lib ./build_and_install.sh
```

### 映像檔案樹清單（`$DESTDIR/usr/...`）

| 路徑 | 說明 |
| :--- | :--- |
| `${LIBDIR}/fcitx5/cedryu_type.so` | Fcitx 5 核心模組（已於編譯期透過 `include_str!` 靜態內嵌 `data/en_words.txt`，執行期不依賴外部詞庫檔） |
| `/usr/share/fcitx5/addon/cedryu_type.conf` | Fcitx 5 Addon 描述檔 |
| `/usr/share/fcitx5/inputmethod/cedryu-type.conf` | Fcitx 5 輸入法項目定義 |
| `/usr/bin/cedryu-type-ctl` | 管理與診斷 CLI |
| `/usr/bin/cedryu-settings` | GTK4 / GTK3 圖形設定視窗 |
| `/usr/share/applications/cedryu-type-settings.desktop` | 桌面應用程式啟動項目 |
| `/usr/share/icons/hicolor/scalable/apps/fcitx-cedryu-type.svg` | 輸入法與應用程式圖示 |
| `/usr/share/icons/hicolor/scalable/apps/org.fcitx.Fcitx5.fcitx-cedryu-type.svg` | Fcitx 5 狀態列相容圖示 |
| `/usr/share/licenses/cedryu-type/LICENSE` | 主授權（GPL-3.0-or-later） |
| `/usr/share/licenses/cedryu-type/THIRD_PARTY_NOTICES.md` | 第三方元件與詞庫授權聲明 |
| `/usr/share/licenses/cedryu-type/LGPL-2.1.txt` | libchewing 相容授權全文 |

### 補齊 `extension-release` 並封裝 `.raw`
封裝 SquashFS／EROFS 映像前，必須補上 `systemd-sysext` 識別檔：

```bash
install -Dm644 /dev/stdin \
  /tmp/cedryu-type-sysext/usr/lib/extension-release.d/extension-release.cedryu-type <<'REL'
ID=cedryu
VERSION_ID=0.1.0
REL

# 若需跨版本通用，可改用 ID=_any
mksquashfs /tmp/cedryu-type-sysext cedryu-type.raw -noappend -comp zstd
```

> **執行期唯讀保證**：`cedryu_type.so`、`cedryu-settings` 與 `cedryu-type-ctl` 在執行期絕不寫入 `/usr`。

---

## 3. 外部設定接口（`cedryu.toml` ↔ Fcitx 5 與 `cedryu undo`）

### 檔案路徑與寫入規範
* **設定檔路徑**：`${XDG_CONFIG_HOME:-$HOME/.config}/fcitx5/conf/cedryu_type.conf`
* **檔案格式**：UTF-8 扁平 `Key=Value` INI（無 `[Section]` 標頭）。
* **原子寫入與回滾**：建議由 `cedryu-ctl` 先備份原檔進 `cedryu undo` 快照，再以同目錄暫存檔 + 原子 `rename` 替換。
* **熱重載**：寫入完成後執行 `fcitx5-remote -r`，觸發 `CedryuEngine::reloadConfig()` 重新載入設定並同步至 Rust 核心（`cedryu_set_config`）與使用者詞庫（`cedryu_reload_user_data`）。

### 設定鍵值對照表

| Fcitx 5 鍵名（`cedryu_type.conf`） | 型別與允許值 | 預設值 | 說明 | 對應 `cedryu.toml` 建議鍵名 |
| :--- | :--- | :--- | :--- | :--- |
| `LanguageMode` | Enum：`Trilingual` / `Bilingual`（區分大小寫） | `Trilingual` | 三語（中／英／日）或雙語（中／英） | `language_mode` |
| `VerticalCandidateList` | Bool：`True` / `False` | `True` | 直式候選字視窗 | `vertical_candidate_list` |
| `AutoSwitchEnglish` | Bool：`True` / `False` | `True` | 免按 Shift 自動切換英文 | `auto_switch` |
| `EnableAutocomplete` | Bool：`True` / `False` | `True` | 英文自動補全與快捷詞（Tab） | `autocomplete` |
| `EnableTypoCorrection` | Bool：`True` / `False` | `True` | 英文拼字自動糾錯（Tab） | `typo_correction` |
| `SmartPunctuation` | Bool：`True` / `False` | `True` | 中文語境自動全形標點 | `smart_punctuation` |
| `SmartHelpers` | Bool：`True` / `False` | `True` | 智慧日期時間與 `=` 算式計算 | `smart_helpers` |
| `AutoSpaceZhEn` | Bool：`True` / `False` | `False` | 中英混排自動補空白（盤古之白） | `auto_spacing` |
| `EnableQuickPunctuation` | Bool：`True` / `False` | `True` | `Ctrl` + 符號快速全形標點 | `quick_punctuation` |
| `CandidatePageSize` | Int：`5`–`9` | `9` | 每頁候選字數 | `page_size` |
| `FeedbackThreshold` | Int：`1`–`5` | `2` | Tab 記憶學習門檻 | `feedback_threshold` |

> `OpenSettingsApp` 為 Fcitx 5 UI 專用的 `fcitx::ExternalOption` 按鈕，不寫入 INI，同步層請忽略。

`cedryu_type.conf` 範例：

```ini
LanguageMode=Trilingual
VerticalCandidateList=True
AutoSwitchEnglish=True
EnableAutocomplete=True
EnableTypoCorrection=True
SmartPunctuation=True
SmartHelpers=True
AutoSpaceZhEn=False
EnableQuickPunctuation=True
CandidatePageSize=9
FeedbackThreshold=2
```

---

## 4. `/home noexec` 相容性與使用者純資料清單

所有執行期使用者資料皆為純 UTF-8 文字檔，位於 `${XDG_CONFIG_HOME:-$HOME/.config}/cedryu-type/`，完全不包含可執行檔或腳本：

| 檔案路徑 | 用途 | 備註 |
| :--- | :--- | :--- |
| `~/.config/cedryu-type/snippets.tsv` | 自訂快捷詞庫（`觸發詞<Tab>展開內容`） | 修改後 `fcitx5-remote -r` 即時生效 |
| `~/.config/cedryu-type/user_words.tsv` | 個人學習英文詞彙 | 純資料；自動學習與手動編輯共用 |
| `~/.config/cedryu-type/user_phrases.tsv` | 個人學習短語紀錄 | 純資料 |
| `~/.config/cedryu-type/user_prefs.tsv` | Tab 語言翻轉習慣計數 | 純資料 |
| `~/.config/cedryu-type/user_style.tsv` | 個人語氣指紋匿名統計 | 僅存統計計數，不保存原文 |

所有外部程序呼叫（`cedryu-settings`、`fcitx5-configtool`、`xdg-open`、`wl-paste`／`xclip`／`xsel`）皆嚴格透過系統 `PATH`（`/usr/bin`）解析，完整相容 `/home` 掛載 `noexec,nosuid,nodev`。
