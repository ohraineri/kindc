#include "reader_int.h"

#include "core/dict.h"
#include "core/export.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int ann_page(const Annot *a)
{
    if (doc_reflowable(R.doc) && a->layout != doc_layout_key(R.doc)) {
        int p = doc_find_mark(R.doc, a->mark);
        if (p >= 0)
            return p;
    }
    return CLAMP(a->page, 0, reader_pages() - 1);
}

int reader_jump_annot(int index)
{
    if (!R.doc || !R.rec || index < 0 || index >= R.rec->ann.n)
        return 0;
    reader_go(ann_page(&R.rec->ann.v[index]), 1);
    return 1;
}

static int toc_count(ListSheet *l)
{
    (void)l;
    return doc_toc_count(R.doc);
}

static void toc_row(ListSheet *l, int i, ListRow *out)
{
    (void)l;
    const DocTocEntry *e = doc_toc(R.doc, i);
    snprintf(out->title, sizeof out->title, "%s", e->title);
    if (e->page >= 0)
        snprintf(out->right, sizeof out->right, "%d", e->page + 1);
    out->indent = MIN(e->level, 6);
    out->accent = i == doc_chapter_index(R.doc, R.page);
    out->dim = e->page < 0;
}

static void toc_activate(ListSheet *l, int i)
{
    const DocTocEntry *e = doc_toc(R.doc, i);
    if (!e || e->page < 0)
        return;
    sheet_close(&l->base);
    R.chrome = 0;
    reader_go(e->page, 1);
}

static const ListOps TOC_OPS = { toc_count, toc_row, toc_activate, NULL, NULL, NULL, NULL };

void panel_toc(void)
{
    if (!doc_toc_count(R.doc)) {
        gfx_toast(_("This book has no table of contents"));
        return;
    }
    ListSheet *l = list_open(_("Contents"), &TOC_OPS, NULL, 1);
    snprintf(l->subtitle, sizeof l->subtitle, "%s", doc_title(R.doc));
    snprintf(l->footer, sizeof l->footer, "%s", _("Enter go · Esc close"));
    int cur = doc_chapter_index(R.doc, R.page);
    list_center(l, cur < 0 ? 0 : cur);
}

static const char *const NOTE_FILTERS[4] = { N_("All"), N_("Highlights"), N_("Notes"), N_("Bookmarks") };

static struct {
    int filter;
    VEC(int) map;
} notes;

static void notes_rebuild(void)
{
    notes.map.n = 0;
    for (int i = 0; i < R.rec->ann.n; i++) {
        AnnKind k = R.rec->ann.v[i].kind;
        int ok = notes.filter == 0 || (notes.filter == 1 && k == ANN_HIGHLIGHT) ||
                 (notes.filter == 2 && (k == ANN_NOTE || (k == ANN_HIGHLIGHT && R.rec->ann.v[i].note))) ||
                 (notes.filter == 3 && k == ANN_BOOKMARK);
        if (ok)
            vec_push(&notes.map, i);
    }
}

static void notes_subtitle(ListSheet *l)
{
    char hs[40], ns[40], bs[40];
    snprintf(l->subtitle, sizeof l->subtitle, _("%s · %s · %s · %s · filter: %s"), doc_title(R.doc),
             trnf(hs, sizeof hs, "%d highlight", "%d highlights", book_count_kind(R.rec, ANN_HIGHLIGHT)),
             trnf(ns, sizeof ns, "%d note", "%d notes", book_count_kind(R.rec, ANN_NOTE)),
             trnf(bs, sizeof bs, "%d bookmark", "%d bookmarks", book_count_kind(R.rec, ANN_BOOKMARK)),
             _(NOTE_FILTERS[notes.filter]));
}

static int notes_count(ListSheet *l)
{
    notes_rebuild();
    notes_subtitle(l);
    return notes.map.n;
}

