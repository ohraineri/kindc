#include "library_int.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    SDL_Rect area;
    int y0;
    int head_h;
    int hero_h;
    int grid_y;
    int list;
    int cols;
    int cell_w, cell_h;
    int x0;
    int cov_w, cov_h;
} Grid;

static const char *const CATEGORY_TITLES[CAT_MODES] = { N_("All books"), N_("Books"), N_("Comics"), N_("Documents") };
static const char *const FILTER_LABELS[4] = { "", N_("Unread"), N_("Reading"), N_("Finished") };

static const BookRec *hero_book(void)
{
    if (L.coll || L.query[0] || db.set.lib_filter != FILTER_ALL || db.set.lib_category != CAT_ALL)
        return NULL;
    return habits_current_book();
}

static Grid grid(SDL_Rect area)
{
    Grid g;
    memset(&g, 0, sizeof g);
    g.area = area;
    g.y0 = area.y - L.scroll;
    g.head_h = S(64);
    g.hero_h = hero_book() && area.w >= S(420) ? S(150) : 0;
    g.grid_y = g.y0 + g.head_h + g.hero_h;
    g.list = db.set.lib_view == LIB_LIST;
    lib_cover_size(&g.cov_w, &g.cov_h);
    int pad = S(28);
    if (g.list) {
        g.cols = 1;
        g.cell_w = area.w - 2 * pad;
        g.cell_h = S(104);
        g.x0 = area.x + pad;
    } else {
        if (area.w < S(560)) {
            g.cov_w = S(118);
            g.cov_h = S(170);
        }
        g.cell_w = g.cov_w + S(40);
        g.cell_h = g.cov_h + S(104);
        g.cols = MAX(1, (area.w - 2 * pad) / g.cell_w);
        g.x0 = area.x + pad + ((area.w - 2 * pad) - g.cols * g.cell_w) / 2;
        g.x0 = MIN(g.x0, area.x + pad);
    }
    return g;
}

static SDL_Rect cell(const Grid *g, int i)
{
    return (SDL_Rect){ g->x0 + (i % g->cols) * g->cell_w, g->grid_y + (i / g->cols) * g->cell_h, g->cell_w, g->cell_h };
}

static int content_h(const Grid *g)
{
    int rows = (lib_count() + g->cols - 1) / g->cols;
    return g->head_h + g->hero_h + rows * g->cell_h + S(32);
}

static void clamp_scroll(void)
{
    Grid g = grid(lib_content());
    int max = MAX(0, content_h(&g) - g.area.h);
    L.scroll = CLAMP(L.scroll, 0, max);
}

void books_scroll(int dy)
{
    L.scroll += dy;
    clamp_scroll();
    app.dirty = 1;
}

void books_ensure_visible(void)
{
    clamp_scroll();
    if (!lib_count())
        return;
    L.sel = CLAMP(L.sel, 0, lib_count() - 1);
    Grid g = grid(lib_content());
    SDL_Rect r = cell(&g, L.sel);
    int top = g.area.y + S(8), bottom = g.area.y + g.area.h;
    if (L.sel < g.cols && r.y < top)
        L.scroll = 0;
    else if (r.y < top)
        L.scroll -= top - r.y;
    else if (r.y + r.h > bottom)
        L.scroll += r.y + r.h - bottom;
    clamp_scroll();
}

static int item_at_point(int mx, int my)
{
    Grid g = grid(lib_content());
    if (!gfx_hit(&g.area, mx, my))
        return -1;
    if (my < g.grid_y)
        return -1;
    int col = (mx - g.x0) / MAX(1, g.cell_w), row = (my - g.grid_y) / MAX(1, g.cell_h);
    if (mx < g.x0 || col >= g.cols)
        return -1;
    int i = row * g.cols + col;
    return i < lib_count() ? i : -1;
}

int books_hover(int mx, int my)
{
    int h = item_at_point(mx, my);
    if (h == L.hover)
        return 0;
    L.hover = h;
    return 1;
}

int books_next_cover(void)
{
    Grid g = grid(lib_content());
    for (int i = 0; i < lib_count(); i++) {
        SDL_Rect r = cell(&g, i);
        if (r.y > g.area.y + g.area.h + g.cell_h)
            break;
        if (r.y + r.h < g.area.y)
            continue;
        Item *it = lib_item_at(i);
        if (!it->status)
            return (int)(it - L.items.v);
    }
    return -1;
}

