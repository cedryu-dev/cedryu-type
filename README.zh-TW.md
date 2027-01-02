<p align="center">
  <img src="data/icons/cedryu-type-logo.png" width="96" alt="Cedryu Type 圖示" />
</p>

<h1 align="center">Cedryu Type</h1>

<p align="center">
  免按 Shift 的智慧注音、英文與日文羅馬字三語輸入法引擎，支援 <b>Fcitx 5</b> 與 <b>Windows (TSF)</b>，以 <b>Rust</b> 與 C++ 打造。
</p>

<p align="center">
  <a href="README.md">English</a> | <b>繁體中文</b>
</p>

## 快速安裝（各大 Linux 發行版）

自動安裝相依套件（Debian / Ubuntu / Mint / Arch / Fedora / openSUSE）、從原始碼編譯、將 **Cedryu Type** 加入 Fcitx 5 並重啟輸入法：

~~~bash
curl -fsSL https://raw.githubusercontent.com/cedryu-dev/cedryu-type/main/install.sh | bash
~~~

按下 **`Ctrl + Space`** 即可立即開始輸入。

## Windows 安裝（早期預覽版）

> **狀態說明**：Windows 原生 TSF 輸入法目前已提供可用安裝檔，但尚未經過大量實機驗證，屬於早期預覽階段。目前已正式上架 Winget，可直接使用 `winget install Cedryu.CedryuType` 安裝（或從 GitHub Releases 下載）。