static void notes_row(ListSheet *l, int i, ListRow *out)
{
    (void)l;
    if (i >= notes.map.n)
        return;
    Annot *a = &R.rec->ann.v[notes.map.v[i]];
    int page = ann_page(a) + 1;
    char date[48];
    format_date_short(a->created, date, sizeof date);
    snprintf(out->right, sizeof out->right, "%s", date);
    switch (a->kind) {
    case ANN_HIGHLIGHT:
        snprintf(out->title, sizeof out->title, _("Highlight (%s) · Page %d"), _(HL_NAMES[a->color]), page);
        out->swatch = a->color;
        if (a->note)
            snprintf(out->sub, sizeof out->sub, _("“%s” \nNote: %s"), a->text ? a->text : "", a->note);
        else
            snprintf(out->sub, sizeof out->sub, "“%s”", a->text ? a->text : "");
        break;
    case ANN_NOTE:
        snprintf(out->title, sizeof out->title, _("Note · Page %d"), page);
        out->icon = ICON_NOTE + 1;
        snprintf(out->sub, sizeof out->sub, "%s \n“%s”", a->note ? a->note : "", a->text ? a->text : "");
        break;
    default:
        snprintf(out->title, sizeof out->title, _("Bookmark · Page %d"), page);
        out->icon = ICON_BOOKMARK + 1;
        const char *ch = doc_chapter_title(R.doc, page - 1);
        snprintf(out->sub, sizeof out->sub, "%s", ch ? ch : "");
    }
}

static void notes_activate(ListSheet *l, int i)
{
    if (i >= notes.map.n)
        return;
    int page = ann_page(&R.rec->ann.v[notes.map.v[i]]);
    sheet_close(&l->base);
    R.chrome = 0;
    reader_go(page, 1);
}

static int notes_key(ListSheet *l, int i, SDL_Keycode k, Uint16 mod)
{
    (void)mod;
    if (k == SDLK_f || k == SDLK_TAB) {
        notes.filter = (notes.filter + 1) % 4;
        l->sel = 0;
        l->top = 0;
        app.dirty = 1;
        return 1;
    }
    if (k == SDLK_s) {
        char out[PATH_MAX];
        if (export_notebook(R.rec, out, sizeof out) >= 0)
            gfx_toast(_("Notes exported to %s"), out);
        return 1;
    }
    if (i < 0 || i >= notes.map.n)
        return 0;
    int idx = notes.map.v[i];
    if (k == SDLK_DELETE || k == SDLK_x) {
        book_remove_annot(R.rec, idx);
        text_invalidate_geometry();
        gfx_toast(_("Removed"));
        list_clamp(l);
        app.dirty = 1;
        return 1;
    }
    if (k == SDLK_e && R.rec->ann.v[idx].kind != ANN_BOOKMARK) {
        panel_edit_note(idx);
        return 1;
    }
    return 0;
}

static const ListOps NOTES_OPS = { notes_count, notes_row, notes_activate, notes_key, NULL, NULL, NULL };

void panel_notes(void)
{
    notes.filter = 0;
    ListSheet *l = list_open(_("Notes and highlights"), &NOTES_OPS, NULL, 4);
    snprintf(l->footer, sizeof l->footer, "%s", _("Enter go · E edit note · Del delete · F filter · S export"));
    snprintf(l->empty, sizeof l->empty, "%s",
             _("No notes yet. Press and hold (or double click) on the text to highlight, and use B to bookmark the page."));
    int best = 0;
    notes_rebuild();
    for (int i = 0; i < notes.map.n; i++)
        if (ann_page(&R.rec->ann.v[notes.map.v[i]]) <= R.page)
            best = i;
    list_center(l, best);
}

static ListSheet *search_list;

static int search_count(ListSheet *l)
{
    (void)l;
    return R.search ? R.search->hits.n : 0;
}

static void search_row(ListSheet *l, int i, ListRow *out)
{
    (void)l;
    SearchHit *h = &R.search->hits.v[i];
    const char *ch = doc_chapter_title(R.doc, h->page);
    if (ch)
        snprintf(out->title, sizeof out->title, _("Page %d · %s"), h->page + 1, ch);
    else
        snprintf(out->title, sizeof out->title, _("Page %d"), h->page + 1);
    snprintf(out->sub, sizeof out->sub, "%s", h->snippet);
    out->mark_start = h->mark_start;
    out->mark_len = h->mark_len;
    out->accent = h->page >= R.page && h->page < R.page + R.spread;
}

static void search_activate(ListSheet *l, int i)
{
    R.search_hit = i;
    int page = R.search->hits.v[i].page;
    sheet_close(&l->base);
    R.chrome = 0;
    reader_go(page, 1);
}

