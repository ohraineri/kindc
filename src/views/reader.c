#include "reader_int.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

Reader R;

static const float FONT_PT[12] = { 8, 9, 10, 11, 12, 13.5f, 15, 17, 19, 22, 25, 29 };
static const char *const FONT_FAMILY[4] = { NULL, "serif", "sans-serif", "monospace" };
static const float LINE_HEIGHT[3] = { 1.2f, 1.45f, 1.75f };
static const float MARGIN_EM[3] = { 0.8f, 1.7f, 3.0f };
static const char *const ALIGNMENT[3] = { NULL, "justify", "left" };

enum { BTN_TOC, BTN_NOTES, BTN_OVERVIEW, BTN_GOTO, BTN_COUNT };
static const char *const BTN_LABELS[BTN_COUNT] = { N_("Contents"), N_("Notes"), N_("Overview"), N_("Go to") };

enum { HB_MENU, HB_BOOKMARK, HB_SEARCH, HB_FONT, HB_COUNT };

static int footer_h(void) { return S(30); }
static int header_h(void) { return S(58); }
static int bottom_h(void) { return S(124); }
static int spread_gap(void) { return S(26); }

static float px_per_pt(void)
{
    return app.s * 1.45f;
}

int reader_pages(void)
{
    return R.doc ? doc_pages(R.doc) : 0;
}

static int reflow(void)
{
    return R.doc && doc_reflowable(R.doc);
}

static void compute_area(void)
{
    R.area = (SDL_Rect){ 0, 0, app.w, app.h - footer_h() };
    int cols = db.set.columns;
    int two = cols == 2 || (cols == 0 && R.area.w > R.area.h * 1.15f);
    R.spread = two && !db.set.fit_width && reader_pages() > 1 ? 2 : 1;
}

static void page_box(int *bw, int *bh)
{
    int m = reflow() ? 0 : S(8);
    *bw = (R.area.w - 2 * m - (R.spread == 2 ? spread_gap() : 0)) / R.spread;
    *bh = R.area.h - 2 * m;
}

static int align_page(int p)
{
    int n = reader_pages();
    p = CLAMP(p, 0, MAX(0, n - 1));
    if (R.spread == 2 && !reflow())
        p -= p % 2;
    return p;
}

unsigned reader_render_key(void)
{
    int v[] = { R.area.w, R.area.h, R.spread, (int)lroundf(R.zoom * 100), db.set.fit_width, db.set.crop,
                db.set.theme, (int)(R.doc ? doc_layout_key(R.doc) : 0) };
    uint64_t h = hash_bytes(v, sizeof v, 0);
    return (unsigned)(h ^ (h >> 32));
}

void reader_invalidate(void)
{
    for (int i = 0; i < PAGE_CACHE; i++) {
        if (R.cache[i].tex)
            SDL_DestroyTexture(R.cache[i].tex);
        memset(&R.cache[i], 0, sizeof R.cache[i]);
    }
    R.hits_key = 0;
    app.dirty = 1;
}

static void apply_layout(void)
{
    if (!reflow())
        return;
    int bw, bh;
    page_box(&bw, &bh);
    DocStyle st = {
        FONT_PT[CLAMP(db.set.font_size, 0, 11)],
        FONT_FAMILY[CLAMP(db.set.font_face, 0, 3)],
        LINE_HEIGHT[CLAMP(db.set.line_spacing, 0, 2)],
        ALIGNMENT[CLAMP(db.set.align, 0, 2)],
        MARGIN_EM[CLAMP(db.set.margins, 0, 2)],
        0,
    };
    float k = px_per_pt();
    doc_set_style(R.doc, &st, floorf(bw / k), floorf(bh / k));
}

void reader_apply_settings(void)
{
    if (!R.doc)
        return;
    unsigned before = doc_layout_key(R.doc);
    long mark = doc_mark(R.doc, R.page);
    int spread_before = R.spread;
    compute_area();
    apply_layout();
    compute_area();
    if (R.spread != spread_before)
        apply_layout();
    if (doc_layout_key(R.doc) != before) {
        int p = doc_find_mark(R.doc, mark);
        R.page = p >= 0 ? p : MIN(R.page, reader_pages() - 1);
        index_reset(&R.index, reader_pages(), doc_layout_key(R.doc));
        text_invalidate_geometry();
        R.rec->pages = reader_pages();
    }
    R.page = align_page(R.page);
    text_clear_selection();
    reader_invalidate();
}

void reader_filter_bitmap(Bitmap *bm)
{
    const Theme *t = theme();
    if (db.set.theme == 0)
        return;
    unsigned char lut[3][256];
    const unsigned char pc[3] = { t->paper.r, t->paper.g, t->paper.b };
    const unsigned char ic[3] = { t->ink.r, t->ink.g, t->ink.b };
    for (int c = 0; c < 3; c++)
        for (int v = 0; v < 256; v++)
            lut[c][v] = (unsigned char)(ic[c] + (pc[c] - ic[c]) * v / 255);
    for (int y = 0; y < bm->h; y++) {
        unsigned char *p = bm->px + (size_t)y * bm->stride;
        for (int x = 0; x < bm->w; x++, p += 3) {
            p[0] = lut[0][p[0]];
            p[1] = lut[1][p[1]];
            p[2] = lut[2][p[2]];
        }
    }
}

static int shown_page(int p)
{
    return p >= R.page && p < R.page + R.spread;
}

static PageTex *find_tex(int page, unsigned key)
{
    for (int i = 0; i < PAGE_CACHE; i++)
        if (R.cache[i].tex && R.cache[i].page == page && R.cache[i].key == key)
            return &R.cache[i];
    return NULL;
}

