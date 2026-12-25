/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef CEDRYU_CORE_H
#define CEDRYU_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

void cedryu_set_config(CedryuRuntimeConfig cfg);
void cedryu_reload_user_data(void);
CedryuSession *cedryu_session_new(void);
void cedryu_session_free(CedryuSession *session);
void cedryu_session_reset(CedryuSession *session);
CedryuOutput *cedryu_process_key(CedryuSession *session, uint32_t kind, uint32_t codepoint, bool ctrl);
CedryuOutput *cedryu_select_candidate(CedryuSession *session, size_t local_index);
void cedryu_output_free(CedryuOutput *out);

#ifdef __cplusplus
}
#endif
#endif