static void search_status(ListSheet *l)
{
    Search *s = R.search;
    if (!s)
        return;
    if (s->done)
        snprintf(l->subtitle, sizeof l->subtitle, trn("“%s” · %d result%s", "“%s” · %d results%s", s->hits.n),
                 s->needle, s->hits.n, s->truncated ? _(" (limit reached)") : "");
    else
        snprintf(l->subtitle, sizeof l->subtitle, trn("“%s” · searching… %d%% · %d result", "“%s” · searching… %d%% · %d results", s->hits.n),
                 s->needle, s->pages ? s->next_page * 100 / s->pages : 100, s->hits.n);
    snprintf(l->empty, sizeof l->empty, "%s", s->done ? _("No results in this book.") : _("Searching…"));
}

static int search_idle(ListSheet *l)
{
    if (!R.search || R.search->done)
        return 0;
    search_step(R.search, R.doc, 12);
    search_status(l);
    app.dirty = 1;
    return 1;
}

static void search_destroy(ListSheet *l)
{
    if (search_list == l)
        search_list = NULL;
}

static const ListOps SEARCH_OPS = { search_count, search_row, search_activate, NULL, NULL, search_idle, search_destroy };

void panel_search_term(const char *term)
{
    char *t = xstrdup(term);
    squash_space(t);
    if (!*t) {
        free(t);
        return;
    }
    search_free(R.search);
    R.search = search_new(t, reader_pages());
    R.search_hit = -1;
    free(R.search_term);
    R.search_term = t;
    R.hits_key = 0;
    search_list = list_open(_("Search this book"), &SEARCH_OPS, NULL, 3);
    snprintf(search_list->footer, sizeof search_list->footer, "%s", _("Enter go · F3 next result · Esc close"));
    search_status(search_list);
}

static void search_submit(void *ctx, const char *text)
{
    (void)ctx;
    panel_search_term(text);
}

void panel_search_prompt(void)
{
    input_open(_("Search this book"), _("Word or phrase (ignores accents and case)"),
               R.search_term ? R.search_term : "", INPUT_TEXT, search_submit, NULL);
}

void panel_search_step(int dir)
{
    if (!R.search) {
        panel_search_prompt();
        return;
    }
    double until = now_ms() + 1500;
    while (!R.search->done && now_ms() < until)
        search_step(R.search, R.doc, 50);
    int n = R.search->hits.n, found = -1;
    if (dir > 0) {
        for (int i = 0; i < n && found < 0; i++)
            if (R.search->hits.v[i].page >= R.page + R.spread)
                found = i;
    } else {
        for (int i = n - 1; i >= 0 && found < 0; i--)
            if (R.search->hits.v[i].page < R.page)
                found = i;
    }
    if (found < 0) {
        gfx_toast(n ? _("No more results in that direction") : _("No results"));
        return;
    }
    R.search_hit = found;
    reader_go(R.search->hits.v[found].page, 1);
    gfx_toast(_("Result %d of %d%s"), found + 1, n, R.search->done ? "" : "+");
}

static void goto_submit(void *ctx, const char *text)
{
    (void)ctx;
    int n = reader_pages();
    size_t len = strlen(text);
    if (!len)
        return;
    int v = atoi(text);
    int p = text[len - 1] == '%' ? (int)lround((n - 1) * MIN(v, 100) / 100.0) : v - 1;
    if (p < 0 || p >= n) {
        gfx_toast(_("Invalid page (1–%d)"), n);
        return;
    }
    R.chrome = 0;
    reader_go(p, 1);
}

void panel_goto(void)
{
    char hint[128];
    snprintf(hint, sizeof hint, _("Page (1–%d) or percentage, e.g. 50%%"), reader_pages());
    input_open(_("Go to"), hint, "", INPUT_NUMBER, goto_submit, NULL);
}

static const char *const THEME_CHOICES[] = { N_("White"), N_("Sepia"), N_("Green"), N_("Black") };
static const char *const FACE_CHOICES[] = { N_("Publisher"), N_("Serif"), N_("Sans serif"), N_("Mono") };
static const char *const SIZE_CHOICES[] = { "8 pt", "9 pt", "10 pt", "11 pt", "12 pt", N_("13.5 pt"),
                                            "15 pt", "17 pt", "19 pt", "22 pt", "25 pt", "29 pt" };
