#ifndef GT_P2PUI_H
#define GT_P2PUI_H

#include <stddef.h>

#include "features.h"

#define NAME_MAX 16

enum { FORM_NONE, FORM_NAME, FORM_CODE, FORM_FIRST };

extern int p2p_online;

void ui_clip_put(const char *s);
int ui_clip_get(char *out, size_t cap);
int ui_code_find(const char *t, char *out);

int ui_form_kind(void);
void ui_form_open(int kind, const char *text, const char *msg);
void ui_form_set(const char *s, const char *msg);
void ui_form_key(int ok);
void ui_form_close(void);
int ui_form_run(u32 pl, const char *field, const char *input, const char *title, int opened, char *out, size_t cap);
void ui_box_off(u32 pl, const char *input);

void ui_name_get(char *out, size_t cap);
void ui_name_set(const char *s);

void lobby_online(int on);
void lobby_init(void);
int lobby_slots(void);
int lobby_fill(void);

int lobbyai_start(u32 menu);
void lobbyai_update(u32 menu);
void lobbyai_setup_page(void);
void lobbyai_init(void);

#endif
