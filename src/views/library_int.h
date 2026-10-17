#ifndef KINDC_VIEWS_LIBRARY_INT_H
#define KINDC_VIEWS_LIBRARY_INT_H

#include "core/habits.h"
#include "views.h"

#include <limits.h>

typedef struct {
    char *path;
    BookRec *rec;
    char *sort_title;
    char *sort_author;
    SDL_Texture *cover;
    int cw, ch;
    int status;
    int category;
} Item;

typedef enum { PAGE_BOOKS, PAGE_NOTES, PAGE_HABITS } LibPage;

typedef struct {
    VEC(Item) items;
    VEC(int) shown;
    int sel;
    int hover;
    int scroll;
    char dir[PATH_MAX];
    char query[256];
    int search_focus;
    int swallow_text;
    Collection *coll;
    char *menu_path;
    Collection *menu_coll;
    LibPage page;
    int side_open;
    int side_scroll;
    int mouse_x, mouse_y;
} LibState;

extern LibState L;

int lib_top_h(void);
int lib_side_w(void);
int lib_side_docked(void);
SDL_Rect lib_content(void);

int lib_count(void);
Item *lib_item_at(int i);
Item *lib_item_by_path(const char *path);
const char *lib_item_title(const Item *it);
int lib_category_count(int category);
void lib_refilter(void);
void lib_open_item(int i);
void lib_open_path(const char *path, int page);
enum { BOOK_ACT_OPEN = 1, BOOK_ACT_COLLECTION, BOOK_ACT_TOGGLE_READ, BOOK_ACT_NOTES, BOOK_ACT_EXPORT, BOOK_ACT_INFO, BOOK_ACT_HIDE, BOOK_ACT_RESET };

void lib_book_menu(int i, int x, int y);
void lib_book_action(int i, int id);
void lib_set_page(LibPage p);
void lib_set_category(int c);
void lib_enter_collection(Collection *c);
void lib_collection_menu(Collection *c, int x, int y);
void lib_new_collection(void);
void lib_main_menu(int x, int y);
void lib_language_menu(int x, int y);
void lib_filter_menu(int x, int y);
void lib_sort_menu(int x, int y);
void lib_view_menu(int x, int y);
void lib_focus_search(int on);
void lib_set_query(const char *q);
void lib_cover_size(int *w, int *h);
void lib_draw_cover(const Item *it, int x, int y, int w, int h, int bottom_align, int lifted);
int lib_progress(const BookRec *r, char *out, size_t n);
const char *lib_sort_name(void);

void shell_draw(void);
int shell_click(int mx, int my, int button);
int shell_hit_side(int mx, int my);
void shell_scroll(int dy);

void books_draw(SDL_Rect area);
int books_click(SDL_Rect area, int mx, int my, int button);
int books_key(SDL_Keycode k, Uint16 mod);
void books_scroll(int dy);
void books_ensure_visible(void);
int books_hover(int mx, int my);
int books_next_cover(void);

void notebook_draw(SDL_Rect area);
int notebook_click(SDL_Rect area, int mx, int my, int button);
int notebook_key(SDL_Keycode k, Uint16 mod);
void notebook_scroll(int dy);
void notebook_reset(void);

void habits_page_draw(SDL_Rect area);
int habits_page_click(SDL_Rect area, int mx, int my, int button);
int habits_page_key(SDL_Keycode k, Uint16 mod);
void habits_page_scroll(int dy);
void habits_settings_open(void);
void habits_ring(int cx, int cy, int r, int thick, float frac, SDL_Color fg, SDL_Color bg);

#endif