static const char *const SPACING_CHOICES[] = { N_("Compact"), N_("Normal"), N_("Spacious") };
static const char *const MARGIN_CHOICES[] = { N_("Narrow"), N_("Medium"), N_("Wide") };
static const char *const ALIGN_CHOICES[] = { N_("Publisher"), N_("Justified"), N_("Left") };
static const char *const COLUMN_CHOICES[] = { N_("Auto"), N_("One"), N_("Two") };
static const char *const FIT_CHOICES[] = { N_("Page"), N_("Width") };
static const char *const CROP_CHOICES[] = { N_("Keep"), N_("Crop") };
static const char *const LEVEL_CHOICES[] = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10" };
static const char *const PROGRESS_CHOICES[] = { N_("Page"), N_("Location"), N_("Chapter"), N_("Book"), N_("Nothing") };
static const char *const CLOCK_CHOICES[] = { N_("Hide"), N_("Show") };

static int brightness_index;

static void settings_changed(void *ctx, int row)
{
    (void)ctx;
    if (row < 0)
        return;
    db.set.brightness = CLAMP(brightness_index + 1, 1, 10);
    store_touch();
    reader_apply_settings();
}

void panel_settings(void)
{
    OptionRow rows[16];
    int n = 0;
    brightness_index = db.set.brightness - 1;
    rows[n++] = (OptionRow){ N_("Theme"), THEME_CHOICES, 4, &db.set.theme };
    if (doc_reflowable(R.doc)) {
        rows[n++] = (OptionRow){ N_("Font"), FACE_CHOICES, 4, &db.set.font_face };
        rows[n++] = (OptionRow){ N_("Size"), SIZE_CHOICES, 12, &db.set.font_size };
        rows[n++] = (OptionRow){ N_("Spacing"), SPACING_CHOICES, 3, &db.set.line_spacing };
        rows[n++] = (OptionRow){ N_("Margins"), MARGIN_CHOICES, 3, &db.set.margins };
        rows[n++] = (OptionRow){ N_("Alignment"), ALIGN_CHOICES, 3, &db.set.align };
    } else {
        rows[n++] = (OptionRow){ N_("Fit"), FIT_CHOICES, 2, &db.set.fit_width };
        rows[n++] = (OptionRow){ N_("White margins"), CROP_CHOICES, 2, &db.set.crop };
    }
    rows[n++] = (OptionRow){ N_("Pages on screen"), COLUMN_CHOICES, 3, &db.set.columns };
    rows[n++] = (OptionRow){ N_("Brightness"), LEVEL_CHOICES + 1, 10, &brightness_index };
    rows[n++] = (OptionRow){ N_("Warm light"), LEVEL_CHOICES, 11, &db.set.warmth };
    rows[n++] = (OptionRow){ N_("Progress"), PROGRESS_CHOICES, 5, &db.set.progress_mode };
    rows[n++] = (OptionRow){ N_("Clock"), CLOCK_CHOICES, 2, &db.set.show_clock };
    options_open(_("Aa  Display"), rows, n, settings_changed, NULL);
}

#define THUMBS 72

typedef struct {
    int page;
    unsigned key;
    unsigned stamp;
    SDL_Texture *tex;
    int w, h;
} Thumb;

typedef struct {
    Sheet base;
    int sel;
    int top_row;
    Thumb th[THUMBS];
    unsigned tick;
} Overview;

static void ov_layout(Sheet *s)
{
    s->r = (SDL_Rect){ S(10), S(10), app.w - S(20), app.h - S(20) };
}

static void ov_geom(const Overview *o, int *cols, int *rows, int *cw, int *ch, int *tw, int *th)
{
    float aspect = R.nshown && R.shown[0].view.w > 0 ? (float)R.shown[0].view.h / R.shown[0].view.w : 1.414f;
    *tw = aspect < 1.0f ? S(150) : S(112);
    *th = CLAMP((int)(*tw * aspect), S(60), S(170));
    *cw = *tw + S(26);
    *ch = *th + S(42);
    *cols = MAX(1, (o->base.r.w - S(30)) / *cw);
    *rows = MAX(1, (o->base.r.h - panel_header_h() - S(16)) / *ch);
}

static SDL_Rect ov_cell(const Overview *o, int page)
{
    int cols, rows, cw, ch, tw, th;
    ov_geom(o, &cols, &rows, &cw, &ch, &tw, &th);
    int x0 = o->base.r.x + (o->base.r.w - cols * cw) / 2;
    int idx = page - o->top_row * cols;
    return (SDL_Rect){ x0 + (idx % cols) * cw, o->base.r.y + panel_header_h() + S(12) + (idx / cols) * ch, cw, ch };
}