static PageTex *page_tex(int page)
{
    if (!R.doc || page < 0 || page >= reader_pages())
        return NULL;
    unsigned key = reader_render_key();
    PageTex *t = find_tex(page, key);
    if (t) {
        t->stamp = ++R.tick;
        return t;
    }
    int bw, bh;
    page_box(&bw, &bh);
    Bitmap bm;
    DocView view;
    int fixed = !reflow();
    if (!doc_render(R.doc, page, bw, bh, fixed && db.set.fit_width, fixed && db.set.crop, fixed ? R.zoom : 1.0f, &bm,
                    &view))
        return NULL;
    reader_filter_bitmap(&bm);
    PageTex *v = NULL;
    for (int i = 0; i < PAGE_CACHE && !v; i++)
        if (!R.cache[i].tex || R.cache[i].key != key)
            v = &R.cache[i];
    for (int i = 0; i < PAGE_CACHE && !v; i++) {
        PageTex *c = &R.cache[i];
        if (shown_page(c->page))
            continue;
        if (!v || c->stamp < v->stamp)
            v = c;
    }
    if (!v)
        v = &R.cache[0];
    if (v->tex)
        SDL_DestroyTexture(v->tex);
    v->tex = gfx_texture(&bm);
    v->page = page;
    v->key = key;
    v->view = view;
    v->stamp = ++R.tick;
    bitmap_free(&bm);
    return v->tex ? v : NULL;
}

static void layout_shown(void)
{
    R.nshown = 0;
    int total = 0, maxh = 0;
    for (int k = 0; k < R.spread; k++) {
        int p = R.page + k;
        if (p >= reader_pages())
            break;
        PageTex *t = page_tex(p);
        if (!t)
            continue;
        Shown *s = &R.shown[R.nshown++];
        s->page = p;
        s->view = t->view;
        s->dst = (SDL_Rect){ 0, 0, t->view.w, t->view.h };
        total += t->view.w + (R.nshown > 1 ? spread_gap() : 0);
        maxh = MAX(maxh, t->view.h);
    }
    R.content_w = total;
    R.content_h = maxh;
    int maxx = MAX(0, total - R.area.w), maxy = MAX(0, maxh - R.area.h);
    if (R.recenter) {
        R.pan_x = maxx / 2;
        R.recenter = 0;
    }
    if (R.from_bottom) {
        R.pan_y = maxy;
        R.from_bottom = 0;
    }
    R.pan_x = CLAMP(R.pan_x, 0, maxx);
    R.pan_y = CLAMP(R.pan_y, 0, maxy);
    int x = total <= R.area.w ? R.area.x + (R.area.w - total) / 2 : R.area.x - R.pan_x;
    int y0 = maxh <= R.area.h ? R.area.y + (R.area.h - maxh) / 2 : R.area.y - R.pan_y;
    for (int i = 0; i < R.nshown; i++) {
        Shown *s = &R.shown[i];
        s->dst.x = x;
        s->dst.y = y0 + (maxh - s->dst.h) / 2;
        x += s->dst.w + spread_gap();
    }
}

int reader_screen_to_page(int sx, int sy, int *page, DPoint *p)
{
    for (int i = 0; i < R.nshown; i++) {
        Shown *s = &R.shown[i];
        int slack = S(10);
        if (sx < s->dst.x - slack || sx >= s->dst.x + s->dst.w + slack || sy < s->dst.y - slack ||
            sy >= s->dst.y + s->dst.h + slack)
            continue;
        *page = s->page;
        p->x = (sx - s->dst.x) / s->view.scale + s->view.src.x0;
        p->y = (sy - s->dst.y) / s->view.scale + s->view.src.y0;
        return 1;
    }
    return 0;
}

SDL_Rect reader_page_to_screen(int page, DQuad q)
{
    for (int i = 0; i < R.nshown; i++) {
        Shown *s = &R.shown[i];
        if (s->page != page)
            continue;
        float x0 = fminf(fminf(q.ul.x, q.ll.x), fminf(q.ur.x, q.lr.x));
        float x1 = fmaxf(fmaxf(q.ul.x, q.ll.x), fmaxf(q.ur.x, q.lr.x));
        float y0 = fminf(fminf(q.ul.y, q.ur.y), fminf(q.ll.y, q.lr.y));
        float y1 = fmaxf(fmaxf(q.ul.y, q.ur.y), fmaxf(q.ll.y, q.lr.y));
        SDL_Rect r = { s->dst.x + (int)lroundf((x0 - s->view.src.x0) * s->view.scale),
                       s->dst.y + (int)lroundf((y0 - s->view.src.y0) * s->view.scale),
                       (int)lroundf((x1 - x0) * s->view.scale), (int)lroundf((y1 - y0) * s->view.scale) };
        return r;
    }
    return (SDL_Rect){ 0, 0, 0, 0 };
}

static void save_progress(void)
{
    if (!R.rec)
        return;
    int n = reader_pages();
    R.rec->page = R.page;
    R.rec->mark = doc_mark(R.doc, R.page);
    R.rec->pages = n;
    R.rec->progress = n > 0 ? CLAMP((float)MIN(R.page + R.spread, n) / (float)n, 0.0f, 1.0f) : 0;
    R.rec->opened = now_unix();
    store_touch();
}

static void learn_speed(int old_page, int new_page)
{
    Uint32 now = SDL_GetTicks();
    double el = (now - R.page_t0) / 1000.0;
    R.page_t0 = now;
    if (new_page != old_page + R.spread || el < 2.0 || el > 600.0)
        return;
    double spp = el / R.spread;
    db.set.spp = db.set.spp > 0 ? db.set.spp * 0.85 + spp * 0.15 : spp;
    long chars = index_chars_range(&R.index, old_page, old_page + R.spread - 1);
    if (chars > 80) {
        double cps = chars / el;
        db.set.cps = db.set.cps > 0 ? db.set.cps * 0.85 + cps * 0.15 : cps;
    }
    store_log_reading(0, R.spread);
}