### 方式一：直接下載安裝檔
1. 前往 [v0.8.0 Release 頁面](https://github.com/cedryu-dev/cedryu-type/releases/tag/v0.8.0) 下載 **`cedryu-type-setup-x64.exe`**（支援 Windows 10 / 11 64 位元；會安裝至 `C:\Program Files\CedryuType\` 並自動註冊繁體中文輸入法）。
2. 預期 SHA-256：`EB3A35A2C690F5F8CF7D9DBA195E3CF53736304C9D799ECF6DF334E964CA8096`
3. 雙擊執行安裝檔。因為本開源安裝檔尚未進行程式碼簽章，若出現 **「Windows 已保護您的電腦」**（SmartScreen）提示，請先確認來源為官方 GitHub Release（並核對上方 SHA-256），再點選 **「其他資訊」→「仍要執行」**。
4. 安裝完成後，若語言列沒有立即出現 **Cedryu Type**，請重開要輸入文字的應用程式，或登出後重新登入 Windows。

### 方式二：使用 PowerShell 下載並核對雜湊值

~~~powershell
$out = "$env:TEMP\cedryu-type-setup-x64.exe"
Invoke-WebRequest "https://github.com/cedryu-dev/cedryu-type/releases/download/v0.8.0/cedryu-type-setup-x64.exe" -OutFile $out
Get-FileHash $out -Algorithm SHA256
# 預期 SHA-256：EB3A35A2C690F5F8CF7D9DBA195E3CF53736304C9D799ECF6DF334E964CA8096
Start-Process $out -Verb RunAs -Wait
~~~

### 疑難排解與解除安裝
- **找不到 DLL 或無法啟動輸入法**：請先安裝微軟官方 [Visual C++ v14 可轉散發套件 (x64)](https://aka.ms/vc14/vc_redist.x64.exe)（已同時包含 x64 與 ARM64 執行檔），再重開應用程式。
- **問題回報**：如遇候選字窗位置異常、高 DPI 顯示或相容性問題，歡迎至 [GitHub Issues](https://github.com/cedryu-dev/cedryu-type/issues) 回報並附上 Windows 版本與發生問題的應用程式名稱。
- **解除安裝**：開啟 Windows **設定 → 應用程式 → 已安裝的應用程式**，移除 **Cedryu Type** 即可清除檔案並取消註冊輸入法。
- **授權說明**：本專案採 `GPL-3.0-or-later`，安裝目錄內附帶 `LICENSE`、`THIRD_PARTY_NOTICES.md` 與 `LICENSES\LGPL-2.1.txt`。

## 設定與管理（`cedryu-type-ctl`）

從桌面應用程式選單開啟 **「Cedryu Type Settings」**，或在終端機執行 `cedryu-type-ctl`：

| 指令 | 功能 |
| :--- | :--- |
| `cedryu-type-ctl` | 開啟互動式設定與管理選單 |
| `cedryu-type-ctl gui` | 直接開啟 `fcitx5-configtool` 設定頁面 |
| `cedryu-type-ctl snippets` | 編輯自訂片語（`~/.config/cedryu-type/snippets.tsv`）並自動重新載入 |
| `cedryu-type-ctl doctor` | 檢查 Fcitx 5、模組狀態與字典收錄數量 |
| `cedryu-type-ctl update` | 一鍵更新至最新版本 |
| `cedryu-type-ctl uninstall` | 完整移除 Cedryu Type |

## 功能特色
- **免按 Shift 三語自動切換（注音／英文／日文）**：適用標準美式鍵盤配置（`KB_DEFAULT`），依語境自動切換注音、英文（10,000+ 單字）與日文羅馬字（自動轉假名與常用漢字，支援 `wa`、`wo`、`no`、`to`、`ni`、`de`、`ga`、`mo`、`ka`、`ne`、`yo`、`desu`、`masu` 等助詞語境判斷）。
- **兩層游標前文偵測（Surrounding Text）**：非組字期間讀取游標前文字（Linux Fcitx 5 `surroundingText`／Windows TSF `ITfRange::GetText`），若應用程式不支援則自動退回 session 記憶，句中補字更準確且不干擾 preedit。
- **日文整句連打斷詞與詞庫隔離**：內建動態規劃（DP）整句切詞與動詞活用尾綴（如 `watashiwagakuseidesu`、`nihongowohanasemasu`、`tabemasen`），並將日文漢字與中文 `user_phrases.tsv` 隔離。
- **應用程式感知與 Bigram 雙詞語境**：依前景程式（IDE／終端機 vs. 聊天軟體）與游標前文搭配詞（英文片語鎖定、中文動詞後接 `git`/`api`/`vm`）動態微調短碼權重。
- **雙向跨語言切分與漏打一聲預判**：支援中英／英中雙向黏連自動拆解（如 `vu.bug`、`d9api`、`hellosu`），並能拆解漏按一聲空白鍵的 2～3 音節連打注音（如 `rupwu0`、`d9g3`）。
- **退格重打無感學習**：短時間內按 `Backspace` 刪掉剛送出的詞並改用另一語言重打時，自動強化個人三語偏好權重。
- **互動式小助理氣泡與高畫質設定介面**：點選候選列右上角向量機器人圖示（或按 `Ctrl + /`、`` ` ``）即可展開四分頁工具氣泡（`常用`／`工具`／`快捷詞`／`符號`），內建日期計算、OS 安全亂數 UUID／16 碼密碼、安全剪貼簿網址追蹤碼清理與 Markdown 格式化、`{clipboard}` 快捷詞代入及結果提示；Windows 端並升級 Per-Monitor DPI v2 卡片式設定與互動試打教學視窗（`--guide`）。
- **離線類 AI 語氣潤飾、個人風格模仿與內建自動更新**：小助理升級為 5 分頁並新增「潤飾」分頁（支援模仿個人口癖指紋 `user_style.tsv`、商務禮貌、親切柔和、精簡條列、輕鬆社群與英文職場潤飾）；同步強化 IDE 註解區與句界動量判斷、翻新 Windows Fluent 側邊欄設定中心，並內建純 WinHTTP + BCrypt SHA-256 自動更新器（`cedryu_tsf.dll` 永遠保持 100% 離線）。
- **智慧拼字校正與自動補全**：即時 Damerau-Levenshtein 錯字修正（`pyhton` → `python`），並支援按 `Tab` 前綴補全。
- **個人詞庫與回饋學習**：自動學習自訂英文單字（`user_words.tsv`），並記住使用 `Tab` 切換語言的偏好（`user_prefs.tsv`）。
- **方向鍵選字與自動翻頁**：注音與英文／片語候選皆支援方向鍵選字與自動翻頁（`↓`、`←/→/↑/↓`、`Enter`/`Space`、`1–9`）。
- **技術字面值保護**：保留網址、路徑、電子郵件、版本號與連字號詞彙（如 `gpt-4`、`v0.3.1`、`cedryu-type`）。
- **原生雙語圖形設定介面**：可於 `fcitx5-configtool` 開關自動切換、自動補全、拼字校正、中英文自動空格、快速標點（`Ctrl + , . ; : ? ! ' [ ]`，已修正 Windows TSF 與 Linux Chromium／Electron 相容性）與每頁候選字數。
- **Windows TSF 現代化介面與遊戲相容**：內建 Win11 圓角壓克力候選窗、獨立設定程式（`cedryu-settings.exe`）、`Shift` 切換與遊戲 WASD 放行處理。

## 手動編譯（打包者適用）

~~~bash
./build_and_install.sh
# 指定暫存安裝路徑：DESTDIR=/path/to/pkg ./build_and_install.sh
# 解除安裝：        ./build_and_install.sh --uninstall
~~~

## 授權條款
本專案採 **GNU General Public License v3.0 or later**（`GPL-3.0-or-later`）授權，詳見 [LICENSE](LICENSE)。
內建第三方元件與資料（`libchewing`、`libchewing-data` 及衍生自 `google-10000-english` 的 `data/en_words.txt`，含上游使用限制說明）請參閱 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
