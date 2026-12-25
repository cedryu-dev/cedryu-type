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

## Built-in English word list (`data/en_words.txt`)
- **Base upstream source:** `google-10000-english.txt` from https://github.com/first20hours/google-10000-english (edited/cleanup by Josh Kaufman), derived from Peter Norvig's compilation of frequent English words from the Google Web Trillion Word Corpus (Thorsten Brants and Alex Franz), distributed by the Linguistic Data Consortium (LDC).
- **Local modifications:** Developer/technical abbreviations and terms (e.g., `ai`, `api`, `cli`, `docker`, `ctrl`, etc.) were prepended/merged and the list was filtered to 9,938 entries.
- **License & restriction notice:** Per the upstream `LICENSE.md` of `first20hours/google-10000-english`, educational and personal/research use is permitted under the LDC license, Peter Norvig's MIT license for his contributions, and US fair use doctrine; upstream does **not** recommend commercial use of this dataset without licensing it from the Linguistic Data Consortium.
  - This notice applies specifically to `data/en_words.txt`; downstream users redistributing Cedryu Type commercially should verify compliance or replace `data/en_words.txt` with a separately licensed or public-domain word list.