static void set_page(int p, int from_bottom)
{
    p = align_page(p);
    if (p == R.page)
        return;
    learn_speed(R.page, p);
    R.page = p;
    R.pan_y = 0;
    R.from_bottom = from_bottom;
    text_clear_selection();
    save_progress();
    plugins_emit(KINDC_EVENT_PAGE, R.rec, R.page + 1, NULL, NULL);
    if (R.page + R.spread >= reader_pages() && !R.rec->finished) {
        R.rec->finished = 1;
        R.rec->finished_at = now_unix();
        store_touch();
        plugins_emit(KINDC_EVENT_BOOK_FINISHED, R.rec, R.page + 1, NULL, NULL);
    }
    app.dirty = 1;
}

void reader_go(int page, int jump)
{
    if (!R.doc)
        return;
    page = align_page(page);
    if (jump && page != R.page) {
        if (R.history.n >= 50)
            vec_remove(&R.history, 0);
        vec_push(&R.history, R.page);
    }
    set_page(page, 0);
}

void reader_go_back(void)
{
    if (!R.history.n) {
        gfx_toast(_("No previous position"));
        return;
    }
    int p = R.history.v[--R.history.n];
    set_page(p, 0);
    gfx_toast(_("Back to page %d"), p + 1);
}

void reader_next(void)
{
    if (R.page + R.spread >= reader_pages()) {
        if (!R.end_shown) {
            R.end_shown = 1;
            panel_end_of_book();
        } else {
            gfx_toast(_("End of book"));
        }
        return;
    }
    set_page(R.page + R.spread, 0);
}

void reader_prev(void)
{
    if (R.page <= 0) {
        gfx_toast(_("Beginning of book"));
        return;
    }
    set_page(R.page - R.spread, 0);
}

static void scroll_by(int dy)
{
    int maxy = MAX(0, R.content_h - R.area.h);
    if (maxy == 0 || (dy > 0 && R.pan_y >= maxy) || (dy < 0 && R.pan_y <= 0)) {
        if (dy > 0)
            reader_next();
        else if (R.page > 0)
            set_page(R.page - R.spread, maxy > 0);
        return;
    }
    R.pan_y = CLAMP(R.pan_y + dy, 0, maxy);
    app.dirty = 1;
}

static void wheel_scroll(int dy)
{
    static Uint32 last_turn;
    int maxy = MAX(0, R.content_h - R.area.h);
    int at_edge = maxy == 0 || (dy > 0 && R.pan_y >= maxy) || (dy < 0 && R.pan_y <= 0);
    Uint32 now = SDL_GetTicks();
    if (at_edge) {
        if (now - last_turn < 380)
            return;
        last_turn = now;
    } else {
        last_turn = now;
    }
    scroll_by(dy);
}

static void change_zoom(int dir)
{
    if (reflow()) {
        int v = CLAMP(db.set.font_size + dir, 0, 11);
        if (dir == 0)
            v = 4;
        if (v == db.set.font_size)
            return;
        db.set.font_size = v;
        store_touch();
        reader_apply_settings();
        gfx_toast(_("Font size: %g pt"), FONT_PT[v]);
        return;
    }
    float z = dir > 0 ? R.zoom * 1.2f : dir < 0 ? R.zoom / 1.2f : 1.0f;
    z = CLAMP(z, 0.5f, 6.0f);
    R.zoom = z;
    R.recenter = 1;
    gfx_toast(_("Zoom %d%%"), (int)lroundf(z * 100));
    app.dirty = 1;
}

int reader_is_bookmarked(int page)
{
    return R.rec && book_bookmark_at(R.rec, page, 0) >= 0;
}

void reader_toggle_bookmark(void)
{
    int i = book_bookmark_at(R.rec, R.page, 0);
    if (i >= 0) {
        book_remove_annot(R.rec, i);
        gfx_toast(_("Bookmark removed"));
    } else {
        Annot a = { 0 };
        a.kind = ANN_BOOKMARK;
        a.page = R.page;
        a.mark = doc_mark(R.doc, R.page);
        a.layout = doc_layout_key(R.doc);
        const char *ch = doc_chapter_title(R.doc, R.page);
        a.text = ch ? (char *)ch : NULL;
        book_add_annot(R.rec, &a);
        gfx_toast(_("Bookmark added"));
    }
    text_invalidate_geometry();
    app.dirty = 1;
}

long reader_location(int page)
{
    return index_location(&R.index, page);
}

double reader_seconds_left(int to_page)
{
    int from = R.page + R.spread;
    if (to_page < from)
        return 0;
    if (db.set.cps > 0) {
        long chars = index_chars_range(&R.index, from, to_page);
        return chars / db.set.cps;
    }
    if (db.set.spp > 0)
        return (to_page - from + 1) * db.set.spp;
    return -1;
}

const char *reader_progress_label(char *buf, size_t n)
{
    int pages = reader_pages();
    char tm[48];
    switch (db.set.progress_mode) {
    case PROG_PAGE:
        if (R.spread == 2 && R.page + 1 < pages)
            snprintf(buf, n, _("Pages %d–%d of %d"), R.page + 1, R.page + 2, pages);
        else
            snprintf(buf, n, _("Page %d of %d"), R.page + 1, pages);
        break;
    case PROG_LOCATION:
        snprintf(buf, n, _("Location %ld of %ld%s"), reader_location(R.page), index_locations(&R.index),
                 index_ready(&R.index) ? "" : "…");
        break;
    case PROG_CHAPTER_TIME: {
        double s = reader_seconds_left(doc_chapter_end(R.doc, R.page));
        if (s < 0) {
            snprintf(buf, n, "%s", _("Learning your reading speed…"));
        } else {
            format_duration(s, tm, sizeof tm);
            snprintf(buf, n, _("%s left in chapter"), tm);
        }
        break;
    }
    case PROG_BOOK_TIME: {
        double s = reader_seconds_left(pages - 1);
        if (s < 0) {
            snprintf(buf, n, "%s", _("Learning your reading speed…"));
        } else {
            format_duration(s, tm, sizeof tm);
            snprintf(buf, n, _("%s left in book"), tm);
        }
        break;
    }
    default:
        buf[0] = 0;
    }
    return buf;
}

