#include "library_int.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    SDL_Rect burger, logo, search, filter, sort, view, add, kebab;
    int labels;
} TopBar;

typedef enum { SR_LIB, SR_CAT, SR_COLLS, SR_COLL, SR_NEW_COLL, SR_NOTES, SR_HABITS } SideKind;

typedef struct {
    SideKind kind;
    int id;
    SDL_Rect r;
} SideRow;

#define MAX_SIDE_ROWS 96

static const char *const CATEGORY_NAMES[CAT_MODES] = { N_("All books"), N_("Books"), N_("Comics"), N_("Documents") };

static int item_w(const char *label, int labels)
{
    return S(26) + (labels ? gfx_text_w(app.f_normal, label) + S(22) : 0);
}

static TopBar topbar(void)
{
    TopBar tb;
    memset(&tb, 0, sizeof tb);
    int h = lib_top_h(), x = S(16);
    if (!lib_side_docked()) {
        tb.burger = (SDL_Rect){ S(6), 0, S(44), h };
        x = S(54);
    }
    int lw = gfx_text_w(app.f_title, "kindc") + S(8);
    tb.logo = (SDL_Rect){ x, 0, lw, h };
    x += lw + S(34);
    char sort[64];
    snprintf(sort, sizeof sort, _("Sort by: %s"), lib_sort_name());
    int right = app.w - S(12);
    tb.kebab = (SDL_Rect){ right - S(36), S(8), S(36), h - S(16) };
    tb.add = (SDL_Rect){ tb.kebab.x - S(42), S(8), S(36), h - S(16) };
    right = tb.add.x - S(16);
    for (tb.labels = 1; tb.labels >= 0; tb.labels--) {
        int need = item_w(_("Filter"), tb.labels) + item_w(sort, tb.labels) + item_w(_("View"), tb.labels) + S(48);
        if (right - need - x >= S(220) || tb.labels == 0)
            break;
    }
    int w = item_w(_("View"), tb.labels);
    tb.view = (SDL_Rect){ right - w, S(8), w, h - S(16) };
    right = tb.view.x - S(24);
    w = item_w(sort, tb.labels);
    tb.sort = (SDL_Rect){ right - w, S(8), w, h - S(16) };
    right = tb.sort.x - S(24);
    w = item_w(_("Filter"), tb.labels);
    tb.filter = (SDL_Rect){ right - w, S(8), w, h - S(16) };
    right = tb.filter.x - S(28);
    int sw = CLAMP(right - x, S(120), S(340));
    if (x + sw > right)
        sw = MAX(S(44), right - x);
    tb.search = (SDL_Rect){ x, S(10), sw, h - S(20) };
    return tb;
}

static void draw_top_item(SDL_Rect r, Icon icon, const char *label, int labels, int active)
{
    const Theme *t = theme();
    SDL_Color c = t->accent;
    if (active)
        gfx_round(r.x - S(6), r.y + S(2), r.w + S(12), r.h - S(4), (r.h - S(4)) / 2, gfx_mix(t->bar, t->accent, 0.14f));
    else if (gfx_hit(&r, L.mouse_x, L.mouse_y))
        gfx_round(r.x - S(6), r.y + S(2), r.w + S(12), r.h - S(4), (r.h - S(4)) / 2, t->pill);
    gfx_icon(icon, r.x + S(12), r.y + r.h / 2, S(19), c);
    if (!labels)
        return;
    int tx = r.x + S(32);
    gfx_text(app.f_normal, label, tx, r.y + (r.h - gfx_font_h(app.f_normal)) / 2, c, ALIGN_LEFT, 0);
    gfx_icon(ICON_CHEVRON_DOWN, r.x + r.w - S(7), r.y + r.h / 2 + S(1), S(11), c);
}

