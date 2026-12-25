# Third-Party Notices

Cedryu Type itself is licensed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)**. See `LICENSE` in this directory for the full license text.

This distribution includes or dynamically links the following third-party components:

## libchewing (v0.11.0)
- **Website:** https://chewing.im/
- **Source code:** https://codeberg.org/chewing/libchewing
- **Linkage on Windows:** Dynamically linked as `chewing-msvc.dll` (unmodified)
- **License:** GNU Lesser General Public License v2.1 or later (`LGPL-2.1-or-later`), with the following upstream exceptions noted in `libchewing`'s README:
  - `thirdparty/sqlite-amalgamation`: SQLite3 source code, public domain (https://www.sqlite.org/copyright.html)
  - `cmake/FindCurses.cmake`: Modified from CMake source, BSD 3-Clause license
- **Rust dependencies:** If built with the Rust implementation of `libchewing`, bundled crate notices (such as `MIT` / `Apache-2.0`) follow upstream `libchewing` Cargo metadata.
- **Full LGPL-2.1 text:** See `LICENSES/LGPL-2.1.txt`.

You may replace `chewing-msvc.dll` with a compatible modified version built from the `libchewing` source code in accordance with the terms of LGPL-2.1.

## libchewing-data (dictionary files under `chewing_data/`)
- **Source code:** https://codeberg.org/chewing/libchewing-data
- **Note:** Bundled dictionary files are built from the `libchewing-data` snapshot packaged with `libchewing` v0.11.0. Refer to the upstream `COPYING` / `README` files in that repository for the exact terms and dictionary references of the snapshot used.

## Built-in English word list / other bundled assets
- TODO: Confirm and document the source and license of any built-in English dictionary or word frequency files bundled in `src/` before final public distribution.