static SDL_Color progress_color(const BookRec *r)
{
    return r->finished ? (SDL_Color){ 46, 160, 90, 255 } : theme()->accent;
}

static void draw_progress(int x, int y, int w, const BookRec *r, int with_label)
{
    const Theme *t = theme();
    char label[32];
    int pct = lib_progress(r, label, sizeof label);
    int lw = with_label ? gfx_text_w(app.f_small_bold, label) + S(10) : 0;
    int bw = w - lw, bh = S(4), by = y + gfx_font_h(app.f_small_bold) / 2 - bh / 2;
    if (pct >= 0) {
        gfx_round(x, by, bw, bh, bh / 2, gfx_mix(t->line, t->canvas, 0.1f));
        int fw = (int)lroundf(bw * pct / 100.0f);
        if (fw > 0)
            gfx_round(x, by, MAX(fw, bh), bh, bh / 2, progress_color(r));
    }
    if (with_label) {
        SDL_Color c = pct < 0 ? t->accent : r->finished ? progress_color(r) : t->dim;
        if (pct < 0)
            gfx_text(app.f_small_bold, label, x, y, c, ALIGN_LEFT, 0);
        else
            gfx_text(app.f_small_bold, label, x + w, y, c, ALIGN_RIGHT, 0);
    }
}

static void draw_grid_item(const Grid *g, int i)
{
    const Theme *t = theme();
    Item *it = lib_item_at(i);
    SDL_Rect c = cell(g, i);
    int sel = i == L.sel, hover = i == L.hover;
    int cx = c.x + (c.w - g->cov_w) / 2, cy = c.y + S(14);
    if (sel)
        gfx_round(c.x + S(4), c.y + S(2), c.w - S(8), c.h - S(4), S(10), gfx_mix(t->pill, t->canvas, 0.25f));
    lib_draw_cover(it, cx, cy, g->cov_w, g->cov_h, 1, hover);
    int ty = cy + g->cov_h + S(12), tw = g->cov_w;
    gfx_text(app.f_small_bold, lib_item_title(it), cx, ty, t->text, ALIGN_LEFT, tw);
    ty += gfx_font_h(app.f_small_bold) + S(2);
    gfx_text(app.f_small, it->rec->author ? it->rec->author : _("Unknown author"), cx, ty, t->dim, ALIGN_LEFT, tw);
    ty += gfx_font_h(app.f_small) + S(10);
    draw_progress(cx, ty, tw, it->rec, 1);
}

static void draw_list_item(const Grid *g, int i)
{
    const Theme *t = theme();
    Item *it = lib_item_at(i);
    SDL_Rect c = cell(g, i);
    int sel = i == L.sel, hover = i == L.hover;
    if (sel || hover)
        gfx_round(c.x, c.y + S(3), c.w, c.h - S(6), S(10), sel ? gfx_mix(t->pill, t->canvas, 0.25f) : t->card);
    int th = c.h - S(24), tw = th * 2 / 3;
    lib_draw_cover(it, c.x + S(14), c.y + S(12), tw, th, 0, 0);
    int x = c.x + S(14) + tw + S(20), right = c.x + c.w - S(18);
    int bw = MIN(S(220), (right - x) / 3);
    int tx_w = right - x - bw - S(24);
    gfx_text(app.f_bold, lib_item_title(it), x, c.y + S(18), t->text, ALIGN_LEFT, tx_w);
    int y2 = c.y + S(20) + gfx_font_h(app.f_bold);
    gfx_text(app.f_small, it->rec->author ? it->rec->author : _("Unknown author"), x, y2, t->dim, ALIGN_LEFT, tx_w);
    char meta[96];
    int notes = it->rec->ann.n;
    char nb[48];
    if (notes)
        snprintf(meta, sizeof meta, "%s%s%s", it->rec->format ? it->rec->format : "", it->rec->format ? "  ·  " : "",
                 trnf(nb, sizeof nb, "%d note", "%d notes", notes));
    else
        snprintf(meta, sizeof meta, "%s", it->rec->format ? it->rec->format : "");
    gfx_text(app.f_small, meta, x, c.y + c.h - S(34), t->dim, ALIGN_LEFT, tx_w);
    draw_progress(right - bw, c.y + c.h / 2 - gfx_font_h(app.f_small_bold) / 2, bw, it->rec, 1);
    if (!sel && !hover)
        gfx_fill(x, c.y + c.h - 1, right - x, 1, gfx_mix(t->canvas, t->line, 0.7f));
}