static void draw_topbar(void)
{
    const Theme *t = theme();
    TopBar tb = topbar();
    int h = lib_top_h();
    gfx_fill(0, 0, app.w, h, t->bar);
    gfx_fill(0, h - 1, app.w, 1, gfx_mix(t->bar, t->line, 0.85f));
    if (tb.burger.w)
        gfx_icon(ICON_MENU, tb.burger.x + tb.burger.w / 2, h / 2, S(22), t->accent);
    gfx_text(app.f_title, "kindc", tb.logo.x, (h - gfx_font_h(app.f_title)) / 2, t->text, ALIGN_LEFT, 0);
    SDL_Rect s = tb.search;
    gfx_round(s.x, s.y, s.w, s.h, S(10), t->pill);
    if (L.search_focus)
        gfx_round_frame(s.x - S(3), s.y - S(3), s.w + S(6), s.h + S(6), S(13), S(3), gfx_mix(t->bar, t->accent, 0.45f));
    gfx_icon(ICON_SEARCH, s.x + S(20), s.y + s.h / 2, S(17), t->dim);
    int tx = s.x + S(38), ty = s.y + (s.h - gfx_font_h(app.f_normal)) / 2, tw = s.w - S(48);
    const char *hint = L.page == PAGE_NOTES ? _("Search your notes") : _("Search your library");
    if (L.query[0]) {
        int qw = gfx_text_w(app.f_normal, L.query);
        int clear = !L.search_focus;
        gfx_text(app.f_normal, L.query, tx, ty, t->text, ALIGN_LEFT, tw - (clear ? S(24) : 0));
        if (L.search_focus && (SDL_GetTicks() / 530) % 2 == 0)
            gfx_fill(tx + MIN(qw, tw) + S(1), ty, S(2), gfx_font_h(app.f_normal), t->accent);
        if (clear)
            gfx_icon(ICON_CLOSE, s.x + s.w - S(18), s.y + s.h / 2, S(14), t->dim);
    } else if (tw > S(40)) {
        gfx_text(app.f_normal, hint, tx, ty, t->dim, ALIGN_LEFT, tw);
        if (L.search_focus && (SDL_GetTicks() / 530) % 2 == 0)
            gfx_fill(tx, ty, S(2), gfx_font_h(app.f_normal), t->accent);
    }
    char sort[64];
    snprintf(sort, sizeof sort, _("Sort by: %s"), lib_sort_name());
    draw_top_item(tb.filter, ICON_FILTER, _("Filter"), tb.labels, db.set.lib_filter != FILTER_ALL);
    draw_top_item(tb.sort, ICON_SORT, sort, tb.labels, 0);
    draw_top_item(tb.view, db.set.lib_view == LIB_GRID ? ICON_GRID : ICON_LIST, _("View"), tb.labels, 0);
    if (gfx_hit(&tb.add, L.mouse_x, L.mouse_y))
        gfx_disc(tb.add.x + tb.add.w / 2.0f, tb.add.y + tb.add.h / 2.0f, (float)S(18), t->pill);
    gfx_icon(ICON_PLUS, tb.add.x + tb.add.w / 2, tb.add.y + tb.add.h / 2, S(17), t->accent);
    if (gfx_hit(&tb.kebab, L.mouse_x, L.mouse_y))
        gfx_disc(tb.kebab.x + tb.kebab.w / 2.0f, tb.kebab.y + tb.kebab.h / 2.0f, (float)S(18), t->pill);
    gfx_icon(ICON_ELLIPSIS_CIRCLE, tb.kebab.x + tb.kebab.w / 2, tb.kebab.y + tb.kebab.h / 2, S(22), t->accent);
}

static int card_h(void)
{
    return S(112);
}

static int card_visible(void)
{
    return app.h - lib_top_h() > S(520);
}

static int side_rows(SideRow *rows)
{
    int n = 0, y = lib_top_h() + S(12) - L.side_scroll, w = lib_side_w();
    int head = S(50), child = S(46);
    rows[n++] = (SideRow){ SR_LIB, 0, { 0, y, w, head } };
    y += head;
    if (db.set.side_library)
        for (int c = 0; c < CAT_MODES; c++) {
            rows[n++] = (SideRow){ SR_CAT, c, { 0, y, w, child } };
            y += child;
        }
    y += S(4);
    rows[n++] = (SideRow){ SR_COLLS, 0, { 0, y, w, head } };
    y += head;
    if (db.set.side_collections) {
        for (int i = 0; i < db.colls.n && n < MAX_SIDE_ROWS - 4; i++) {
            rows[n++] = (SideRow){ SR_COLL, i, { 0, y, w, child } };
            y += child;
        }
        rows[n++] = (SideRow){ SR_NEW_COLL, 0, { 0, y, w, child } };
        y += child;
    }
    y += S(4);
    rows[n++] = (SideRow){ SR_NOTES, 0, { 0, y, w, head } };
    y += head;
    rows[n++] = (SideRow){ SR_HABITS, 0, { 0, y, w, head } };
    return n;
}

