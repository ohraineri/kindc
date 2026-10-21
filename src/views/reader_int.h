#ifndef KINDC_VIEWS_READER_INT_H
#define KINDC_VIEWS_READER_INT_H

#include "core/search.h"
#include "plugin/plugins.h"
#include "views.h"

#define PAGE_CACHE 8
#define MAX_SEL_QUADS 512
#define MAX_HIT_QUADS 128

typedef struct {
    SDL_Texture *tex;
    int page;
    unsigned key;
    unsigned stamp;
    DocView view;
} PageTex;

typedef struct {
    int page;
    SDL_Rect dst;
    DocView view;
} Shown;

typedef struct {
    int active;
    int dragging;
    int page;
    DPoint a, b;
    DQuad q[MAX_SEL_QUADS];
    int nq;
    int editing;
} Selection;

typedef struct {
    unsigned key;
    int page;
    int nq;
    DQuad *q;
} AnnGeom;

typedef struct {
    Doc *doc;
    BookRec *rec;
    char *path;
    char *password;
    int page;
    float zoom;
    int pan_x, pan_y;
    int recenter;
    int from_bottom;
    int chrome;
    SDL_Rect area;
    int spread;
    PageTex cache[PAGE_CACHE];
    unsigned tick;
    Shown shown[2];
    int nshown;
    int content_w, content_h;
    VEC(int) history;
    Selection sel;
    VEC(AnnGeom) geom;
    unsigned geom_key;
    Search *search;
    int search_hit;
    char *search_term;
    DQuad hits[2][MAX_HIT_QUADS];
    int nhits[2];
    int hits_page[2];
    unsigned hits_key;
    TextIndex index;
    int down;
    int moved;
    int long_press;
    int press_x, press_y;
    Uint32 press_t;
    int press_clicks;
    int pan0_x, pan0_y;
    int sliding;
    int slide_page;
    Uint32 page_t0;
    Uint32 last_tick;
    double read_ms;
    int end_shown;
} Reader;

extern Reader R;

unsigned reader_render_key(void);
void reader_filter_bitmap(Bitmap *bm);
int reader_pages(void);
void reader_go(int page, int jump);
void reader_go_back(void);
void reader_next(void);
void reader_prev(void);
void reader_apply_settings(void);
void reader_invalidate(void);
void reader_to_library(void);
int reader_screen_to_page(int sx, int sy, int *page, DPoint *p);
SDL_Rect reader_page_to_screen(int page, DQuad q);
int reader_is_bookmarked(int page);
void reader_toggle_bookmark(void);
const char *reader_progress_label(char *buf, size_t n);
void reader_cycle_progress(void);
double reader_seconds_left(int to_page);
long reader_location(int page);

void text_draw_annotations(void);
void text_draw_selection(void);
void text_clear_selection(void);
void text_press(int sx, int sy, int clicks);
void text_long_press(void);
void text_drag(int sx, int sy);
void text_release(int sx, int sy);
int text_tap_annotation(int sx, int sy);
int text_follow_link(int sx, int sy);
void text_invalidate_geometry(void);
void text_lookup_word(const char *word, const char *context);
void text_fill_quad(SDL_Rect r, SDL_Color c, int multiply);

void panel_toc(void);
void panel_notes(void);
void panel_search_prompt(void);
void panel_search_term(const char *term);
void panel_search_step(int dir);
void panel_goto(void);
void panel_settings(void);
void panel_overview(void);
void panel_end_of_book(void);
void panel_reader_menu(int x, int y);
void panel_edit_note(int ann);
void panel_password(const char *path);

#endif