void reader_cycle_progress(void)
{
    db.set.progress_mode = (db.set.progress_mode + 1) % PROG_MODES;
    store_touch();
    char b[128];
    reader_progress_label(b, sizeof b);
    gfx_toast("%s", db.set.progress_mode == PROG_NONE ? _("Progress hidden") : b);
}

static SDL_Rect header_btn(int k)
{
    int sz = S(46);
    return (SDL_Rect){ app.w - S(10) - (k + 1) * sz, (header_h() - sz) / 2, sz, sz };
}

static SDL_Rect bottom_rect(void)
{
    return (SDL_Rect){ 0, app.h - footer_h() - bottom_h(), app.w, bottom_h() };
}

static void slider_track(int *x0, int *x1, int *y)
{
    SDL_Rect b = bottom_rect();
    *x0 = S(36);
    *x1 = app.w - S(36);
    *y = b.y + S(52);
}

static SDL_Rect bottom_button(int k)
{
    SDL_Rect b = bottom_rect();
    int n = BTN_COUNT + (R.history.n ? 1 : 0);
    int w = (app.w - S(40)) / n;
    return (SDL_Rect){ S(20) + k * w, b.y + S(76), w, S(38) };
}

static void slider_set(int mx)
{
    int x0, x1, y;
    slider_track(&x0, &x1, &y);
    float f = CLAMP((float)(mx - x0) / (float)(x1 - x0), 0.0f, 1.0f);
    R.slide_page = (int)lroundf(f * (reader_pages() - 1));
    app.dirty = 1;
}

static SDL_Rect footer_label_rect(void)
{
    return (SDL_Rect){ 0, app.h - footer_h(), app.w / 2, footer_h() };
}

static void draw_ribbon(void)
{
    const Theme *t = theme();
    float x0 = (float)(app.w - S(54)), x1 = (float)(app.w - S(28)), y1 = (float)S(46);
    float xy[10] = { x0, 0, x1, 0, x1, y1, (x0 + x1) / 2, y1 - S(10), x0, y1 };
    gfx_poly(xy, 5, t->accent);
}

static void draw_hits(void)
{
    if (!R.search_term)
        return;
    unsigned key = reader_render_key() ^ (unsigned)R.page;
    if (R.hits_key != key) {
        R.hits_key = key;
        for (int i = 0; i < 2; i++) {
            R.nhits[i] = 0;
            R.hits_page[i] = -1;
        }
        for (int i = 0; i < R.nshown; i++) {
            R.hits_page[i] = R.shown[i].page;
            R.nhits[i] = doc_search(R.doc, R.shown[i].page, R.search_term, R.hits[i], MAX_HIT_QUADS);
        }
    }
    const Theme *t = theme();
    for (int i = 0; i < 2; i++) {
        for (int k = 0; k < R.nhits[i]; k++) {
            SDL_Rect r = reader_page_to_screen(R.hits_page[i], R.hits[i][k]);
            text_fill_quad(r, (SDL_Color){ 255, 200, 40, 255 }, db.set.theme != 3);
            gfx_frame(r.x - 1, r.y - 1, r.w + 2, r.h + 2, MAX(1, S(1)), t->accent);
        }
    }
}