static int side_bottom(void)
{
    return app.h - (card_visible() ? card_h() + S(16) : 0);
}

static int side_active(const SideRow *r)
{
    switch (r->kind) {
    case SR_CAT: return L.page == PAGE_BOOKS && !L.coll && db.set.lib_category == r->id;
    case SR_COLL: return L.page == PAGE_BOOKS && L.coll == db.colls.v[r->id];
    case SR_NOTES: return L.page == PAGE_NOTES;
    case SR_HABITS: return L.page == PAGE_HABITS;
    default: return 0;
    }
}

static void draw_side_row(const SideRow *row)
{
    const Theme *t = theme();
    SDL_Rect r = row->r;
    int active = side_active(row);
    int hover = gfx_hit(&r, L.mouse_x, L.mouse_y);
    int head = row->kind == SR_LIB || row->kind == SR_COLLS || row->kind == SR_NOTES || row->kind == SR_HABITS;
    if (active)
        gfx_round(r.x + S(10), r.y + S(3), r.w - S(20), r.h - S(6), S(10), t->accent);
    else if (hover)
        gfx_round(r.x + S(10), r.y + S(3), r.w - S(20), r.h - S(6), S(10), t->pill);
    int cy = r.y + r.h / 2;
    int strong = row->kind == SR_LIB || row->kind == SR_COLLS;
    TTF_Font *f = strong ? app.f_bold : app.f_normal;
    SDL_Color fg = active ? (SDL_Color){ 255, 255, 255, 255 } : t->text;
    SDL_Color ic = active ? (SDL_Color){ 255, 255, 255, 255 } : t->accent;
    SDL_Color sub = active ? (SDL_Color){ 255, 255, 255, 210 } : t->dim;
    (void)head;
    int fy = cy - gfx_font_h(f) / 2;
    char label[300];
    switch (row->kind) {
    case SR_LIB:
    case SR_COLLS: {
        int lib = row->kind == SR_LIB;
        gfx_icon(lib ? ICON_BOOK : ICON_COLLECTION, r.x + S(34), cy, S(20), ic);
        gfx_text(f, lib ? _("Library") : _("Collections"), r.x + S(56), fy, fg, ALIGN_LEFT, r.w - S(100));
        int open = lib ? db.set.side_library : db.set.side_collections;
        gfx_icon(open ? ICON_CHEVRON_DOWN : ICON_CHEVRON_RIGHT, r.x + r.w - S(30), cy, S(14), t->accent);
        return;
    }
    case SR_NOTES:
        gfx_icon(ICON_NOTEBOOK, r.x + S(34), cy, S(20), ic);
        gfx_text(f, _("Notes and highlights"), r.x + S(56), fy, fg, ALIGN_LEFT, r.w - S(66));
        return;
    case SR_HABITS: {
        HabitStats h;
        habits_compute(&h);
        gfx_icon(ICON_FLAME, r.x + S(34), cy, S(20), active ? ic : h.read_today ? (SDL_Color){ 255, 149, 0, 255 } : t->dim);
        gfx_text(f, _("Reading habits"), r.x + S(56), fy, fg, ALIGN_LEFT, r.w - S(66));
        return;
    }
    case SR_CAT:
        snprintf(label, sizeof label, "%s", _(CATEGORY_NAMES[row->id]));
        break;
    case SR_COLL:
        snprintf(label, sizeof label, "%s", db.colls.v[row->id]->name);
        break;
    case SR_NEW_COLL:
        gfx_text(app.f_normal, _("+ New collection"), r.x + S(56), fy, t->accent, ALIGN_LEFT, r.w - S(66));
        return;
    }
    int n = row->kind == SR_CAT ? lib_category_count(row->id) : collection_count_present(db.colls.v[row->id]);
    char num[16];
    snprintf(num, sizeof num, "%d", n);
    int nw = gfx_text(app.f_normal, num, r.x + r.w - S(26), cy - gfx_font_h(app.f_normal) / 2, sub, ALIGN_RIGHT, 0);
    gfx_text(f, label, r.x + S(56), fy, fg, ALIGN_LEFT, r.w - S(92) - nw);
}