static void ov_fix(Overview *o)
{
    int cols, rows, cw, ch, tw, th;
    ov_geom(o, &cols, &rows, &cw, &ch, &tw, &th);
    int n = reader_pages();
    o->sel = CLAMP(o->sel, 0, n - 1);
    int row = o->sel / cols;
    if (row < o->top_row)
        o->top_row = row;
    if (row >= o->top_row + rows)
        o->top_row = row - rows + 1;
    int max_row = MAX(0, (n + cols - 1) / cols - rows);
    o->top_row = CLAMP(o->top_row, 0, max_row);
}

static Thumb *ov_find(Overview *o, int page, unsigned key)
{
    for (int i = 0; i < THUMBS; i++)
        if (o->th[i].tex && o->th[i].page == page && o->th[i].key == key)
            return &o->th[i];
    return NULL;
}

static void ov_draw(Sheet *s)
{
    Overview *o = (Overview *)s;
    const Theme *t = theme();
    ov_layout(s);
    ov_fix(o);
    char sub[96];
    snprintf(sub, sizeof sub, _("Page %d of %d · Enter opens · arrows move"), o->sel + 1, reader_pages());
    panel_draw(s, _("Overview"), sub);
    int cols, rows, cw, ch, tw, th;
    ov_geom(o, &cols, &rows, &cw, &ch, &tw, &th);
    unsigned key = reader_render_key();
    int first = o->top_row * cols, last = MIN(reader_pages(), first + cols * rows);
    for (int p = first; p < last; p++) {
        SDL_Rect c = ov_cell(o, p);
        int bx = c.x + (cw - tw) / 2, by = c.y;
        Thumb *tb = ov_find(o, p, key);
        int dx = bx, dy = by, dw = tw, dh = th;
        if (tb) {
            float sc = fminf((float)tw / tb->w, (float)th / tb->h);
            dw = (int)(tb->w * sc);
            dh = (int)(tb->h * sc);
            dx = bx + (tw - dw) / 2;
            dy = by + (th - dh) / 2;
            SDL_Rect d = { dx, dy, dw, dh };
            SDL_RenderCopy(app.ren, tb->tex, NULL, &d);
        } else {
            gfx_fill(dx, dy, dw, dh, t->bar);
        }
        gfx_frame(dx, dy, dw, dh, 1, t->line);
        if (p >= R.page && p < R.page + R.spread)
            gfx_frame(dx - S(2), dy - S(2), dw + S(4), dh + S(4), S(2), t->dim);
        if (p == o->sel)
            gfx_frame(dx - S(5), dy - S(5), dw + S(10), dh + S(10), S(3), t->accent);
        if (reader_is_bookmarked(p)) {
            float x0 = (float)(dx + dw - S(18)), x1 = (float)(dx + dw - S(6)), y1 = (float)(dy + S(20));
            float xy[10] = { x0, (float)dy, x1, (float)dy, x1, y1, (x0 + x1) / 2, y1 - S(5), x0, y1 };
            gfx_poly(xy, 5, t->accent);
        }
        char num[16];
        snprintf(num, sizeof num, "%d", p + 1);
        gfx_text(app.f_small, num, c.x + cw / 2, by + th + S(8), p == o->sel ? t->accent : t->dim, ALIGN_CENTER, 0);
    }
}

static int ov_idle(Sheet *s)
{
    Overview *o = (Overview *)s;
    int cols, rows, cw, ch, tw, th;
    ov_geom(o, &cols, &rows, &cw, &ch, &tw, &th);
    unsigned key = reader_render_key();
    int first = o->top_row * cols, last = MIN(reader_pages(), first + cols * rows);
    for (int p = first; p < last; p++) {
        if (ov_find(o, p, key))
            continue;
        Bitmap bm;
        if (!doc_render(R.doc, p, tw, th, 0, 0, 1.0f, &bm, NULL))
            continue;
        reader_filter_bitmap(&bm);
        Thumb *v = &o->th[0];
        for (int i = 0; i < THUMBS; i++) {
            Thumb *c = &o->th[i];
            if (!c->tex) {
                v = c;
                break;
            }
            if (c->stamp < v->stamp)
                v = c;
        }
        if (v->tex)
            SDL_DestroyTexture(v->tex);
        v->tex = gfx_texture(&bm);
        v->w = bm.w;
        v->h = bm.h;
        v->page = p;
        v->key = key;
        v->stamp = ++o->tick;
        bitmap_free(&bm);
        app.dirty = 1;
        return 1;
    }
    return 0;
}

