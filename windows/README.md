# Cedryu Type on Windows

Cedryu Type shares a single **Rust core (`cedryu_core`)** across Linux and Windows.
All smart switching, 10k+ English dictionary, typo correction, snippets, calculator,
date helpers, and user learning live in `src/lib.rs`.

## Shared User Data Paths
- **Linux**: `~/.config/cedryu-type/` (`snippets.tsv`, `user_words.tsv`, `user_prefs.tsv`)
- **Windows**: `%APPDATA%\cedryu-type\` (same UTF-8 TSV files; `\r\n` and `\n` both supported)

## Building the Shared Core DLL on Windows

1. Install **Visual Studio Build Tools** (Desktop development with C++) and **Rust** (`x86_64-pc-windows-msvc`).
2. Prepare `libchewing` (`chewing.lib`, `chewing.dll`, and its dictionary files).
3. Run in PowerShell:

~~~powershell
$env:CHEWING_LIB_DIR  = "C:\path\to\libchewing\lib"
$env:CHEWING_DLL_PATH = "C:\path\to\libchewing\bin\chewing.dll"
.\windows\build_windows.ps1
~~~

Outputs are placed in `windows\dist\`:
- `cedryu_core.dll` & `cedryu_core.dll.lib`
- `cedryu_core.h` & `cedryu_core_loader.hpp`

At runtime, set `CHEWING_PATH` to the directory holding the `libchewing` dictionary files
(and place `chewing.dll` next to `cedryu_core.dll`).

## Windows Frontend (TSF)

Windows does not use Fcitx 5. A native Windows input method requires a **Text Services
Framework (TSF)** COM DLL implementing:
- `ITfTextInputProcessor` / `ITfTextInputProcessorEx` (activate / deactivate & language bar registration)
- `ITfKeyEventSink` (forward keys to `cedryu::win::CoreDll::process_key`)
- Composition & candidate UI window (render `KeyResult::preedit_text` and vertical `KeyResult::candidates`)

`windows/cedryu_core_loader.hpp` already handles `LoadLibraryW`, Win32 `VK_*` key mapping,
UTF-8 ↔ UTF-16 conversion, and allocator-safe memory freeing (`output_free`).
