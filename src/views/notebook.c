#include "library_int.h"

#include "core/export.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BOOKS 4096

static struct {
    int sel;
    int left_scroll;
    int right_scroll;
    int detail;
} N;

typedef struct {
    BookRec *rec;
    int notes;
    int highlights;
} NoteBook;

static int ann_visible(const Annot *a, const char *q)
{
    if (a->kind == ANN_BOOKMARK)
        return 0;
    if (!q || !*q)
        return 1;
    int hit = 0;
    if (a->text) {
        char *f = fold_text(a->text, NULL);
        hit = strstr(f, q) != NULL;
        free(f);
    }
    if (!hit && a->note) {
        char *f = fold_text(a->note, NULL);
        hit = strstr(f, q) != NULL;
        free(f);
    }
    return hit;
}

static int cmp_books(const void *x, const void *y)
{
    const NoteBook *a = x, *b = y;
    long la = a->rec->opened, lb = b->rec->opened;
    if (la != lb)
        return la < lb ? 1 : -1;
    return strcmp(a->rec->path, b->rec->path);
}

static int collect(NoteBook *out, int max)
{
    char *q = L.query[0] ? fold_text(L.query, NULL) : NULL;
    int n = 0;
    for (int i = 0; i < db.books.n && n < max; i++) {
        BookRec *b = db.books.v[i];
        if (b->hidden)
            continue;
        NoteBook nb = { b, 0, 0 };
        int title_hit = 0;
        if (q && b->title) {
            char *f = fold_text(b->title, NULL);
            title_hit = strstr(f, q) != NULL;
            free(f);
        }
        for (int k = 0; k < b->ann.n; k++) {
            if (!ann_visible(&b->ann.v[k], title_hit ? NULL : q))
                continue;
            nb.notes += b->ann.v[k].kind == ANN_NOTE || b->ann.v[k].note;
            nb.highlights += b->ann.v[k].kind == ANN_HIGHLIGHT;
        }
        if (nb.notes + nb.highlights)
            out[n++] = nb;
    }
    free(q);
    if (n > 1)
        qsort(out, (size_t)n, sizeof *out, cmp_books);
    return n;
}

void notebook_reset(void)
{
    N.sel = 0;
    N.left_scroll = 0;
    N.right_scroll = 0;
    N.detail = 0;
}

static int split(SDL_Rect area)
{
    return area.w >= S(680);
}

static SDL_Rect left_pane(SDL_Rect area)
{
    if (!split(area))
        return N.detail ? (SDL_Rect){ 0, 0, 0, 0 } : area;
    int w = CLAMP(area.w * 34 / 100, S(260), S(360));
    return (SDL_Rect){ area.x, area.y, w, area.h };
}

static SDL_Rect right_pane(SDL_Rect area)
{
    if (!split(area))
        return N.detail ? area : (SDL_Rect){ 0, 0, 0, 0 };
    SDL_Rect l = left_pane(area);
    return (SDL_Rect){ l.x + l.w, area.y, area.w - l.w, area.h };
}

static int head_h(void)
{
    return S(64);
}

static int row_h(void)
{
    return S(88);
}