static int ov_event(Sheet *s, const SDL_Event *e)
{
    Overview *o = (Overview *)s;
    int cols, rows, cw, ch, tw, th, x, y;
    ov_geom(o, &cols, &rows, &cw, &ch, &tw, &th);
    switch (e->type) {
    case SDL_KEYDOWN:
        switch (e->key.keysym.sym) {
        case SDLK_LEFT: o->sel--; break;
        case SDLK_RIGHT: o->sel++; break;
        case SDLK_UP: o->sel -= cols; break;
        case SDLK_DOWN: o->sel += cols; break;
        case SDLK_PAGEUP: o->sel -= cols * rows; break;
        case SDLK_PAGEDOWN: o->sel += cols * rows; break;
        case SDLK_HOME: o->sel = 0; break;
        case SDLK_END: o->sel = reader_pages() - 1; break;
        case SDLK_o: sheet_close(s); return 1;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: {
            int p = o->sel;
            sheet_close(s);
            R.chrome = 0;
            reader_go(p, 1);
            return 1;
        }
        default: return 0;
        }
        ov_fix(o);
        app.dirty = 1;
        return 1;
    case SDL_MOUSEWHEEL:
        o->top_row -= e->wheel.y;
        o->top_row = CLAMP(o->top_row, 0, MAX(0, (reader_pages() + cols - 1) / cols - rows));
        o->sel = CLAMP(o->sel, o->top_row * cols, (o->top_row + rows) * cols - 1);
        app.dirty = 1;
        return 1;
    case SDL_MOUSEBUTTONUP:
        gfx_mouse(e, &x, &y);
        if (panel_close_hit(s, x, y)) {
            sheet_close(s);
            return 1;
        }
        for (int p = o->top_row * cols; p < MIN(reader_pages(), (o->top_row + rows) * cols); p++) {
            SDL_Rect c = ov_cell(o, p);
            if (gfx_hit(&c, x, y)) {
                sheet_close(s);
                R.chrome = 0;
                reader_go(p, 1);
                return 1;
            }
        }
        return 1;
    }
    return 1;
}

static void ov_destroy(Sheet *s)
{
    Overview *o = (Overview *)s;
    for (int i = 0; i < THUMBS; i++)
        if (o->th[i].tex)
            SDL_DestroyTexture(o->th[i].tex);
}

static const SheetClass OVERVIEW_CLASS = { ov_layout, ov_draw, ov_event, ov_idle, ov_destroy };

void panel_overview(void)
{
    Overview *o = xcalloc(1, sizeof *o);
    o->base.cls = &OVERVIEW_CLASS;
    o->base.flags = SHEET_DIM;
    o->sel = R.page;
    sheet_push(&o->base);
    int cols, rows, cw, ch, tw, th;
    ov_geom(o, &cols, &rows, &cw, &ch, &tw, &th);
    o->top_row = MAX(0, R.page / cols - rows / 2);
    ov_fix(o);
}

typedef struct {
    Sheet base;
    int hover;
} EndSheet;

static void end_layout(Sheet *s)
{
    s->r = panel_rect(580, panel_header_h() + S(330));
}

static SDL_Rect end_star(const Sheet *s, int i)
{
    int sz = S(48);
    int x0 = s->r.x + s->r.w / 2 - (5 * sz) / 2;
    return (SDL_Rect){ x0 + i * sz, s->r.y + panel_header_h() + S(96), sz, sz };
}

static SDL_Rect end_button(const Sheet *s, int i)
{
    int bw = (s->r.w - S(72)) / 2;
    return (SDL_Rect){ s->r.x + S(24) + i * (bw + S(24)), s->r.y + s->r.h - S(66), bw, S(44) };
}