static void draw_footer(void)
{
    const Theme *t = theme();
    int fy = app.h - footer_h();
    gfx_fill(0, fy, app.w, footer_h(), t->paper);
    int fh = gfx_font_h(app.f_small);
    int ty = fy + (footer_h() - fh) / 2;
    char left[160];
    reader_progress_label(left, sizeof left);
    gfx_text(app.f_small, left, S(18), ty, t->dim, ALIGN_LEFT, app.w / 2 - S(30));
    int n = reader_pages();
    int pct = n > 0 ? MIN(100, (int)((long)MIN(R.page + R.spread, n) * 100 / n)) : 0;
    char right[16];
    snprintf(right, sizeof right, "%d%%", pct);
    gfx_text(app.f_small, right, app.w - S(18), ty, t->dim, ALIGN_RIGHT, 0);
    if (db.set.show_clock) {
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        char clock[16];
        snprintf(clock, sizeof clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
        gfx_text(app.f_small, clock, app.w / 2 + S(70), ty, t->dim, ALIGN_CENTER, 0);
    }
    gfx_fill(0, app.h - S(2), app.w, S(2), t->line);
    gfx_fill(0, app.h - S(2), app.w * pct / 100, S(2), t->accent);
}

static void draw_chrome(void)
{
    const Theme *t = theme();
    int hh = header_h();
    gfx_fill_a(0, 0, app.w, hh, t->bar, 248);
    gfx_fill(0, hh - 1, app.w, 1, gfx_mix(t->bar, t->line, 0.85f));
    int fh = gfx_font_h(app.f_normal), fs = gfx_font_h(app.f_small);
    gfx_icon(ICON_CHEVRON_LEFT, S(24), hh / 2, S(22), t->accent);
    int lw = gfx_text(app.f_normal, _("Library"), S(38), (hh - fh) / 2, t->accent, ALIGN_LEFT, 0);
    int left = S(44) + lw + S(16), right = header_btn(HB_COUNT - 1).x - S(8);
    int cx = (left + right) / 2, cw = right - left;
    const char *ch = doc_chapter_title(R.doc, R.page);
    if (ch) {
        int y0 = (hh - fh - fs) / 2;
        gfx_text(app.f_bold, doc_title(R.doc), cx, y0, t->text, ALIGN_CENTER, cw);
        gfx_text(app.f_small, ch, cx, y0 + fh, t->dim, ALIGN_CENTER, cw);
    } else {
        gfx_text(app.f_bold, doc_title(R.doc), cx, (hh - fh) / 2, t->text, ALIGN_CENTER, cw);
    }
    SDL_Rect r;
    r = header_btn(HB_MENU);
    gfx_icon(ICON_MENU, r.x + r.w / 2, r.y + r.h / 2, S(20), t->accent);
    r = header_btn(HB_BOOKMARK);
    if (reader_is_bookmarked(R.page))
        gfx_icon(ICON_BOOKMARK, r.x + r.w / 2, r.y + r.h / 2, S(20), t->accent);
    else {
        float x = (float)(r.x + r.w / 2), y = (float)(r.y + r.h / 2), h = (float)S(10);
        float xy[12] = { x - h * 0.6f, y - h, x + h * 0.6f, y - h, x + h * 0.6f, y + h, x, y + h * 0.45f,
                         x - h * 0.6f, y + h, x - h * 0.6f, y - h };
        gfx_polyline(xy, 6, (float)S(2), t->accent);
    }
    r = header_btn(HB_SEARCH);
    gfx_icon(ICON_SEARCH, r.x + r.w / 2, r.y + r.h / 2, S(20), t->accent);
    r = header_btn(HB_FONT);
    gfx_text(app.f_large, _("Aa"), r.x + r.w / 2, r.y + (r.h - gfx_font_h(app.f_large)) / 2, t->accent, ALIGN_CENTER, 0);

    SDL_Rect b = bottom_rect();
    gfx_fill_a(b.x, b.y, b.w, b.h, t->bar, 248);
    gfx_fill(b.x, b.y, b.w, 1, gfx_mix(t->bar, t->line, 0.85f));
    int n = reader_pages();
    int pg = R.sliding ? R.slide_page : R.page;
    int x0, x1, y;
    slider_track(&x0, &x1, &y);
    char lbl[96];
    if (R.sliding || db.set.progress_mode != PROG_LOCATION)
        snprintf(lbl, sizeof lbl, _("Page %d of %d"), pg + 1, n);
    else
        snprintf(lbl, sizeof lbl, _("Location %ld of %ld"), reader_location(pg), index_locations(&R.index));
    int w = gfx_text(app.f_small, lbl, x0, b.y + S(16), t->text, ALIGN_LEFT, 0);
    const char *sch = doc_chapter_title(R.doc, pg);
    if (sch)
        gfx_text(app.f_small, sch, x1, b.y + S(16), t->dim, ALIGN_RIGHT, x1 - x0 - w - S(24));
    gfx_round(x0, y - S(2), x1 - x0, S(4), S(2), t->line);
    int kx = x0 + (int)((long)(x1 - x0) * pg / MAX(1, n - 1));
    gfx_round(x0, y - S(2), kx - x0, S(4), S(2), t->accent);
    for (int i = 0; i < doc_toc_count(R.doc); i++) {
        const DocTocEntry *e = doc_toc(R.doc, i);
        if (e->level == 0 && e->page > 0) {
            int tx = x0 + (int)((long)(x1 - x0) * e->page / MAX(1, n - 1));
            gfx_fill(tx, y - S(5), 1, S(10), t->dim);
        }
    }
    gfx_soft_shadow(kx - S(12), y - S(12), S(24), S(24), S(12), S(6), S(2), 70);
    gfx_disc((float)kx, (float)y, (float)S(12), (SDL_Color){ 255, 255, 255, 255 });
    int k = 0;
    if (R.history.n) {
        SDL_Rect br = bottom_button(k++);
        char back[48];
        snprintf(back, sizeof back, _("‹ Back to p. %d"), R.history.v[R.history.n - 1] + 1);
        gfx_round(br.x + S(4), br.y, br.w - S(8), br.h, br.h / 2, t->accent);
        gfx_text(app.f_small_bold, back, br.x + br.w / 2, br.y + (br.h - fs) / 2, (SDL_Color){ 255, 255, 255, 255 }, ALIGN_CENTER,
                 br.w - S(16));
    }
    for (int i = 0; i < BTN_COUNT; i++, k++) {
        SDL_Rect br = bottom_button(k);
        gfx_round(br.x + S(4), br.y, br.w - S(8), br.h, br.h / 2, gfx_mix(t->bar, t->accent, 0.12f));
        gfx_text(app.f_small_bold, _(BTN_LABELS[i]), br.x + br.w / 2, br.y + (br.h - fs) / 2, t->accent, ALIGN_CENTER,
                 br.w - S(16));
    }
}

static void reader_draw(void)
{
    if (!R.doc)
        return;
    const Theme *t = theme();
    SDL_SetRenderDrawColor(app.ren, t->paper.r, t->paper.g, t->paper.b, 255);
    SDL_RenderClear(app.ren);
    layout_shown();
    SDL_RenderSetClipRect(app.ren, &R.area);
    for (int i = 0; i < R.nshown; i++) {
        PageTex *pt = find_tex(R.shown[i].page, reader_render_key());
        if (pt)
            SDL_RenderCopy(app.ren, pt->tex, NULL, &R.shown[i].dst);
    }
    if (R.nshown == 2) {
        int gx = R.shown[1].dst.x - spread_gap() / 2;
        gfx_fill_a(gx, R.area.y + S(30), 1, R.area.h - S(60), t->line, 200);
    }
    text_draw_annotations();
    draw_hits();
    text_draw_selection();
    SDL_RenderSetClipRect(app.ren, NULL);
    if (!R.nshown)
        gfx_text(app.f_normal, _("Could not display this page"), app.w / 2, R.area.h / 2, t->dim, ALIGN_CENTER,
                 app.w - S(40));
    if (R.content_h > R.area.h) {
        int th = MAX(S(20), R.area.h * R.area.h / R.content_h);
        int ty = (R.area.h - th) * R.pan_y / MAX(1, R.content_h - R.area.h);
        gfx_fill_a(app.w - S(6), ty, S(3), th, t->dim, 150);
    }
    for (int i = 0; i < R.nshown; i++)
        if (reader_is_bookmarked(R.shown[i].page)) {
            draw_ribbon();
            break;
        }
    draw_footer();
    if (R.chrome)
        draw_chrome();
}

static int chrome_click(int mx, int my)
{
    if (!R.chrome)
        return 0;
    if (my < header_h()) {
        if (mx < S(160)) {
            reader_to_library();
            return 1;
        }
        for (int k = 0; k < HB_COUNT; k++) {
            SDL_Rect r = header_btn(k);
            if (!gfx_hit(&r, mx, my))
                continue;
            switch (k) {
            case HB_MENU: panel_reader_menu(app.w - S(320), header_h()); break;
            case HB_BOOKMARK: reader_toggle_bookmark(); break;
            case HB_SEARCH: panel_search_prompt(); break;
            case HB_FONT: panel_settings(); break;
            }
        }
        return 1;
    }
    SDL_Rect b = bottom_rect();
    if (my >= b.y && my < b.y + b.h) {
        int k = 0;
        if (R.history.n) {
            SDL_Rect br = bottom_button(k++);
            if (gfx_hit(&br, mx, my)) {
                reader_go_back();
                return 1;
            }
        }
        for (int i = 0; i < BTN_COUNT; i++, k++) {
            SDL_Rect br = bottom_button(k);
            if (!gfx_hit(&br, mx, my))
                continue;
            switch (i) {
            case BTN_TOC: panel_toc(); break;
            case BTN_NOTES: panel_notes(); break;
            case BTN_OVERVIEW: panel_overview(); break;
            case BTN_GOTO: panel_goto(); break;
            }
        }
        return 1;
    }
    return 0;
}

static struct {
    int pending;
    int x, y;
    Uint32 t;
} tap;

static void do_tap(int mx, int my)
{
    app.dirty = 1;
    if (mx > app.w - S(72) && my < S(56)) {
        reader_toggle_bookmark();
        return;
    }
    if (text_tap_annotation(mx, my) || text_follow_link(mx, my))
        return;
    if (my < R.area.h / 8) {
        R.chrome = !R.chrome;
    } else if (mx < app.w / 3) {
        reader_prev();
    } else if (mx > app.w * 2 / 3) {
        reader_next();
    } else {
        R.chrome = !R.chrome;
    }
    app.dirty = 1;
}

static int on_text(int mx, int my)
{
    int page;
    DPoint p;
    return reader_screen_to_page(mx, my, &page, &p) && doc_hit_text(R.doc, page, p);
}

void reader_to_library(void)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s", R.path ? R.path : "");
    app_switch(&LIBRARY_VIEW);
    reader_shutdown();
    library_focus(path);
}