static void draw_left(SDL_Rect p, NoteBook *books, int n)
{
    const Theme *t = theme();
    if (!p.w)
        return;
    gfx_fill(p.x, p.y, p.w, p.h, t->side);
    gfx_fill(p.x + p.w - 1, p.y, 1, p.h, t->line);
    gfx_text(app.f_large, _("Notes and highlights"), p.x + S(20), p.y + S(20), t->text, ALIGN_LEFT, p.w - S(40));
    int y = p.y + head_h() - N.left_scroll;
    SDL_Rect clip = { p.x, p.y + head_h(), p.w - 1, p.h - head_h() };
    SDL_RenderSetClipRect(app.ren, &clip);
    for (int i = 0; i < n; i++, y += row_h()) {
        if (y + row_h() < clip.y || y > clip.y + clip.h)
            continue;
        SDL_Rect r = { p.x + S(8), y, p.w - S(16), row_h() - S(6) };
        int on = i == N.sel;
        if (on)
            gfx_round(r.x, r.y, r.w, r.h, S(10), t->pill);
        else if (gfx_hit(&r, L.mouse_x, L.mouse_y))
            gfx_round(r.x, r.y, r.w, r.h, S(10), t->bar);
        Item *it = lib_item_by_path(books[i].rec->path);
        int ch = r.h - S(16), cw = ch * 2 / 3, x = r.x + S(10);
        if (it)
            lib_draw_cover(it, x, r.y + S(8), cw, ch, 0, 0);
        else
            gfx_round(x, r.y + S(8), cw, ch, S(3), gfx_mix(t->accent, t->paper, 0.8f));
        int tx = x + cw + S(14), tw = r.x + r.w - tx - S(10);
        const char *title = books[i].rec->title ? books[i].rec->title : path_base(books[i].rec->path);
        gfx_text(app.f_small_bold, title, tx, r.y + S(12), t->text, ALIGN_LEFT, tw);
        int ay = r.y + S(14) + gfx_font_h(app.f_small_bold);
        if (books[i].rec->author)
            gfx_text(app.f_small, books[i].rec->author, tx, ay, t->dim, ALIGN_LEFT, tw);
        char line[96];
        char hl[48], nt[48];
        snprintf(line, sizeof line, "%s · %s", trnf(hl, sizeof hl, "%d highlight", "%d highlights", books[i].highlights),
                 trnf(nt, sizeof nt, "%d note", "%d notes", books[i].notes));
        gfx_text(app.f_small, line, tx, r.y + r.h - S(12) - gfx_font_h(app.f_small), on ? t->accent : t->dim, ALIGN_LEFT, tw);
    }
    SDL_RenderSetClipRect(app.ren, NULL);
    if (!n) {
        const char *msg = L.query[0] ? _("No notes found") : _("No highlights yet");
        gfx_text(app.f_bold, msg, p.x + p.w / 2, p.y + S(120), t->text, ALIGN_CENTER, p.w - S(32));
        gfx_text_box(app.f_small, _("Select a passage while reading to highlight it or add a note."), p.x + S(24),
                     p.y + S(150), p.w - S(48), 3, t->dim);
    }
}

static int flow_h(TTF_Font *f, const char *s, int w)
{
    Flow fl = { f, NULL, theme()->text, theme()->text, 0, 0, S(3), 0 };
    return gfx_flow(&fl, s, 0, 0, w, 0);
}

static int card_h(const Annot *a, int w)
{
    int h = S(18);
    if (a->text && *a->text)
        h += flow_h(app.f_normal, a->text, w) + S(10);
    if (a->note && *a->note)
        h += flow_h(app.f_small, a->note, w - S(14)) + S(16);
    return h + gfx_font_h(app.f_small) + S(16);
}

static SDL_Rect export_button(SDL_Rect p)
{
    int w = gfx_text_w(app.f_small_bold, _("Export")) + S(28);
    return (SDL_Rect){ p.x + p.w - w - S(24), p.y + S(18), w, S(32) };
}

static SDL_Rect back_button(SDL_Rect p)
{
    return (SDL_Rect){ p.x + S(8), p.y + S(12), S(40), S(40) };
}

static int right_content(SDL_Rect p, BookRec *b, int w)
{
    char *q = L.query[0] ? fold_text(L.query, NULL) : NULL;
    int h = head_h() + S(40);
    for (int k = 0; k < b->ann.n; k++)
        if (ann_visible(&b->ann.v[k], q))
            h += card_h(&b->ann.v[k], w) + S(12);
    free(q);
    (void)p;
    return h + S(20);
}

static int text_w(SDL_Rect p)
{
    return MIN(p.w - S(48), S(760)) - S(40);
}