void habits_ring(int cx, int cy, int r, int thick, float frac, SDL_Color fg, SDL_Color bg)
{
    gfx_arc((float)cx, (float)cy, (float)r, (float)thick, 0, 1, bg);
    if (frac > 0)
        gfx_arc((float)cx, (float)cy, (float)r, (float)thick, 0, fminf(frac, 1), fg);
}

static SDL_Rect card_rect(void)
{
    int w = lib_side_w();
    return (SDL_Rect){ S(12), app.h - card_h() - S(12), w - S(24), card_h() };
}

static void draw_today_card(void)
{
    const Theme *t = theme();
    SDL_Rect c = card_rect();
    HabitStats h;
    habits_compute(&h);
    gfx_soft_shadow(c.x, c.y, c.w, c.h, S(16), S(18), S(4), gfx_is_dark() ? 90 : 34);
    gfx_round(c.x, c.y, c.w, c.h, S(16), t->card);
    int r = S(26), cx = c.x + S(16) + r, cy = c.y + c.h / 2;
    float frac = h.goal_secs > 0 ? (float)h.today_secs / (float)h.goal_secs : (h.read_today ? 1.0f : 0.0f);
    habits_ring(cx, cy, r, S(7), frac, h.goal_met ? (SDL_Color){ 52, 199, 89, 255 } : t->accent,
                gfx_mix(t->accent, t->card, 0.82f));
    char mins[16];
    snprintf(mins, sizeof mins, "%ld", h.today_secs / 60);
    gfx_text(app.f_bold, mins, cx, cy - gfx_font_h(app.f_bold) / 2, t->text, ALIGN_CENTER, 0);
    int x = cx + r + S(14), w = c.x + c.w - x - S(8);
    gfx_text(app.f_small_bold, _("Today's reading"), x, c.y + S(18), t->text, ALIGN_LEFT, w);
    char line[64];
    if (h.goal_secs > 0)
        snprintf(line, sizeof line, h.goal_met ? _("Goal met!") : _("%ld of %ld min"), h.today_secs / 60, h.goal_secs / 60);
    else
        snprintf(line, sizeof line, _("%ld min"), h.today_secs / 60);
    gfx_text(app.f_small, line, x, c.y + S(20) + gfx_font_h(app.f_small_bold), t->dim, ALIGN_LEFT, w);
    SDL_Color flame = h.read_today ? (SDL_Color){ 255, 149, 0, 255 } : t->dim;
    int fy = c.y + c.h - S(28);
    gfx_icon(ICON_FLAME, x + S(7), fy + S(8), S(14), flame);
    trnf(line, sizeof line, "%d day", "%d days", h.streak);
    gfx_text(app.f_small_bold, line, x + S(20), fy, h.read_today ? t->text : t->dim, ALIGN_LEFT, w - S(20));
}

static void draw_sidebar(void)
{
    const Theme *t = theme();
    int w = lib_side_w();
    if (!w)
        return;
    int top = lib_top_h();
    if (!lib_side_docked()) {
        gfx_fill_a(w, top, app.w - w, app.h - top, (SDL_Color){ 0, 0, 0, 255 }, 70);
        for (int k = 1; k <= 3; k++)
            gfx_fill_a(w, top, S(k * 2), app.h - top, (SDL_Color){ 0, 0, 0, 255 }, 20);
    }
    gfx_fill(0, top, w, app.h - top, t->side);
    gfx_fill(w - 1, top, 1, app.h - top, gfx_mix(t->side, t->line, 0.85f));
    SideRow rows[MAX_SIDE_ROWS];
    int n = side_rows(rows);
    SDL_Rect clip = { 0, top, w - 1, side_bottom() - top };
    SDL_RenderSetClipRect(app.ren, &clip);
    for (int i = 0; i < n; i++)
        if (rows[i].r.y + rows[i].r.h > top && rows[i].r.y < side_bottom())
            draw_side_row(&rows[i]);
    SDL_RenderSetClipRect(app.ren, NULL);
    if (card_visible())
        draw_today_card();
}

