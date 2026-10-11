#ifndef KINDC_UI_GFX_H
#define KINDC_UI_GFX_H

#include "app.h"

typedef enum {
    ALIGN_LEFT,
    ALIGN_CENTER,
    ALIGN_RIGHT,
} Align;

typedef enum {
    ICON_SEARCH,
    ICON_MENU,
    ICON_BACK,
    ICON_BOOKMARK,
    ICON_STAR,
    ICON_STAR_EMPTY,
    ICON_GRID,
    ICON_LIST,
    ICON_CLOSE,
    ICON_CHECK,
    ICON_NOTE,
    ICON_CHEVRON_RIGHT,
    ICON_CHEVRON_LEFT,
    ICON_PAGES,
    ICON_SUN,
    ICON_FILTER,
    ICON_SORT,
    ICON_KEBAB,
    ICON_CARET_RIGHT,
    ICON_CARET_DOWN,
    ICON_CHEVRON_DOWN,
    ICON_CHEVRON_UP,
    ICON_BOOK,
    ICON_NOTEBOOK,
    ICON_FLAME,
    ICON_BELL,
    ICON_TROPHY,
    ICON_COLLECTION,
    ICON_ELLIPSIS_CIRCLE,
    ICON_PLUS,
} Icon;

typedef struct {
    TTF_Font *font;
    TTF_Font *mark_font;
    SDL_Color color;
    SDL_Color mark_color;
    int mark_start;
    int mark_len;
    int line_gap;
    int max_lines;
} Flow;

void gfx_fill(int x, int y, int w, int h, SDL_Color c);
void gfx_fill_a(int x, int y, int w, int h, SDL_Color c, Uint8 alpha);
void gfx_frame(int x, int y, int w, int h, int t, SDL_Color c);
void gfx_round(int x, int y, int w, int h, int r, SDL_Color c);
void gfx_round_a(int x, int y, int w, int h, int r, SDL_Color c, Uint8 alpha);
void gfx_round_image(SDL_Texture *tex, int x, int y, int w, int h, int r);
void gfx_polyline(const float *xy, int n, float t, SDL_Color c);
void gfx_soft_shadow(int x, int y, int w, int h, int r, int blur, int dy, Uint8 alpha);
void gfx_round_frame(int x, int y, int w, int h, int r, int t, SDL_Color c);
void gfx_line(float x0, float y0, float x1, float y1, float t, SDL_Color c);
void gfx_disc(float cx, float cy, float r, SDL_Color c);
void gfx_ring(float cx, float cy, float r, float t, SDL_Color c);
void gfx_poly(const float *xy, int n, SDL_Color c);
void gfx_arc(float cx, float cy, float r, float thick, float from, float to, SDL_Color c);
void gfx_icon(Icon icon, int cx, int cy, int size, SDL_Color c);
void gfx_shadow(int x, int y, int w, int h, int spread);

int gfx_font_h(TTF_Font *f);
int gfx_text_w(TTF_Font *f, const char *s);
int gfx_text(TTF_Font *f, const char *s, int x, int y, SDL_Color c, Align align, int max_w);
int gfx_fit(TTF_Font *f, const char *s, int avail);
int gfx_flow(const Flow *fl, const char *text, int x, int y, int w, int draw);
int gfx_text_box(TTF_Font *f, const char *text, int x, int y, int w, int max_lines, SDL_Color c);
void gfx_text_cache_clear(void);

SDL_Texture *gfx_texture(const Bitmap *bm);
SDL_Color gfx_mix(SDL_Color a, SDL_Color b, float t);

void gfx_toast(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void gfx_draw_toast(void);
void gfx_cycle_theme(void);
int gfx_is_dark(void);
void gfx_close_button(int cx, int cy, int hover);
void gfx_switch(int x, int y, int on, float knob);
void gfx_screen_filter(void);

int gfx_mouse(const SDL_Event *e, int *x, int *y);
int gfx_hit(const SDL_Rect *r, int x, int y);

#endif