static void draw_right(SDL_Rect p, NoteBook *nb)
{
    const Theme *t = theme();
    if (!p.w || !nb)
        return;
    BookRec *b = nb->rec;
    int pad = S(24), x = p.x + pad;
    if (!split(lib_content())) {
        SDL_Rect bb = back_button(p);
        gfx_icon(ICON_CHEVRON_LEFT, bb.x + bb.w / 2, bb.y + bb.h / 2, S(22), t->accent);
        x = bb.x + bb.w + S(6);
    }
    SDL_Rect ex = export_button(p);
    int hov = gfx_hit(&ex, L.mouse_x, L.mouse_y);
    gfx_round(ex.x, ex.y, ex.w, ex.h, ex.h / 2, gfx_mix(t->card, t->accent, hov ? 0.2f : 0.12f));
    gfx_text(app.f_small_bold, _("Export"), ex.x + ex.w / 2, ex.y + (ex.h - gfx_font_h(app.f_small_bold)) / 2, t->accent,
             ALIGN_CENTER, 0);
    const char *title = b->title ? b->title : path_base(b->path);
    gfx_text(app.f_large, title, x, p.y + S(14), t->text, ALIGN_LEFT, ex.x - x - S(16));
    char sub[300];
    char hl[48], nt[48];
    snprintf(sub, sizeof sub, "%s%s%s · %s", b->author ? b->author : "", b->author ? "  ·  " : "",
             trnf(hl, sizeof hl, "%d highlight", "%d highlights", nb->highlights),
             trnf(nt, sizeof nt, "%d note", "%d notes", nb->notes));
    gfx_text(app.f_small, sub, x, p.y + S(18) + gfx_font_h(app.f_large), t->dim, ALIGN_LEFT, ex.x - x - S(16));
    gfx_fill(p.x + pad, p.y + head_h() + S(8), p.w - 2 * pad, 1, t->line);
    int cw = text_w(p);
    int card_x = p.x + pad, card_w = cw + S(40);
    int y = p.y + head_h() + S(24) - N.right_scroll;
    SDL_Rect clip = { p.x, p.y + head_h() + S(9), p.w, p.h - head_h() - S(9) };
    SDL_RenderSetClipRect(app.ren, &clip);
    char *q = L.query[0] ? fold_text(L.query, NULL) : NULL;
    for (int k = 0; k < b->ann.n; k++) {
        const Annot *a = &b->ann.v[k];
        if (!ann_visible(a, q))
            continue;
        int h = card_h(a, cw);
        if (y + h >= clip.y && y <= clip.y + clip.h) {
            SDL_Rect r = { card_x, y, card_w, h };
            int over = gfx_hit(&r, L.mouse_x, L.mouse_y) && gfx_hit(&clip, L.mouse_x, L.mouse_y);
            gfx_round(r.x, r.y + S(1), r.w, r.h, S(10), gfx_mix(t->line, t->canvas, 0.4f));
            gfx_round(r.x, r.y, r.w, r.h, S(10), over ? gfx_mix(t->card, t->pill, 0.35f) : t->card);
            SDL_Color bar = a->kind == ANN_HIGHLIGHT ? HL_RGB[CLAMP(a->color, 0, HL_COLORS - 1)] : t->accent;
            gfx_round(r.x + S(10), r.y + S(14), S(5), r.h - S(28), S(2), bar);
            int ty = r.y + S(16), tx = r.x + S(28);
            if (a->text && *a->text) {
                ty += gfx_text_box(app.f_normal, a->text, tx, ty, cw - S(8), 0, t->text) + S(10);
            }
            if (a->note && *a->note) {
                int nh = flow_h(app.f_small, a->note, cw - S(22));
                gfx_round(tx, ty, cw - S(8), nh + S(12), S(6), gfx_mix(t->pill, t->card, 0.4f));
                gfx_text_box(app.f_small, a->note, tx + S(8), ty + S(6), cw - S(22), 0, t->text);
                ty += nh + S(16);
            }
            char foot[160], date[64];
            format_date_short(a->created, date, sizeof date);
            snprintf(foot, sizeof foot, _("%s  ·  Page %d  ·  %s"), a->kind == ANN_NOTE ? _("Note") : trc("annotation kind", "Highlight"), a->page + 1, date);
            gfx_text(app.f_small, foot, tx, ty + S(2), t->dim, ALIGN_LEFT, cw);
        }
        y += h + S(12);
    }
    free(q);
    SDL_RenderSetClipRect(app.ren, NULL);
}

void notebook_draw(SDL_Rect area)
{
    static NoteBook books[MAX_BOOKS];
    int n = collect(books, MAX_BOOKS);
    N.sel = CLAMP(N.sel, 0, MAX(0, n - 1));
    draw_left(left_pane(area), books, n);
    if (n)
        draw_right(right_pane(area), &books[N.sel]);
}

static void clamp_scrolls(SDL_Rect area)
{
    static NoteBook books[MAX_BOOKS];
    int n = collect(books, MAX_BOOKS);
    SDL_Rect lp = left_pane(area), rp = right_pane(area);
    int lmax = MAX(0, head_h() + n * row_h() + S(16) - area.h);
    N.left_scroll = CLAMP(N.left_scroll, 0, lmax);
    if (n && rp.w) {
        int rmax = MAX(0, right_content(rp, books[CLAMP(N.sel, 0, n - 1)].rec, text_w(rp)) - area.h);
        N.right_scroll = CLAMP(N.right_scroll, 0, rmax);
    } else {
        N.right_scroll = 0;
    }
    (void)lp;
}

void notebook_scroll(int dy)
{
    SDL_Rect area = lib_content();
    SDL_Rect lp = left_pane(area);
    if (lp.w && gfx_hit(&lp, L.mouse_x, L.mouse_y))
        N.left_scroll += dy;
    else
        N.right_scroll += dy;
    clamp_scrolls(area);
    app.dirty = 1;
}

