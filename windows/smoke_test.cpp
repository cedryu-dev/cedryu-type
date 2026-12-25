/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "cedryu_core_loader.hpp"

#include <iostream>
#include <string>

static cedryu::win::KeyResult type_ascii(const cedryu::win::CoreDll &dll,
                                         CedryuSession *s,
                                         const std::string &keys) {
    cedryu::win::KeyResult last;
    for (unsigned char c : keys) {
        last = dll.process_key(s, CEDRYU_KEY_CHAR, static_cast<uint32_t>(c), false);
    }
    return last;
}

int wmain(int argc, wchar_t **argv) {
    std::wstring dll_path = (argc > 1) ? argv[1] : L"cedryu_core.dll";
    cedryu::win::CoreDll dll;
    if (!dll.load(dll_path)) {
        std::cerr << "FAIL: could not load cedryu_core.dll (err=" << GetLastError() << ")\n";
        return 1;
    }

    CedryuSession *s = dll.new_session();
    if (!s) {
        std::cerr << "FAIL: cedryu_session_new returned null\n";
        return 2;
    }

    // 1. 測試智慧計算機 (=128*4 + Tab -> 512)
    type_ascii(dll, s, "=128*4");
    auto r1 = dll.process_key(s, CEDRYU_KEY_TAB, 0, false);
    if (r1.commit_text != L"512") {
        std::cerr << "FAIL: calculator test expected '512'\n";
        dll.free_session(s);
        return 3;
    }

    // 2. 測試英文 10k 字典拼字糾錯 (pyhton + Tab -> "python ")
    type_ascii(dll, s, "pyhton");
    auto r2 = dll.process_key(s, CEDRYU_KEY_TAB, 0, false);
    if (r2.commit_text != L"python ") {
        std::cerr << "FAIL: typo correction test expected 'python '\n";
        dll.free_session(s);
        return 4;
    }

    // 3. 測試 libchewing 注音轉換 (su3 + cl3 + Enter -> 產出中文字)
    type_ascii(dll, s, "su3cl3");
    auto r3 = dll.process_key(s, CEDRYU_KEY_ENTER, 0, false);
    bool has_cjk = false;
    for (wchar_t wc : r3.commit_text) {
        if (wc >= 0x4E00 && wc <= 0x9FFF) {
            has_cjk = true;
            break;
        }
    }
    if (!has_cjk) {
        std::cerr << "FAIL: libchewing Zhuyin conversion produced no CJK output\n";
        dll.free_session(s);
        return 5;
    }

    dll.free_session(s);
    std::cout << "PASS: Windows cedryu_core.dll smoke test succeeded (calc + typo + Zhuyin)!\n";
    return 0;
}
