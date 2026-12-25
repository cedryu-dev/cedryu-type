# Cedryu Type on Windows

Cedryu Type shares a single **Rust core (`cedryu_core`)** across Linux and Windows.
All smart switching, 10k+ English dictionary, typo correction, snippets, calculator,
date helpers, and user learning live in `src/lib.rs`.

## Pre-built Bundle (No Visual Studio Needed)

Every push to `main` builds and tests `cedryu-type-windows-x64.zip` on GitHub Actions
(and every `v*` tag attaches it to GitHub Releases). The zip contains:
- `cedryu_core.dll` & `cedryu_core.dll.lib`
- `chewing.dll` & `chewing_data/` (pre-compiled libchewing dictionary files)
- `cedryu_core.h` & `cedryu_core_loader.hpp`

## Shared User Data Paths
- **Linux**: `~/.config/cedryu-type/` (`snippets.tsv`, `user_words.tsv`, `user_prefs.tsv`)
- **Windows**: `%APPDATA%\cedryu-type\` (same UTF-8 TSV files; `\r\n` and `\n` both supported)

## Local Build on Windows (Optional)

~~~powershell
$env:CHEWING_LIB_DIR  = "C:\path\to\libchewing\lib"
$env:CHEWING_DLL_PATH = "C:\path\to\libchewing\bin\chewing.dll"
.\windows\build_windows.ps1
~~~