static SDL_Rect hero_rect(const Grid *g)
{
    int pad = S(28);
    return (SDL_Rect){ g->area.x + pad, g->y0 + g->head_h, g->area.w - 2 * pad, g->hero_h - S(22) };
}

static SDL_Rect hero_button(const Grid *g)
{
    SDL_Rect h = hero_rect(g);
    int bw = gfx_text_w(app.f_bold, _("Continue reading")) + S(36);
    return (SDL_Rect){ h.x + h.w - bw - S(20), h.y + h.h - S(58), bw, S(40) };
}

static void draw_hero(const Grid *g)
{
    const Theme *t = theme();
    const BookRec *b = hero_book();
    if (!b || !g->hero_h)
        return;
    SDL_Rect h = hero_rect(g);
    gfx_soft_shadow(h.x, h.y, h.w, h.h, S(16), S(22), S(6), gfx_is_dark() ? 110 : 36);
    gfx_round(h.x, h.y, h.w, h.h, S(16), t->card);
    Item *it = lib_item_by_path(b->path);
    int ch = h.h - S(28), cw = ch * 2 / 3;
    if (it)
        lib_draw_cover(it, h.x + S(16), h.y + S(14), cw, ch, 0, 0);
    int x = h.x + S(16) + cw + S(20);
    SDL_Rect btn = hero_button(g);
    int w = (h.w >= S(620) ? btn.x - S(20) : h.x + h.w - S(20)) - x;
    gfx_text(app.f_small_bold, _("CONTINUE READING"), x, h.y + S(18), t->accent, ALIGN_LEFT, w);
    gfx_text(app.f_large, b->title ? b->title : path_base(b->path), x, h.y + S(20) + gfx_font_h(app.f_small_bold),
             t->text, ALIGN_LEFT, w);
    int y = h.y + S(24) + gfx_font_h(app.f_small_bold) + gfx_font_h(app.f_large);
    HabitStats hs;
    habits_compute(&hs);
    char line[160];
    char label[32];
    int pct = lib_progress(b, label, sizeof label);
    if (hs.goal_secs > 0 && !hs.goal_met) {
        char left[32];
        habits_short_duration(MAX(60, hs.goal_secs - hs.today_secs), left, sizeof left);
        snprintf(line, sizeof line, _("%d%% read  ·  %s left for today's goal"), MAX(pct, 0), left);
    } else if (hs.goal_met) {
        snprintf(line, sizeof line, _("%d%% read  ·  today's goal met"), MAX(pct, 0));
    } else {
        snprintf(line, sizeof line, _("%d%% read"), MAX(pct, 0));
    }
    gfx_text(app.f_small, line, x, y, t->dim, ALIGN_LEFT, w);
    draw_progress(x, h.y + h.h - S(30), MIN(w, S(360)), b, 0);
    if (h.w >= S(620)) {
        int hov = gfx_hit(&btn, L.mouse_x, L.mouse_y);
        gfx_round(btn.x, btn.y, btn.w, btn.h, btn.h / 2, hov ? gfx_mix(t->accent, (SDL_Color){ 0, 0, 0, 255 }, 0.12f) : t->accent);
        gfx_text(app.f_bold, _("Continue reading"), btn.x + btn.w / 2, btn.y + (btn.h - gfx_font_h(app.f_bold)) / 2,
                 (SDL_Color){ 255, 255, 255, 255 }, ALIGN_CENTER, 0);
    }
}

