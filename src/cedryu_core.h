/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef CEDRYU_CORE_H
#define CEDRYU_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) && !defined(CEDRYU_STATIC)
  #if defined(CEDRYU_CORE_EXPORTS)
    #define CEDRYU_API __declspec(dllexport)
  #else
    #define CEDRYU_API __declspec(dllimport)
  #endif
#else
  #define CEDRYU_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum {
    CEDRYU_KEY_CHAR = 0,
    CEDRYU_KEY_BACKSPACE = 1,
    CEDRYU_KEY_ENTER = 2,
    CEDRYU_KEY_TAB = 3,
    CEDRYU_KEY_SPACE = 4,
    CEDRYU_KEY_ESCAPE = 5,
    CEDRYU_KEY_LEFT = 6,
    CEDRYU_KEY_RIGHT = 7,
    CEDRYU_KEY_UP = 8,
    CEDRYU_KEY_DOWN = 9,
    CEDRYU_KEY_PAGE_UP = 10,
    CEDRYU_KEY_PAGE_DOWN = 11,
    CEDRYU_KEY_ASSISTANT = 12,
    CEDRYU_KEY_ASSISTANT_TAB_0 = 13,
    CEDRYU_KEY_ASSISTANT_TAB_1 = 14,
    CEDRYU_KEY_ASSISTANT_TAB_2 = 15,
    CEDRYU_KEY_ASSISTANT_TAB_3 = 16,
    CEDRYU_KEY_ASSISTANT_TAB_4 = 17,
};

typedef struct CedryuRuntimeConfig {
    bool vertical_candidate_list;
    bool auto_switch_english;
    bool enable_autocomplete;
    bool enable_typo_correction;
    bool smart_punctuation;
    bool smart_helpers;
    bool auto_space_zh_en;
    bool enable_quick_punctuation;
    uint32_t candidate_page_size;
    uint32_t feedback_threshold;
    bool enable_japanese;
} CedryuRuntimeConfig;

typedef struct CedryuSession CedryuSession;

typedef struct CedryuOutput {
    bool handled;
    int32_t cursor_pos;
    int32_t candidate_cursor;
    char *commit_text;
    char *preedit_text;
    char **candidates;
    size_t candidate_count;
} CedryuOutput;

#ifndef CEDRYU_NO_PROTOTYPES
CEDRYU_API void cedryu_set_config(CedryuRuntimeConfig cfg);
CEDRYU_API void cedryu_reload_user_data(void);
CEDRYU_API CedryuSession *cedryu_session_new(void);
CEDRYU_API void cedryu_session_free(CedryuSession *session);
CEDRYU_API void cedryu_session_reset(CedryuSession *session);
CEDRYU_API void cedryu_session_set_surrounding(CedryuSession *session, const char *before_utf8);
CEDRYU_API void cedryu_session_set_app(CedryuSession *session, const char *app_utf8);
CEDRYU_API CedryuOutput *cedryu_process_key(CedryuSession *session, uint32_t kind, uint32_t codepoint, bool ctrl);
CEDRYU_API CedryuOutput *cedryu_select_candidate(CedryuSession *session, size_t local_index);
CEDRYU_API void cedryu_output_free(CedryuOutput *out);
CEDRYU_API char *cedryu_rewrite_text(CedryuSession *session, uint32_t mode, const char *input_utf8);
CEDRYU_API void cedryu_string_free(char *s);
#endif

#ifdef __cplusplus
}
#endif
#endif