static void select_book(int i, int n)
{
    if (!n)
        return;
    int prev = N.sel;
    N.sel = CLAMP(i, 0, n - 1);
    if (N.sel != prev)
        N.right_scroll = 0;
    SDL_Rect area = lib_content();
    int y = head_h() + N.sel * row_h() - N.left_scroll;
    if (y < head_h())
        N.left_scroll -= head_h() - y;
    else if (y + row_h() > area.h)
        N.left_scroll += y + row_h() - area.h;
    clamp_scrolls(area);
    app.dirty = 1;
}

static void open_annot(BookRec *b, int index)
{
    if (!reader_open(b->path)) {
        gfx_toast(_("Could not open the book"));
        return;
    }
    reader_jump_annot(index);
}

static void export_book(BookRec *b)
{
    char out[PATH_MAX];
    if (export_notebook(b, out, sizeof out) >= 0)
        gfx_toast(_("Notes exported to %s"), out);
    else
        gfx_toast(_("Failed to export notes"));
}

int notebook_click(SDL_Rect area, int mx, int my, int button)
{
    static NoteBook books[MAX_BOOKS];
    int n = collect(books, MAX_BOOKS);
    SDL_Rect lp = left_pane(area), rp = right_pane(area);
    if (lp.w && gfx_hit(&lp, mx, my)) {
        if (my < lp.y + head_h())
            return 1;
        int i = (my - lp.y - head_h() + N.left_scroll) / row_h();
        if (i >= 0 && i < n) {
            select_book(i, n);
            if (!split(area))
                N.detail = 1;
            if (button == SDL_BUTTON_RIGHT) {
                Item *it = lib_item_by_path(books[i].rec->path);
                if (it)
                    for (int k = 0; k < lib_count(); k++)
                        if (lib_item_at(k) == it)
                            lib_book_menu(k, mx, my);
            }
        }
        return 1;
    }
    if (!rp.w || !n || !gfx_hit(&rp, mx, my))
        return 0;
    BookRec *b = books[N.sel].rec;
    SDL_Rect ex = export_button(rp);
    if (gfx_hit(&ex, mx, my)) {
        export_book(b);
        return 1;
    }
    if (!split(area)) {
        SDL_Rect bb = back_button(rp);
        if (gfx_hit(&bb, mx, my)) {
            N.detail = 0;
            app.dirty = 1;
            return 1;
        }
    }
    if (my < rp.y + head_h() + S(9))
        return 1;
    int cw = text_w(rp), y = rp.y + head_h() + S(24) - N.right_scroll;
    char *q = L.query[0] ? fold_text(L.query, NULL) : NULL;
    int hit = -1;
    for (int k = 0; k < b->ann.n && hit < 0; k++) {
        if (!ann_visible(&b->ann.v[k], q))
            continue;
        int h = card_h(&b->ann.v[k], cw);
        if (my >= y && my < y + h && mx >= rp.x + S(24) && mx < rp.x + S(24) + cw + S(40))
            hit = k;
        y += h + S(12);
    }
    free(q);
    if (hit >= 0 && button == SDL_BUTTON_LEFT)
        open_annot(b, hit);
    return 1;
}

int notebook_key(SDL_Keycode k, Uint16 mod)
{
    (void)mod;
    static NoteBook books[MAX_BOOKS];
    int n = collect(books, MAX_BOOKS);
    SDL_Rect area = lib_content();
    switch (k) {
    case SDLK_UP: select_book(N.sel - 1, n); return 1;
    case SDLK_DOWN: select_book(N.sel + 1, n); return 1;
    case SDLK_HOME: select_book(0, n); return 1;
    case SDLK_END: select_book(n - 1, n); return 1;
    case SDLK_PAGEDOWN:
    case SDLK_SPACE:
        N.right_scroll += area.h * 3 / 4;
        clamp_scrolls(area);
        app.dirty = 1;
        return 1;
    case SDLK_PAGEUP:
        N.right_scroll -= area.h * 3 / 4;
        clamp_scrolls(area);
        app.dirty = 1;
        return 1;
    case SDLK_RIGHT:
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        if (!n)
            return 0;
        if (!split(area) && !N.detail) {
            N.detail = 1;
            app.dirty = 1;
            return 1;
        }
        for (int i = 0; i < books[N.sel].rec->ann.n; i++)
            if (ann_visible(&books[N.sel].rec->ann.v[i], NULL)) {
                open_annot(books[N.sel].rec, i);
                break;
            }
        return 1;
    case SDLK_LEFT:
        if (N.detail) {
            N.detail = 0;
            app.dirty = 1;
            return 1;
        }
        return 0;
    case SDLK_x:
        if (n)
            export_book(books[N.sel].rec);
        return 1;
    }
    return 0;
}