void shell_draw(void)
{
    draw_sidebar();
    draw_topbar();
}

int shell_hit_side(int mx, int my)
{
    return lib_side_w() && mx < lib_side_w() && my >= lib_top_h();
}

void shell_scroll(int dy)
{
    SideRow rows[MAX_SIDE_ROWS];
    int n = side_rows(rows);
    int content = rows[n - 1].r.y + rows[n - 1].r.h + L.side_scroll - lib_top_h() + S(12);
    int view = side_bottom() - lib_top_h();
    L.side_scroll = CLAMP(L.side_scroll + dy, 0, MAX(0, content - view));
    app.dirty = 1;
}

static void side_click(int mx, int my, int button)
{
    if (card_visible()) {
        SDL_Rect c = card_rect();
        if (gfx_hit(&c, mx, my)) {
            lib_set_page(PAGE_HABITS);
            return;
        }
    }
    if (my >= side_bottom())
        return;
    SideRow rows[MAX_SIDE_ROWS];
    int n = side_rows(rows);
    for (int i = 0; i < n; i++) {
        if (!gfx_hit(&rows[i].r, mx, my))
            continue;
        SideRow *r = &rows[i];
        switch (r->kind) {
        case SR_LIB:
            db.set.side_library = !db.set.side_library;
            store_touch();
            break;
        case SR_COLLS:
            db.set.side_collections = !db.set.side_collections;
            store_touch();
            break;
        case SR_CAT: lib_set_category(r->id); break;
        case SR_COLL:
            if (button == SDL_BUTTON_RIGHT)
                lib_collection_menu(db.colls.v[r->id], mx, my);
            else
                lib_enter_collection(db.colls.v[r->id]);
            break;
        case SR_NEW_COLL: lib_new_collection(); break;
        case SR_NOTES: lib_set_page(PAGE_NOTES); break;
        case SR_HABITS: lib_set_page(PAGE_HABITS); break;
        }
        shell_scroll(0);
        app.dirty = 1;
        return;
    }
}

int shell_click(int mx, int my, int button)
{
    if (my < lib_top_h()) {
        TopBar tb = topbar();
        if (L.search_focus && !gfx_hit(&tb.search, mx, my))
            lib_focus_search(0);
        if (tb.burger.w && gfx_hit(&tb.burger, mx, my))
            L.side_open = !L.side_open;
        else if (gfx_hit(&tb.logo, mx, my)) {
            lib_set_query("");
            lib_set_category(CAT_ALL);
        } else if (gfx_hit(&tb.search, mx, my)) {
            if (L.query[0] && !L.search_focus && mx > tb.search.x + tb.search.w - S(34))
                lib_set_query("");
            else
                lib_focus_search(1);
        } else if (gfx_hit(&tb.filter, mx, my))
            lib_filter_menu(tb.filter.x, tb.filter.y + tb.filter.h + S(6));
        else if (gfx_hit(&tb.sort, mx, my))
            lib_sort_menu(tb.sort.x, tb.sort.y + tb.sort.h + S(6));
        else if (gfx_hit(&tb.view, mx, my))
            lib_view_menu(tb.view.x, tb.view.y + tb.view.h + S(6));
        else if (gfx_hit(&tb.add, mx, my))
            library_add_books();
        else if (gfx_hit(&tb.kebab, mx, my))
            lib_main_menu(app.w - S(330), lib_top_h());
        app.dirty = 1;
        return 1;
    }
    if (shell_hit_side(mx, my)) {
        if (L.search_focus)
            lib_focus_search(0);
        side_click(mx, my, button);
        if (!lib_side_docked() && L.side_open && button == SDL_BUTTON_LEFT) {
            SideRow rows[MAX_SIDE_ROWS];
            int n = side_rows(rows);
            for (int i = 0; i < n; i++)
                if (gfx_hit(&rows[i].r, mx, my) && rows[i].kind != SR_LIB && rows[i].kind != SR_COLLS)
                    L.side_open = 0;
        }
        return 1;
    }
    return 0;
}
