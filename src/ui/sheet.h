#ifndef KINDC_UI_SHEET_H
#define KINDC_UI_SHEET_H

#include "gfx.h"

typedef struct Sheet Sheet;

typedef struct {
    void (*layout)(Sheet *s);
    void (*draw)(Sheet *s);
    int (*event)(Sheet *s, const SDL_Event *e);
    int (*idle)(Sheet *s);
    void (*destroy)(Sheet *s);
} SheetClass;

enum {
    SHEET_DIM = 1,
    SHEET_DISMISS_OUTSIDE = 2,
    SHEET_PASSTHROUGH = 4,
};

struct Sheet {
    const SheetClass *cls;
    SDL_Rect r;
    int flags;
    int dead;
};

void sheet_push(Sheet *s);
void sheet_close(Sheet *s);
void sheet_close_all(void);
int sheet_count(void);
Sheet *sheet_top(void);
int sheet_event(const SDL_Event *e);
void sheet_draw(void);
int sheet_idle(void);
void sheet_relayout(void);

SDL_Rect panel_rect(int max_w, int h);
SDL_Rect panel_draw(Sheet *s, const char *title, const char *subtitle);
int panel_close_hit(const Sheet *s, int x, int y);
int panel_header_h(void);

#endif