static void key_event(const SDL_Event *e)
{
    SDL_Keycode k = e->key.keysym.sym;
    Uint16 mod = e->key.keysym.mod;
    int shift = (mod & KMOD_SHIFT) != 0, ctrl = (mod & KMOD_CTRL) != 0, alt = (mod & KMOD_ALT) != 0;
    if (ctrl) {
        switch (k) {
        case SDLK_f: panel_search_prompt(); break;
        case SDLK_p: plugins_menu_open(KINDC_SCOPE_READER, NULL, app.w - S(320), S(56)); break;
        case SDLK_g: panel_search_step(shift ? -1 : 1); break;
        case SDLK_c:
            if (R.sel.active) {
                char *s = doc_copy(R.doc, R.sel.page, R.sel.a, R.sel.b);
                SDL_SetClipboardText(s);
                free(s);
                gfx_toast(_("Text copied"));
            }
            break;
        case SDLK_EQUALS:
        case SDLK_PLUS:
        case SDLK_KP_PLUS: change_zoom(1); break;
        case SDLK_MINUS:
        case SDLK_KP_MINUS: change_zoom(-1); break;
        case SDLK_0: change_zoom(0); break;
        }
        return;
    }
    if (alt) {
        if (k == SDLK_LEFT)
            reader_go_back();
        return;
    }
    switch (k) {
    case SDLK_RIGHT:
    case SDLK_n:
        if (k == SDLK_n && !shift) {
            panel_notes();
            break;
        }
        reader_next();
        break;
    case SDLK_LEFT:
    case SDLK_p:
    case SDLK_BACKSPACE:
        reader_prev();
        break;
    case SDLK_SPACE:
    case SDLK_PAGEDOWN:
        scroll_by(shift && k == SDLK_SPACE ? -(R.area.h * 9 / 10) : R.area.h * 9 / 10);
        break;
    case SDLK_PAGEUP: scroll_by(-(R.area.h * 9 / 10)); break;
    case SDLK_DOWN:
    case SDLK_j: scroll_by(R.area.h / 8); break;
    case SDLK_UP:
    case SDLK_k: scroll_by(-(R.area.h / 8)); break;
    case SDLK_HOME: reader_go(0, 1); break;
    case SDLK_END: reader_go(reader_pages() - 1, 1); break;
    case SDLK_t: panel_toc(); break;
    case SDLK_b:
        if (shift)
            panel_notes();
        else
            reader_toggle_bookmark();
        break;
    case SDLK_l: panel_notes(); break;
    case SDLK_g: panel_goto(); break;
    case SDLK_a: panel_settings(); break;
    case SDLK_o: panel_overview(); break;
    case SDLK_m: gfx_cycle_theme(); reader_invalidate(); break;
    case SDLK_SLASH: panel_search_prompt(); break;
    case SDLK_F3: panel_search_step(shift ? -1 : 1); break;
    case SDLK_i: book_info_open(R.rec); break;
    case SDLK_f: {
        app.fullscreen = !app.fullscreen;
        SDL_SetWindowFullscreen(app.win, app.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        break;
    }
    case SDLK_w:
        if (reflow()) {
            gfx_toast(_("Fit width only applies to PDFs"));
            break;
        }
        db.set.fit_width = !db.set.fit_width;
        R.pan_y = 0;
        R.recenter = 1;
        store_touch();
        reader_apply_settings();
        gfx_toast(db.set.fit_width ? _("Fit width") : _("Whole page"));
        break;
    case SDLK_c:
        if (reflow()) {
            gfx_toast(_("Margin cropping only applies to PDFs"));
            break;
        }
        db.set.crop = !db.set.crop;
        store_touch();
        reader_invalidate();
        gfx_toast(db.set.crop ? _("Margins cropped") : _("Original margins"));
        break;
    case SDLK_d:
        if (R.sel.active) {
            char *s = doc_copy(R.doc, R.sel.page, R.sel.a, R.sel.b);
            char *ctx = doc_sentence_at(R.doc, R.sel.page, R.sel.a, R.sel.b);
            text_lookup_word(s, ctx);
            free(s);
            free(ctx);
        } else {
            gfx_toast(_("Select a word (double click or press and hold)"));
        }
        break;
    case SDLK_0:
    case SDLK_KP_0: change_zoom(0); break;
    case SDLK_TAB:
        R.chrome = !R.chrome;
        break;
    case SDLK_F10:
    case SDLK_MENU:
    case SDLK_APPLICATION: panel_reader_menu(app.w - S(320), header_h()); break;
    case SDLK_h:
    case SDLK_F1: help_open(1); break;
    case SDLK_ESCAPE:
        if (R.sel.active)
            text_clear_selection();
        else if (R.search_term) {
            free(R.search_term);
            R.search_term = NULL;
            R.hits_key = 0;
        } else if (R.chrome)
            R.chrome = 0;
        else
            reader_to_library();
        break;
    case SDLK_q: reader_to_library(); return;
    }
    app.dirty = 1;
}

static void reader_event(const SDL_Event *e)
{
    if (!R.doc)
        return;
    int mx, my;
    switch (e->type) {
    case SDL_KEYDOWN:
        tap.pending = 0;
        key_event(e);
        break;
    case SDL_TEXTINPUT: {
        const char *s = e->text.text;
        if (!strcmp(s, "+") || !strcmp(s, "="))
            change_zoom(1);
        else if (!strcmp(s, "-"))
            change_zoom(-1);
        else if (!strcmp(s, "?"))
            help_open(1);
        break;
    }
    case SDL_MOUSEWHEEL:
        if (SDL_GetModState() & KMOD_CTRL)
            change_zoom(e->wheel.y > 0 ? 1 : -1);
        else
            wheel_scroll(-e->wheel.y * S(90));
        break;
    case SDL_MOUSEBUTTONDOWN:
        gfx_mouse(e, &mx, &my);
        if (e->button.button != SDL_BUTTON_LEFT)
            break;
        R.down = 1;
        R.moved = 0;
        R.long_press = 0;
        R.press_x = mx;
        R.press_y = my;
        R.press_t = SDL_GetTicks();
        R.press_clicks = e->button.clicks;
        R.pan0_x = R.pan_x;
        R.pan0_y = R.pan_y;
        if (R.chrome) {
            SDL_Rect b = bottom_rect();
            int x0, x1, y;
            slider_track(&x0, &x1, &y);
            if (my >= b.y && my < b.y + S(70)) {
                R.sliding = 1;
                slider_set(mx);
                break;
            }
        }
        if (SDL_GetModState() & KMOD_SHIFT)
            text_press(mx, my, 1);
        break;
    case SDL_MOUSEMOTION:
        if (!R.down)
            break;
        gfx_mouse(e, &mx, &my);
        if (R.sliding) {
            slider_set(mx);
            break;
        }
        if (R.sel.dragging) {
            text_drag(mx, my);
            break;
        }
        if (abs(mx - R.press_x) > S(8) || abs(my - R.press_y) > S(8))
            R.moved = 1;
        if (R.moved && (R.content_w > R.area.w || R.content_h > R.area.h)) {
            R.pan_x = R.pan0_x - (mx - R.press_x);
            R.pan_y = R.pan0_y - (my - R.press_y);
            app.dirty = 1;
        }
        break;
    case SDL_MOUSEBUTTONUP:
        gfx_mouse(e, &mx, &my);
        if (e->button.button == SDL_BUTTON_RIGHT) {
            if (!text_tap_annotation(mx, my))
                panel_reader_menu(mx, my);
            break;
        }
        if (e->button.button != SDL_BUTTON_LEFT || !R.down)
            break;
        R.down = 0;
        if (R.sliding) {
            R.sliding = 0;
            reader_go(R.slide_page, 1);
            break;
        }
        if (R.sel.dragging) {
            text_release(mx, my);
            break;
        }
        if (R.moved) {
            int dx = mx - R.press_x, dy = my - R.press_y;
            if (R.content_w <= R.area.w && R.content_h <= R.area.h && abs(dx) > S(60) && abs(dx) > abs(dy) * 2) {
                if (dx < 0)
                    reader_next();
                else
                    reader_prev();
            }
            break;
        }
        if (R.sel.active) {
            text_clear_selection();
            break;
        }
        if (e->button.clicks >= 2 || R.press_clicks >= 2) {
            tap.pending = 0;
            text_press(mx, my, 2);
            break;
        }
        if (my >= app.h - footer_h() && !R.chrome) {
            SDL_Rect fl = footer_label_rect();
            if (gfx_hit(&fl, mx, my))
                reader_cycle_progress();
            break;
        }
        if (chrome_click(mx, my))
            break;
        if (on_text(mx, my)) {
            tap.pending = 1;
            tap.x = mx;
            tap.y = my;
            tap.t = SDL_GetTicks();
        } else {
            do_tap(mx, my);
        }
        break;
    }
}

static void reader_tick(void)
{
    if (!R.doc)
        return;
    Uint32 now = SDL_GetTicks();
    if (R.sel.active && !R.sel.dragging && !R.down && sheet_count() == 0)
        text_clear_selection();
    if (R.down && !R.moved && !R.sliding && !R.sel.dragging && !R.long_press && now - R.press_t > 480) {
        R.long_press = 1;
        tap.pending = 0;
        text_long_press();
    }
    if (tap.pending && now - tap.t > 280) {
        tap.pending = 0;
        do_tap(tap.x, tap.y);
    }
    if (R.last_tick) {
        Uint32 dt = now - R.last_tick;
        if (dt < 5000 && now - app.last_input < 180000)
            R.read_ms += dt;
    }
    R.last_tick = now;
    if (R.read_ms >= 15000) {
        long secs = (long)(R.read_ms / 1000);
        R.read_ms -= secs * 1000.0;
        R.rec->seconds += secs;
        store_log_reading(secs, 0);
        habits_after_reading();
    }
    static int last_minute = -1;
    int minute = (int)(time(NULL) / 60);
    if (minute != last_minute) {
        last_minute = minute;
        if (db.set.show_clock || db.set.progress_mode == PROG_CHAPTER_TIME || db.set.progress_mode == PROG_BOOK_TIME)
            app.dirty = 1;
    }
}

static int reader_idle(void)
{
    if (!R.doc || R.down)
        return 0;
    unsigned key = reader_render_key();
    int want[4] = { R.page + R.spread, R.page - R.spread, R.page + R.spread + 1, R.page - 1 };
    for (int i = 0; i < (R.spread == 2 ? 4 : 2); i++) {
        int p = want[i];
        if (p < 0 || p >= reader_pages() || find_tex(p, key))
            continue;
        page_tex(p);
        return 1;
    }
    if (index_step(&R.index, R.doc, R.page, 8)) {
        if (index_ready(&R.index) && db.set.progress_mode != PROG_PAGE)
            app.dirty = 1;
        return !index_ready(&R.index);
    }
    return 0;
}

static void reader_resize(void)
{
    reader_apply_settings();
}

static void reader_leave(void)
{
    if (R.doc && R.rec) {
        save_progress();
        long secs = (long)(R.read_ms / 1000);
        R.rec->seconds += secs;
        store_log_reading(secs, 0);
        R.read_ms = 0;
        habits_after_reading();
    }
}

int reader_attach(Doc *d, const char *path)
{
    reader_shutdown();
    R.doc = d;
    R.path = xstrdup(path);
    R.rec = store_book(path, 1);
    BookRec *b = R.rec;
    str_set(&b->title, doc_title(d));
    if (doc_author(d))
        str_set(&b->author, doc_author(d));
    str_set(&b->format, doc_format(d));
    path_stat(path, &b->size, &b->mtime);
    R.zoom = 1.0f;
    compute_area();
    apply_layout();
    compute_area();
    int p = reflow() && b->opened ? doc_find_mark(d, b->mark) : b->page;
    if (p < 0 || p >= reader_pages())
        p = CLAMP(b->page, 0, reader_pages() - 1);
    R.page = align_page(p);
    R.page_t0 = SDL_GetTicks();
    R.end_shown = R.page + R.spread >= reader_pages();
    b->pages = reader_pages();
    index_reset(&R.index, reader_pages(), doc_layout_key(d));
    save_progress();
    library_refresh_book(path);
    char title[512];
    snprintf(title, sizeof title, "%s — Kindc", doc_title(d));
    app_switch(&READER_VIEW);
    SDL_SetWindowTitle(app.win, title);
    app.dirty = 1;
    plugins_emit(KINDC_EVENT_BOOK_OPEN, R.rec, R.page + 1, NULL, NULL);
    return 1;
}

int reader_open(const char *path)
{
    char real[PATH_MAX];
    if (!realpath(path, real))
        snprintf(real, sizeof real, "%s", path);
    DocStatus st;
    Doc *d = doc_open(real, NULL, &st);
    if (!d && st == DOC_ERR_PASSWORD) {
        panel_password(real);
        return 1;
    }
    if (!d)
        return 0;
    return reader_attach(d, real);
}

void reader_show_notes(void)
{
    if (R.doc)
        panel_notes();
}

const char *reader_path(void)
{
    return R.path;
}

const BookRec *reader_book(void)
{
    return R.doc && app.view == &READER_VIEW ? R.rec : NULL;
}

int reader_current_page(void)
{
    return R.page;
}

char *reader_page_text(int page)
{
    if (!R.doc || page < 0 || page >= reader_pages())
        return NULL;
    return doc_page_text(R.doc, page);
}

int reader_jump(int page)
{
    if (!R.doc || page < 0 || page >= reader_pages())
        return 0;
    reader_go(page, 1);
    return 1;
}

void reader_shutdown(void)
{
    if (R.doc) {
        reader_leave();
        plugins_emit(KINDC_EVENT_BOOK_CLOSE, R.rec, R.page + 1, NULL, NULL);
        doc_close(R.doc);
    }
    for (int i = 0; i < PAGE_CACHE; i++)
        if (R.cache[i].tex)
            SDL_DestroyTexture(R.cache[i].tex);
    text_invalidate_geometry();
    vec_free(&R.geom);
    vec_free(&R.history);
    search_free(R.search);
    free(R.search_term);
    free(R.path);
    free(R.password);
    index_free(&R.index);
    memset(&R, 0, sizeof R);
    tap.pending = 0;
}

const View READER_VIEW = {
    .name = "reader",
    .leave = reader_leave,
    .event = reader_event,
    .draw = reader_draw,
    .idle = reader_idle,
    .tick = reader_tick,
    .resize = reader_resize,
};