static void end_draw(Sheet *s)
{
    EndSheet *es = (EndSheet *)s;
    const Theme *t = theme();
    end_layout(s);
    SDL_Rect c = panel_draw(s, _("End of book"), doc_title(R.doc));
    gfx_text(app.f_large, _("You've reached the end of this book."), c.x + c.w / 2, c.y + S(22), t->text, ALIGN_CENTER, c.w - S(40));
    gfx_text(app.f_normal, _("How would you rate this book?"), c.x + c.w / 2, c.y + S(62), t->dim, ALIGN_CENTER, 0);
    int rating = es->hover > 0 ? es->hover : R.rec->rating;
    for (int i = 0; i < 5; i++) {
        SDL_Rect r = end_star(s, i);
        gfx_icon(i < rating ? ICON_STAR : ICON_STAR_EMPTY, r.x + r.w / 2, r.y + r.h / 2, S(36),
                 i < rating ? t->accent : t->dim);
    }
    char stats[200], tm[48];
    format_duration((double)R.rec->seconds, tm, sizeof tm);
    char hs[40], ns[40];
    snprintf(stats, sizeof stats, _("Reading time: %s · %s · %s"), tm,
             trnf(hs, sizeof hs, "%d highlight", "%d highlights", book_count_kind(R.rec, ANN_HIGHLIGHT)),
             trnf(ns, sizeof ns, "%d note", "%d notes", book_count_kind(R.rec, ANN_NOTE)));
    gfx_text(app.f_small, stats, c.x + c.w / 2, c.y + S(166), t->dim, ALIGN_CENTER, c.w - S(40));
    gfx_text(app.f_small, _("Marked as finished in your library"), c.x + c.w / 2, c.y + S(190), t->dim, ALIGN_CENTER,
             c.w - S(40));
    const char *labels[2] = { _("Keep reading"), _("Back to library") };
    for (int i = 0; i < 2; i++) {
        SDL_Rect b = end_button(s, i);
        if (i) {
            gfx_round(b.x, b.y, b.w, b.h, b.h / 2, t->accent);
            gfx_text(app.f_bold, labels[i], b.x + b.w / 2, b.y + (b.h - gfx_font_h(app.f_bold)) / 2, (SDL_Color){ 255, 255, 255, 255 },
                     ALIGN_CENTER, b.w - S(16));
        } else {
            gfx_round(b.x, b.y, b.w, b.h, b.h / 2, gfx_mix(t->paper, t->accent, 0.12f));
            gfx_text(app.f_bold, labels[i], b.x + b.w / 2, b.y + (b.h - gfx_font_h(app.f_bold)) / 2, t->accent,
                     ALIGN_CENTER, b.w - S(16));
        }
    }
}

static void end_rate(int r)
{
    R.rec->rating = CLAMP(r, 0, 5);
    R.rec->finished = 1;
    if (!R.rec->finished_at)
        R.rec->finished_at = now_unix();
    store_touch();
    app.dirty = 1;
}

static int end_event(Sheet *s, const SDL_Event *e)
{
    EndSheet *es = (EndSheet *)s;
    int x, y;
    switch (e->type) {
    case SDL_KEYDOWN: {
        SDL_Keycode k = e->key.keysym.sym;
        if (k >= SDLK_1 && k <= SDLK_5) {
            end_rate(k - SDLK_0);
            gfx_toast(_("Rating: %d of 5"), R.rec->rating);
            return 1;
        }
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
            sheet_close(s);
            reader_to_library();
            return 1;
        }
        return 0;
    }
    case SDL_MOUSEMOTION: {
        gfx_mouse(e, &x, &y);
        int h = 0;
        for (int i = 0; i < 5; i++) {
            SDL_Rect r = end_star(s, i);
            if (gfx_hit(&r, x, y))
                h = i + 1;
        }
        if (h != es->hover) {
            es->hover = h;
            app.dirty = 1;
        }
        return 1;
    }
    case SDL_MOUSEBUTTONUP:
        gfx_mouse(e, &x, &y);
        if (panel_close_hit(s, x, y)) {
            sheet_close(s);
            return 1;
        }
        for (int i = 0; i < 5; i++) {
            SDL_Rect r = end_star(s, i);
            if (gfx_hit(&r, x, y)) {
                end_rate(i + 1);
                gfx_toast(_("Rating: %d of 5"), i + 1);
            }
        }
        for (int i = 0; i < 2; i++) {
            SDL_Rect b = end_button(s, i);
            if (!gfx_hit(&b, x, y))
                continue;
            sheet_close(s);
            if (i)
                reader_to_library();
        }
        return 1;
    }
    return 1;
}

static const SheetClass END_CLASS = { end_layout, end_draw, end_event, NULL, NULL };

void panel_end_of_book(void)
{
    if (!R.rec->finished) {
        R.rec->finished = 1;
        R.rec->finished_at = now_unix();
        store_touch();
    }
    EndSheet *es = xcalloc(1, sizeof *es);
    es->base.cls = &END_CLASS;
    es->base.flags = SHEET_DIM | SHEET_DISMISS_OUTSIDE;
    sheet_push(&es->base);
}