static void draw_heading(const Grid *g)
{
    const Theme *t = theme();
    int x = g->area.x + S(28), y = g->y0 + S(18);
    char title[300];
    if (L.query[0])
        snprintf(title, sizeof title, _("Results for “%s”"), L.query);
    else if (L.coll)
        snprintf(title, sizeof title, "%s", L.coll->name);
    else
        snprintf(title, sizeof title, "%s", _(CATEGORY_TITLES[CLAMP(db.set.lib_category, 0, CAT_MODES - 1)]));
    char count[64];
    trnf(count, sizeof count, "%d title", "%d titles", lib_count());
    int avail = g->area.w - S(56);
    int cw = gfx_text_w(app.f_normal, count);
    int tw = gfx_text(app.f_title, title, x, y, t->text, ALIGN_LEFT, avail - cw - S(16));
    int by = y + gfx_font_h(app.f_title) - gfx_font_h(app.f_normal) - S(3);
    int cx = x + tw + S(14);
    gfx_text(app.f_normal, count, cx, by, t->dim, ALIGN_LEFT, 0);
    if (db.set.lib_filter != FILTER_ALL) {
        const char *f = _(FILTER_LABELS[db.set.lib_filter]);
        int fx = cx + cw + S(14), fw = gfx_text_w(app.f_small_bold, f) + S(36), fh = gfx_font_h(app.f_small_bold) + S(10);
        if (fx + fw < g->area.x + g->area.w - S(20)) {
            gfx_round(fx, by - S(3), fw, fh, fh / 2, t->pill);
            gfx_text(app.f_small_bold, f, fx + S(12), by + S(2), t->accent, ALIGN_LEFT, 0);
            gfx_icon(ICON_CLOSE, fx + fw - S(14), by - S(3) + fh / 2, S(10), t->accent);
        }
    }
}

static SDL_Rect filter_chip(const Grid *g)
{
    int x = g->area.x + S(28), y = g->y0 + S(18);
    char title[300];
    if (L.query[0])
        snprintf(title, sizeof title, _("Results for “%s”"), L.query);
    else if (L.coll)
        snprintf(title, sizeof title, "%s", L.coll->name);
    else
        snprintf(title, sizeof title, "%s", _(CATEGORY_TITLES[CLAMP(db.set.lib_category, 0, CAT_MODES - 1)]));
    char count[64];
    trnf(count, sizeof count, "%d title", "%d titles", lib_count());
    int avail = g->area.w - S(56), cw = gfx_text_w(app.f_normal, count);
    int tw = MIN(gfx_text_w(app.f_title, title), avail - cw - S(16));
    int by = y + gfx_font_h(app.f_title) - gfx_font_h(app.f_normal) - S(3);
    int fx = x + tw + S(14) + cw + S(14);
    const char *f = _(FILTER_LABELS[CLAMP(db.set.lib_filter, 0, 3)]);
    return (SDL_Rect){ fx, by - S(3), gfx_text_w(app.f_small_bold, f) + S(36), gfx_font_h(app.f_small_bold) + S(10) };
}

static int empty_is_blank(void)
{
    return !L.query[0] && !L.coll && !db.set.lib_filter && !db.set.lib_category;
}

static SDL_Rect empty_button(const Grid *g)
{
    int cx = g->area.x + g->area.w / 2, cy = g->grid_y + MAX(S(80), (g->area.y + g->area.h - g->grid_y) / 2 - S(60));
    int w = gfx_text_w(app.f_bold, _("Add books")) + S(64);
    return (SDL_Rect){ cx - w / 2, cy + S(92), w, S(44) };
}

static void draw_empty(const Grid *g)
{
    const Theme *t = theme();
    const char *msg = L.query[0] ? _("No results")
                    : L.coll ? _("Empty collection")
                    : db.set.lib_filter ? _("No books with this status")
                    : db.set.lib_category ? _("Nothing in this category")
                                          : _("Your library is empty");
    const char *hint = L.query[0] ? _("Try another title or author name")
                     : L.coll ? _("Right-click a book and choose “Add to collection”")
                              : _("Add files with Ctrl+O, drop books or folders on the window, or run:  kindc <folder | file>");
    int cx = g->area.x + g->area.w / 2, cy = g->grid_y + MAX(S(80), (g->area.y + g->area.h - g->grid_y) / 2 - S(60));
    gfx_icon(ICON_BOOK, cx, cy - S(44), S(44), gfx_mix(t->dim, t->canvas, 0.4f));
    gfx_text(app.f_large, msg, cx, cy, t->text, ALIGN_CENTER, g->area.w - S(40));
    gfx_text(app.f_small, hint, cx, cy + S(34), t->dim, ALIGN_CENTER, g->area.w - S(40));
    if (!L.query[0] && !L.coll && !db.set.lib_filter)
        gfx_text(app.f_small, L.dir, cx, cy + S(58), t->dim, ALIGN_CENTER, g->area.w - S(40));
    if (empty_is_blank()) {
        SDL_Rect b = empty_button(g);
        int hover = gfx_hit(&b, L.mouse_x, L.mouse_y);
        gfx_round(b.x, b.y, b.w, b.h, b.h / 2, hover ? gfx_mix(t->accent, t->ink, 0.12f) : t->accent);
        gfx_icon(ICON_PLUS, b.x + S(26), b.y + b.h / 2, S(13), (SDL_Color){ 255, 255, 255, 255 });
        gfx_text(app.f_bold, _("Add books"), b.x + S(40), b.y + (b.h - gfx_font_h(app.f_bold)) / 2,
                 (SDL_Color){ 255, 255, 255, 255 }, ALIGN_LEFT, 0);
    }
}

