#include "reader_int.h"

#include "core/dict.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    ACT_NOTE = 1,
    ACT_COPY,
    ACT_DICT,
    ACT_SEARCH,
    ACT_DELETE,
    ACT_PLUGINS,
    ACT_COLOR = 100,
};

static int sel_ann = -1;
static int last_color = HL_YELLOW;
static char *pending_url;

void text_invalidate_geometry(void)
{
    for (int i = 0; i < R.geom.n; i++)
        free(R.geom.v[i].q);
    R.geom.n = 0;
    R.geom_key = 0;
    app.dirty = 1;
}

static int multiply_mode(void)
{
    return db.set.theme != 3;
}

void text_fill_quad(SDL_Rect r, SDL_Color c, int multiply)
{
    int trim = r.h / 7;
    r.y += trim;
    r.h -= 2 * trim;
    SDL_SetRenderDrawBlendMode(app.ren, multiply ? SDL_BLENDMODE_MOD : SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(app.ren, c.r, c.g, c.b, multiply ? 255 : 96);
    SDL_RenderFillRect(app.ren, &r);
}

static void geom_sync(void)
{
    unsigned key = doc_layout_key(R.doc) ^ 0x9e3779b9u;
    if (R.geom.n != R.rec->ann.n || R.geom_key != key) {
        text_invalidate_geometry();
        vec_reserve(&R.geom, R.rec->ann.n);
        for (int i = 0; i < R.rec->ann.n; i++) {
            AnnGeom g = { 0, -1, 0, NULL };
            R.geom.v[i] = g;
        }
        R.geom.n = R.rec->ann.n;
        R.geom_key = key;
    }
}

static char *needle_of(const char *text, int tail)
{
    char *n = xstrdup(text ? text : "");
    squash_space(n);
    size_t len = strlen(n);
    if (len <= 80)
        return n;
    if (!tail) {
        utf8_truncate(n, 80);
        char *sp = strrchr(n, ' ');
        if (sp && sp - n > 30)
            *sp = 0;
        return n;
    }
    const char *start = n + len - 80;
    while (start > n && ((unsigned char)*start & 0xC0) == 0x80)
        start--;
    const char *sp = strchr(start, ' ');
    if (sp && sp - start < 50)
        start = sp + 1;
    char *out = xstrdup(start);
    free(n);
    return out;
}

static void resolve(int i)
{
    AnnGeom *g = &R.geom.v[i];
    if (g->key)
        return;
    g->key = 1;
    Annot *a = &R.rec->ann.v[i];
    int pages = reader_pages();
    if (a->kind == ANN_BOOKMARK) {
        g->page = a->page;
        return;
    }
    DQuad buf[MAX_SEL_QUADS];
    int n = 0, page = -1;
    if (!doc_reflowable(R.doc) || a->layout == doc_layout_key(R.doc)) {
        page = CLAMP(a->page, 0, pages - 1);
        n = doc_select(R.doc, page, a->a, a->b, buf, MAX_SEL_QUADS);
    } else {
        int base = doc_find_mark(R.doc, a->mark);
        if (base < 0)
            base = CLAMP(a->page, 0, pages - 1);
        char *head = needle_of(a->text, 0);
        char *tail = needle_of(a->text, 1);
        int tries[3] = { base, base + 1, base - 1 };
        for (int k = 0; k < 3 && !n && *head; k++) {
            if (tries[k] < 0 || tries[k] >= pages)
                continue;
            DPoint pa, pb;
            if (doc_find_span(R.doc, tries[k], head, tail, &pa, &pb)) {
                n = doc_select(R.doc, tries[k], pa, pb, buf, MAX_SEL_QUADS);
                page = tries[k];
            }
        }
        free(head);
        free(tail);
        if (page < 0)
            page = base;
    }
    g->page = page;
    g->nq = n;
    if (n) {
        g->q = xmalloc((size_t)n * sizeof *g->q);
        memcpy(g->q, buf, (size_t)n * sizeof *buf);
    }
}

static int is_shown(int page)
{
    for (int i = 0; i < R.nshown; i++)
        if (R.shown[i].page == page)
            return 1;
    return 0;
}

static int maybe_on_screen(const Annot *a)
{
    if (!doc_reflowable(R.doc) || a->layout == doc_layout_key(R.doc))
        return is_shown(a->page);
    int p = doc_find_mark(R.doc, a->mark);
    return p < 0 || (p >= R.page - 1 && p <= R.page + R.spread);
}

void text_draw_annotations(void)
{
    if (!R.rec || !R.rec->ann.n)
        return;
    geom_sync();
    const Theme *t = theme();
    for (int i = 0; i < R.rec->ann.n; i++) {
        Annot *a = &R.rec->ann.v[i];
        if (a->kind == ANN_BOOKMARK)
            continue;
        AnnGeom *g = &R.geom.v[i];
        if (!g->key && !maybe_on_screen(a))
            continue;
        resolve(i);
        if (!is_shown(g->page) || !g->nq)
            continue;
        SDL_Rect last = { 0, 0, 0, 0 };
        for (int k = 0; k < g->nq; k++) {
            SDL_Rect r = reader_page_to_screen(g->page, g->q[k]);
            if (a->kind == ANN_HIGHLIGHT) {
                text_fill_quad(r, HL_RGB[a->color], multiply_mode());
            } else {
                for (int x = r.x; x < r.x + r.w; x += S(6))
                    gfx_fill(x, r.y + r.h - S(2), MIN(S(3), r.x + r.w - x), S(2), t->accent);
            }
            last = r;
        }
        if (a->note && *a->note && last.w) {
            int sz = S(14);
            int nx = last.x + last.w + S(4), ny = last.y - S(2);
            gfx_round(nx, ny, sz, sz, S(3), t->accent);
            gfx_text(app.f_small, "✎", nx + sz / 2, ny + (sz - gfx_font_h(app.f_small)) / 2, t->paper, ALIGN_CENTER, 0);
        }
    }
}

void text_draw_selection(void)
{
    if (!R.sel.active || !is_shown(R.sel.page))
        return;
    const Theme *t = theme();
    SDL_Rect first = { 0, 0, 0, 0 }, last = { 0, 0, 0, 0 };
    for (int k = 0; k < R.sel.nq; k++) {
        SDL_Rect r = reader_page_to_screen(R.sel.page, R.sel.q[k]);
        text_fill_quad(r, multiply_mode() ? t->select : t->accent, multiply_mode());
        if (k == 0)
            first = r;
        last = r;
    }
    if (R.sel.nq) {
        gfx_fill(first.x - S(1), first.y, S(2), first.h, t->accent);
        gfx_disc((float)first.x, (float)(first.y - S(4)), (float)S(5), t->accent);
        gfx_fill(last.x + last.w - S(1), last.y, S(2), last.h, t->accent);
        gfx_disc((float)(last.x + last.w), (float)(last.y + last.h + S(4)), (float)S(5), t->accent);
    }
}

void text_clear_selection(void)
{
    if (R.sel.active)
        app.dirty = 1;
    memset(&R.sel, 0, sizeof R.sel);
    sel_ann = -1;
}

static void sel_update(void)
{
    R.sel.nq = doc_select(R.doc, R.sel.page, R.sel.a, R.sel.b, R.sel.q, MAX_SEL_QUADS);
    app.dirty = 1;
}

static SDL_Rect sel_bounds(void)
{
    SDL_Rect u = { 0, 0, 0, 0 };
    for (int k = 0; k < R.sel.nq; k++) {
        SDL_Rect r = reader_page_to_screen(R.sel.page, R.sel.q[k]);
        if (!u.w) {
            u = r;
        } else {
            int x0 = MIN(u.x, r.x), y0 = MIN(u.y, r.y);
            int x1 = MAX(u.x + u.w, r.x + r.w), y1 = MAX(u.y + u.h, r.y + r.h);
            u = (SDL_Rect){ x0, y0, x1 - x0, y1 - y0 };
        }
    }
    return u;
}

static char *sel_text(void)
{
    char *s = doc_copy(R.doc, R.sel.page, R.sel.a, R.sel.b);
    squash_space(s);
    return s;
}

static void create_annotation(AnnKind kind, int color, const char *note)
{
    char *text = sel_text();
    Annot a = { 0 };
    a.kind = kind;
    a.color = color;
    a.page = R.sel.page;
    a.mark = doc_mark(R.doc, R.sel.page);
    a.layout = doc_layout_key(R.doc);
    a.a = R.sel.a;
    a.b = R.sel.b;
    a.text = text;
    a.note = note && *note ? (char *)note : NULL;
    book_add_annot(R.rec, &a);
    plugins_emit(kind == ANN_NOTE ? KINDC_EVENT_NOTE : KINDC_EVENT_HIGHLIGHT, R.rec, R.sel.page + 1, text, a.note);
    free(text);
    text_invalidate_geometry();
}

static void note_submit(void *ctx, const char *text)
{
    (void)ctx;
    char *note = xstrdup(text);
    while (*note && (note[strlen(note) - 1] == '\n' || note[strlen(note) - 1] == ' '))
        note[strlen(note) - 1] = 0;
    if (sel_ann >= 0 && sel_ann < R.rec->ann.n) {
        Annot *a = &R.rec->ann.v[sel_ann];
        if (!*note && a->kind == ANN_NOTE) {
            book_remove_annot(R.rec, sel_ann);
            gfx_toast(_("Note deleted"));
        } else {
            str_set(&a->note, *note ? note : NULL);
            store_touch();
            if (*note)
                plugins_emit(KINDC_EVENT_NOTE, R.rec, a->page + 1, a->text, a->note);
            gfx_toast(*note ? _("Note saved") : _("Note removed"));
        }
    } else if (*note && R.sel.active) {
        create_annotation(ANN_NOTE, last_color, note);
        gfx_toast(_("Note added"));
    }
    free(note);
    text_invalidate_geometry();
    text_clear_selection();
}

static void open_url(void *ctx)
{
    (void)ctx;
    if (pending_url && SDL_OpenURL(pending_url) != 0)
        gfx_toast(_("Could not open the link"));
}

typedef struct {
    Sheet base;
    char *word;
    char *context;
    DictEntry entry;
    int found;
    int top;
} DictCard;

enum { DC_HIGHLIGHT, DC_NOTE, DC_COPY, DC_FULL, DC_COUNT };
static const char *const DC_LABELS[DC_COUNT] = { N_("Highlight"), N_("Note"), N_("Copy"), N_("See all") };

static void apply_action(int id);
static void toolbar_chosen(void *ctx, int id);

static void dict_layout(Sheet *s)
{
    int w = MIN(app.w - S(24), S(760));
    int h = MIN(S(270), app.h / 2);
    SDL_Rect sb = sel_bounds();
    int y = app.h - h - S(40);
    if (sb.w && sb.y + sb.h > y - S(10))
        y = S(16);
    s->r = (SDL_Rect){ (app.w - w) / 2, y, w, h };
}

static SDL_Rect dict_button(const Sheet *s, int i)
{
    int n = DC_COUNT, bw = (s->r.w - S(32)) / n;
    return (SDL_Rect){ s->r.x + S(16) + i * bw, s->r.y + s->r.h - S(52), bw, S(40) };
}

static void dict_draw(Sheet *s)
{
    DictCard *dc = (DictCard *)s;
    const Theme *t = theme();
    dict_layout(s);
    SDL_Rect r = s->r;
    gfx_soft_shadow(r.x, r.y, r.w, r.h, S(16), S(34), S(10), gfx_is_dark() ? 150 : 64);
    gfx_round(r.x, r.y, r.w, r.h, S(16), t->paper);
    if (gfx_is_dark())
        gfx_round_frame(r.x, r.y, r.w, r.h, S(16), 1, t->line);
    int x = r.x + S(22), w = r.w - S(44);
    int y = r.y + S(14);
    const char *head = dc->found ? dc->entry.headword : dc->word;
    gfx_text(app.f_large, head, x, y, t->text, ALIGN_LEFT, w * 2 / 3);
    gfx_text(app.f_small, dc->found ? dc->entry.dictionary : _("Dictionary"), r.x + r.w - S(22),
             y + gfx_font_h(app.f_large) - gfx_font_h(app.f_small), t->dim, ALIGN_RIGHT, w / 3);
    y += gfx_font_h(app.f_large) + S(8);
    gfx_fill(x, y, w, 1, t->line);
    y += S(10);
    int avail = r.y + r.h - S(64) - y;
    int lines = MAX(1, avail / (gfx_font_h(app.f_normal) + S(3)));
    if (dc->found) {
        gfx_text_box(app.f_normal, dc->entry.definition, x, y, w, lines, t->text);
    } else if (dict_count() == 0) {
        char msg[1024];
        snprintf(msg, sizeof msg, _("No dictionary installed. Copy StarDict dictionaries (.ifo/.idx/.dict) to %s"),
                 dict_user_dir());
        gfx_text_box(app.f_normal, msg, x, y, w, lines, t->dim);
    } else {
        gfx_text_box(app.f_normal, _("No definition found for this word."), x, y, w, lines, t->dim);
    }
    int fh = gfx_font_h(app.f_small);
    for (int i = 0; i < DC_COUNT; i++) {
        SDL_Rect b = dict_button(s, i);
        int enabled = i != DC_FULL || dc->found;
        gfx_round(b.x + S(4), b.y, b.w - S(8), b.h, b.h / 2, gfx_mix(t->paper, enabled ? t->accent : t->line, 0.12f));
        gfx_text(app.f_small_bold, _(DC_LABELS[i]), b.x + b.w / 2, b.y + (b.h - fh) / 2, enabled ? t->accent : t->dim,
                 ALIGN_CENTER, b.w - S(16));
    }
}

static void dict_full(DictCard *dc)
{
    if (!dc->found)
        return;
    char *head = xstrdup(dc->entry.headword), *name = xstrdup(dc->entry.dictionary), *def = xstrdup(dc->entry.definition);
    sheet_close(&dc->base);
    text_open(head, name, def);
    free(head);
    free(name);
    free(def);
}

static int dict_event(Sheet *s, const SDL_Event *e)
{
    DictCard *dc = (DictCard *)s;
    int x, y;
    switch (e->type) {
    case SDL_KEYDOWN:
        switch (e->key.keysym.sym) {
        case SDLK_RETURN:
        case SDLK_KP_ENTER: dict_full(dc); return 1;
        case SDLK_c:
            sheet_close(s);
            apply_action(ACT_COPY);
            return 1;
        case SDLK_h:
            sheet_close(s);
            apply_action(ACT_COLOR + last_color);
            return 1;
        }
        return 0;
    case SDL_MOUSEBUTTONUP:
        gfx_mouse(e, &x, &y);
        for (int i = 0; i < DC_COUNT; i++) {
            SDL_Rect b = dict_button(s, i);
            if (!gfx_hit(&b, x, y))
                continue;
            if (i == DC_FULL) {
                dict_full(dc);
            } else {
                sheet_close(s);
                apply_action(i == DC_HIGHLIGHT ? ACT_COLOR + last_color : i == DC_NOTE ? ACT_NOTE : ACT_COPY);
            }
            return 1;
        }
        return 1;
    }
    return 1;
}

static void dict_destroy(Sheet *s)
{
    DictCard *dc = (DictCard *)s;
    free(dc->word);
    free(dc->context);
    dict_entry_free(&dc->entry);
}

static const SheetClass DICT_CLASS = { dict_layout, dict_draw, dict_event, NULL, dict_destroy };

void text_lookup_word(const char *word, const char *context)
{
    char *w = trim_word(word);
    if (!*w) {
        free(w);
        return;
    }
    plugins_emit(KINDC_EVENT_LOOKUP, R.rec, R.page + 1, w, context);
    DictCard *dc = xcalloc(1, sizeof *dc);
    dc->base.cls = &DICT_CLASS;
    dc->base.flags = SHEET_DISMISS_OUTSIDE;
    dc->word = w;
    dc->context = xstrdup(context ? context : "");
    dc->found = dict_lookup(w, &dc->entry);
    if (dc->found)
        store_add_vocab(dc->entry.headword, dc->context, doc_title(R.doc));
    sheet_push(&dc->base);
}

static void show_toolbar(void)
{
    SDL_Rect around = sel_bounds();
    if (!around.w)
        return;
    MenuSheet *m = menu_new(NULL, toolbar_chosen, NULL);
    int current = sel_ann >= 0 && R.rec->ann.v[sel_ann].kind == ANN_HIGHLIGHT ? R.rec->ann.v[sel_ann].color : -1;
    for (int c = 0; c < HL_COLORS; c++)
        menu_add_swatch(m, ACT_COLOR + c, c, c == current);
    menu_add(m, ACT_NOTE, sel_ann >= 0 && R.rec->ann.v[sel_ann].note ? _("Edit note") : _("Note"), NULL);
    menu_add(m, ACT_COPY, _("Copy"), NULL);
    menu_add(m, ACT_DICT, _("Dictionary"), NULL);
    menu_add(m, ACT_SEARCH, _("Search"), NULL);
    if (sel_ann >= 0)
        menu_add(m, ACT_DELETE, _("Delete"), NULL);
    if (plugins_command_count(KINDC_SCOPE_SELECTION))
        menu_add(m, ACT_PLUGINS, _("Plugins"), NULL);
    menu_toolbar(m, around);
    menu_show(m);
}

static void toolbar_chosen(void *ctx, int id)
{
    (void)ctx;
    apply_action(id);
}

static void apply_action(int id)
{
    if (!R.sel.active && id != ACT_DELETE)
        return;
    if (id >= ACT_COLOR && id < ACT_COLOR + HL_COLORS) {
        int color = id - ACT_COLOR;
        last_color = color;
        if (sel_ann >= 0 && sel_ann < R.rec->ann.n) {
            Annot *a = &R.rec->ann.v[sel_ann];
            a->kind = ANN_HIGHLIGHT;
            a->color = color;
            store_touch();
        } else {
            create_annotation(ANN_HIGHLIGHT, color, NULL);
            gfx_toast(_("Highlight added"));
        }
        text_invalidate_geometry();
        text_clear_selection();
        return;
    }
    switch (id) {
    case ACT_NOTE: {
        const char *initial = sel_ann >= 0 ? R.rec->ann.v[sel_ann].note : NULL;
        input_open(sel_ann >= 0 && initial ? _("Edit note") : _("New note"),
                   _("Shift+Enter new line · Enter saves"), initial, INPUT_MULTILINE, note_submit, NULL);
        return;
    }
    case ACT_COPY: {
        char *s = sel_text();
        SDL_SetClipboardText(s);
        free(s);
        gfx_toast(_("Text copied"));
        break;
    }
    case ACT_DICT: {
        char *s = sel_text();
        char *c = doc_sentence_at(R.doc, R.sel.page, R.sel.a, R.sel.b);
        text_lookup_word(s, c);
        free(s);
        free(c);
        return;
    }
    case ACT_SEARCH: {
        char *s = sel_text();
        text_clear_selection();
        panel_search_term(s);
        free(s);
        return;
    }
    case ACT_PLUGINS: {
        char *s = sel_text();
        SDL_Rect around = sel_bounds();
        text_clear_selection();
        plugins_menu_open(KINDC_SCOPE_SELECTION, s, around.x, around.y + around.h + S(8));
        free(s);
        return;
    }
    case ACT_DELETE:
        if (sel_ann >= 0 && sel_ann < R.rec->ann.n) {
            book_remove_annot(R.rec, sel_ann);
            text_invalidate_geometry();
            gfx_toast(_("Removed"));
        }
        break;
    }
    text_clear_selection();
}

static int single_word(const char *s)
{
    return *s && !strchr(s, ' ') && strlen(s) < 64;
}

static void finish_selection(void)
{
    R.sel.dragging = 0;
    doc_snap_range(R.doc, R.sel.page, &R.sel.a, &R.sel.b);
    sel_update();
    if (!R.sel.nq) {
        text_clear_selection();
        return;
    }
    char *s = sel_text();
    if (single_word(s)) {
        char *c = doc_sentence_at(R.doc, R.sel.page, R.sel.a, R.sel.b);
        text_lookup_word(s, c);
        free(c);
    } else {
        show_toolbar();
    }
    free(s);
}

static int point_at(int sx, int sy, int *page, DPoint *p)
{
    return reader_screen_to_page(sx, sy, page, p);
}

void text_press(int sx, int sy, int clicks)
{
    int page;
    DPoint p;
    if (!point_at(sx, sy, &page, &p))
        return;
    text_clear_selection();
    R.sel.page = page;
    R.sel.active = 1;
    if (clicks >= 2) {
        if (!doc_snap_word(R.doc, page, p, &R.sel.a, &R.sel.b)) {
            text_clear_selection();
            return;
        }
        sel_update();
        finish_selection();
        return;
    }
    R.sel.a = R.sel.b = p;
    R.sel.dragging = 1;
    sel_update();
}

void text_long_press(void)
{
    int page;
    DPoint p;
    if (!point_at(R.press_x, R.press_y, &page, &p) || !doc_hit_text(R.doc, page, p))
        return;
    text_clear_selection();
    if (!doc_snap_word(R.doc, page, p, &R.sel.a, &R.sel.b))
        return;
    R.sel.page = page;
    R.sel.active = 1;
    R.sel.dragging = 1;
    sel_update();
}

void text_drag(int sx, int sy)
{
    if (!R.sel.dragging)
        return;
    for (int i = 0; i < R.nshown; i++) {
        Shown *s = &R.shown[i];
        if (s->page != R.sel.page)
            continue;
        int cx = CLAMP(sx, s->dst.x, s->dst.x + s->dst.w - 1), cy = CLAMP(sy, s->dst.y, s->dst.y + s->dst.h - 1);
        R.sel.b.x = (cx - s->dst.x) / s->view.scale + s->view.src.x0;
        R.sel.b.y = (cy - s->dst.y) / s->view.scale + s->view.src.y0;
        sel_update();
        return;
    }
}

void text_release(int sx, int sy)
{
    text_drag(sx, sy);
    finish_selection();
}

static int quad_hit(int page, const DQuad *q, int n, int sx, int sy)
{
    for (int k = 0; k < n; k++) {
        SDL_Rect r = reader_page_to_screen(page, q[k]);
        r.x -= S(2);
        r.y -= S(2);
        r.w += S(4);
        r.h += S(4);
        if (gfx_hit(&r, sx, sy))
            return 1;
    }
    return 0;
}

int text_tap_annotation(int sx, int sy)
{
    if (!R.rec || !R.rec->ann.n)
        return 0;
    geom_sync();
    for (int i = 0; i < R.rec->ann.n; i++) {
        Annot *a = &R.rec->ann.v[i];
        AnnGeom *g = &R.geom.v[i];
        if (a->kind == ANN_BOOKMARK || !g->key || !is_shown(g->page) || !g->nq)
            continue;
        if (!quad_hit(g->page, g->q, g->nq, sx, sy))
            continue;
        text_clear_selection();
        R.sel.active = 1;
        R.sel.page = g->page;
        if (a->layout == doc_layout_key(R.doc) || !doc_reflowable(R.doc)) {
            R.sel.a = a->a;
            R.sel.b = a->b;
        } else {
            R.sel.a = g->q[0].ul;
            R.sel.b = g->q[g->nq - 1].lr;
        }
        R.sel.nq = MIN(g->nq, MAX_SEL_QUADS);
        memcpy(R.sel.q, g->q, (size_t)R.sel.nq * sizeof *R.sel.q);
        sel_ann = i;
        show_toolbar();
        return 1;
    }
    return 0;
}

int text_follow_link(int sx, int sy)
{
    int page;
    DPoint p;
    if (!point_at(sx, sy, &page, &p))
        return 0;
    DocLink *links = NULL;
    int n = doc_links(R.doc, page, &links);
    int hit = 0;
    for (int i = 0; i < n && !hit; i++) {
        DocLink *l = &links[i];
        if (p.x < l->rect.x0 || p.x > l->rect.x1 || p.y < l->rect.y0 || p.y > l->rect.y1)
            continue;
        hit = 1;
        if (l->external) {
            str_set(&pending_url, l->uri);
            char q[600];
            snprintf(q, sizeof q, _("Open %s?"), l->uri);
            confirm_open(q, _("Open in browser"), open_url, NULL);
        } else if (l->page >= 0) {
            reader_go(l->page, 1);
            gfx_toast(_("Page %d · Alt+← goes back"), l->page + 1);
        }
    }
    doc_links_free(links, n);
    return hit;
}

void panel_edit_note(int ann)
{
    if (ann < 0 || ann >= R.rec->ann.n)
        return;
    text_clear_selection();
    sel_ann = ann;
    R.sel.active = 1;
    R.sel.page = R.rec->ann.v[ann].page;
    input_open(_("Edit note"), _("Shift+Enter new line · Enter saves · empty removes"), R.rec->ann.v[ann].note,
               INPUT_MULTILINE, note_submit, NULL);
}