enum {
    RM_TOC = 1,
    RM_NOTES,
    RM_SEARCH,
    RM_GOTO,
    RM_OVERVIEW,
    RM_BOOKMARK,
    RM_SETTINGS,
    RM_INFO,
    RM_EXPORT,
    RM_INSIGHTS,
    RM_VOCAB,
    RM_BACK,
    RM_HELP,
    RM_LIBRARY,
    RM_FINISHED,
    RM_PLUGINS,
};

static void reader_menu_chosen(void *ctx, int id)
{
    (void)ctx;
    char out[PATH_MAX];
    switch (id) {
    case RM_TOC: panel_toc(); break;
    case RM_NOTES: panel_notes(); break;
    case RM_SEARCH: panel_search_prompt(); break;
    case RM_GOTO: panel_goto(); break;
    case RM_OVERVIEW: panel_overview(); break;
    case RM_BOOKMARK: reader_toggle_bookmark(); break;
    case RM_SETTINGS: panel_settings(); break;
    case RM_INFO: book_info_open(R.rec); break;
    case RM_EXPORT:
        if (export_notebook(R.rec, out, sizeof out) >= 0)
            gfx_toast(_("Notes exported to %s"), out);
        else
            gfx_toast(_("Failed to export notes"));
        break;
    case RM_INSIGHTS: insights_open(); break;
    case RM_VOCAB: vocab_open(); break;
    case RM_BACK: reader_go_back(); break;
    case RM_HELP: help_open(1); break;
    case RM_LIBRARY: reader_to_library(); break;
    case RM_FINISHED:
        R.rec->finished = !R.rec->finished;
        R.rec->finished_at = R.rec->finished ? now_unix() : 0;
        store_touch();
        gfx_toast(R.rec->finished ? _("Marked as read") : _("Marked as unread"));
        if (R.rec->finished)
            plugins_emit(KINDC_EVENT_BOOK_FINISHED, R.rec, R.page + 1, NULL, NULL);
        break;
    case RM_PLUGINS: plugins_menu_open(KINDC_SCOPE_READER, NULL, app.w - S(320), S(56)); break;
    }
}

void panel_reader_menu(int x, int y)
{
    MenuSheet *m = menu_new(NULL, reader_menu_chosen, NULL);
    menu_add(m, RM_TOC, _("Contents"), "T");
    menu_add(m, RM_NOTES, _("Notes and highlights"), "N");
    menu_add(m, RM_SEARCH, _("Search this book"), "/");
    menu_add(m, RM_GOTO, _("Go to…"), "G");
    menu_add(m, RM_OVERVIEW, _("Page overview"), "O");
    if (R.history.n)
        menu_add(m, RM_BACK, _("Back to previous position"), _("Alt+←"));
    menu_add_separator(m);
    menu_add(m, RM_BOOKMARK, reader_is_bookmarked(R.page) ? _("Remove bookmark") : _("Bookmark this page"), "B");
    menu_add(m, RM_SETTINGS, _("Aa  Display"), "A");
    menu_add(m, RM_FINISHED, R.rec->finished ? _("Mark as unread") : _("Mark as read"), NULL);
    menu_add_separator(m);
    menu_add(m, RM_INFO, _("Book information"), "I");
    menu_add(m, RM_EXPORT, _("Export notes (Markdown)"), NULL);
    menu_add(m, RM_INSIGHTS, _("Reading insights"), NULL);
    menu_add(m, RM_VOCAB, _("Vocabulary Builder"), NULL);
    menu_add(m, RM_PLUGINS, _("Plugins…"), _("Ctrl+P"));
    menu_add_separator(m);
    menu_add(m, RM_HELP, _("Shortcuts"), "?");
    menu_add(m, RM_LIBRARY, _("Back to library"), "Q");
    menu_anchor(m, x, y);
    menu_show(m);
}

static char password_path[PATH_MAX];

static void password_submit(void *ctx, const char *text)
{
    (void)ctx;
    DocStatus st;
    Doc *d = doc_open(password_path, text, &st);
    if (!d) {
        gfx_toast(st == DOC_ERR_PASSWORD ? _("Wrong password") : _("Could not open the document"));
        if (st == DOC_ERR_PASSWORD)
            panel_password(password_path);
        return;
    }
    reader_attach(d, password_path);
}

void panel_password(const char *path)
{
    snprintf(password_path, sizeof password_path, "%s", path);
    char hint[PATH_MAX + 64];
    snprintf(hint, sizeof hint, _("Enter the password for %s"), path_base(path));
    input_open(_("Protected document"), hint, "", INPUT_SECRET, password_submit, NULL);
}
