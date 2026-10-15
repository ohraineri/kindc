#ifndef KINDC_UI_WIDGETS_H
#define KINDC_UI_WIDGETS_H

#include "sheet.h"

typedef struct {
    char title[512];
    char sub[1024];
    char right[96];
    int indent;
    int accent;
    int swatch;
    int dim;
    int icon;
    int mark_start;
    int mark_len;
} ListRow;

typedef struct ListSheet ListSheet;

typedef struct {
    int (*count)(ListSheet *l);
    void (*row)(ListSheet *l, int i, ListRow *out);
    void (*activate)(ListSheet *l, int i);
    int (*key)(ListSheet *l, int i, SDL_Keycode k, Uint16 mod);
    void (*context)(ListSheet *l, int i, int x, int y);
    int (*idle)(ListSheet *l);
    void (*destroy)(ListSheet *l);
} ListOps;

struct ListSheet {
    Sheet base;
    const ListOps *ops;
    void *ctx;
    int tag;
    int lines;
    int sel;
    int top;
    int max_w;
    char title[256];
    char subtitle[256];
    char footer[256];
    char empty[256];
};

ListSheet *list_open(const char *title, const ListOps *ops, void *ctx, int lines);
void list_select(ListSheet *l, int i);
void list_center(ListSheet *l, int i);
int list_visible(const ListSheet *l);
void list_clamp(ListSheet *l);

typedef void (*MenuFn)(void *ctx, int id);

typedef struct MenuSheet MenuSheet;

MenuSheet *menu_new(const char *title, MenuFn fn, void *ctx);
void menu_add(MenuSheet *m, int id, const char *label, const char *hint);
void menu_add_check(MenuSheet *m, int id, const char *label, int checked);
void menu_add_swatch(MenuSheet *m, int id, int color, int checked);
void menu_add_separator(MenuSheet *m);
void menu_disable_last(MenuSheet *m);
void menu_anchor(MenuSheet *m, int x, int y);
void menu_toolbar(MenuSheet *m, SDL_Rect around);
void menu_show(MenuSheet *m);

enum {
    INPUT_TEXT = 0,
    INPUT_NUMBER = 1,
    INPUT_SECRET = 2,
    INPUT_MULTILINE = 4,
};

typedef void (*InputFn)(void *ctx, const char *text);

void input_open(const char *title, const char *hint, const char *initial, int flags, InputFn fn, void *ctx);

typedef struct {
    const char *label;
    const char *const *choices;
    int count;
    int *value;
} OptionRow;

typedef void (*OptionsFn)(void *ctx, int row);

void options_open(const char *title, const OptionRow *rows, int n, OptionsFn fn, void *ctx);

void text_open(const char *title, const char *subtitle, const char *body);

typedef void (*ConfirmFn)(void *ctx);
void confirm_open(const char *question, const char *yes, ConfirmFn fn, void *ctx);

#endif