void books_draw(SDL_Rect area)
{
    clamp_scroll();
    Grid g = grid(area);
    draw_heading(&g);
    draw_hero(&g);
    if (!lib_count()) {
        draw_empty(&g);
        return;
    }
    for (int i = 0; i < lib_count(); i++) {
        SDL_Rect r = cell(&g, i);
        if (r.y + r.h < area.y || r.y > area.y + area.h)
            continue;
        if (g.list)
            draw_list_item(&g, i);
        else
            draw_grid_item(&g, i);
    }
}

int books_click(SDL_Rect area, int mx, int my, int button)
{
    Grid g = grid(area);
    if (db.set.lib_filter != FILTER_ALL) {
        SDL_Rect chip = filter_chip(&g);
        if (gfx_hit(&chip, mx, my)) {
            db.set.lib_filter = FILTER_ALL;
            store_touch();
            lib_refilter();
            return 1;
        }
    }
    if (!lib_count() && empty_is_blank()) {
        SDL_Rect b = empty_button(&g);
        if (gfx_hit(&b, mx, my)) {
            if (button == SDL_BUTTON_LEFT)
                library_add_books();
            return 1;
        }
    }
    const BookRec *hb = hero_book();
    if (hb && g.hero_h) {
        SDL_Rect h = hero_rect(&g);
        if (gfx_hit(&h, mx, my)) {
            if (button == SDL_BUTTON_LEFT)
                lib_open_path(hb->path, -1);
            return 1;
        }
    }
    int i = item_at_point(mx, my);
    if (i < 0)
        return 0;
    L.sel = i;
    app.dirty = 1;
    if (button == SDL_BUTTON_RIGHT)
        lib_book_menu(i, mx, my);
    else
        lib_open_item(i);
    return 1;
}

static void move_sel(int d)
{
    if (!lib_count())
        return;
    L.sel = CLAMP(L.sel + d, 0, lib_count() - 1);
    books_ensure_visible();
    app.dirty = 1;
}

int books_key(SDL_Keycode k, Uint16 mod)
{
    Grid g = grid(lib_content());
    int rows_visible = MAX(1, g.area.h / g.cell_h);
    Item *it = lib_item_at(L.sel);
    switch (k) {
    case SDLK_LEFT: move_sel(g.list ? -rows_visible : -1); return 1;
    case SDLK_RIGHT: move_sel(g.list ? rows_visible : 1); return 1;
    case SDLK_UP:
        if (L.sel < g.cols && !(mod & KMOD_SHIFT)) {
            L.scroll = 0;
            app.dirty = 1;
            return 1;
        }
        move_sel(-g.cols);
        return 1;
    case SDLK_DOWN: move_sel(g.cols); return 1;
    case SDLK_PAGEUP: move_sel(-g.cols * rows_visible); return 1;
    case SDLK_PAGEDOWN: move_sel(g.cols * rows_visible); return 1;
    case SDLK_HOME: move_sel(-lib_count()); return 1;
    case SDLK_END: move_sel(lib_count()); return 1;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: lib_open_item(L.sel); return 1;
    case SDLK_PERIOD:
    case SDLK_MENU:
    case SDLK_APPLICATION:
        if (!it)
            return 0;
        {
            SDL_Rect r = cell(&g, L.sel);
            lib_book_menu(L.sel, r.x + r.w / 2, r.y + S(40));
        }
        return 1;
    case SDLK_c:
        if (hero_book()) {
            lib_open_path(hero_book()->path, -1);
            return 1;
        }
        return 0;
    case SDLK_k:
    case SDLK_l:
    case SDLK_DELETE:
        if (!it)
            return 0;
        lib_book_action(L.sel, k == SDLK_k ? BOOK_ACT_COLLECTION : k == SDLK_l ? BOOK_ACT_TOGGLE_READ : BOOK_ACT_HIDE);
        return 1;
    }
    return 0;
}
