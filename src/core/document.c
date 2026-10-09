#include "document.h"
#include "util.h"

#include <math.h>
#include <mupdf/fitz.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

#define TEXT_CACHE 6

typedef struct {
    fz_stext_page *st;
    int page;
    unsigned key;
    unsigned stamp;
} TextSlot;

struct Doc {
    fz_document *fz;
    char *path;
    char *title;
    char *author;
    char *format;
    int pages;
    int reflowable;
    unsigned layout_key;
    VEC(DocTocEntry) toc;
    TextSlot text[TEXT_CACHE];
    unsigned tick;
};

static fz_context *ctx;

static void quiet(void *user, const char *msg)
{
    (void)user;
    (void)msg;
}

int doc_init(void)
{
    ctx = fz_new_context(NULL, NULL, 384u << 20);
    if (!ctx)
        return 0;
    fz_set_warning_callback(ctx, quiet, NULL);
    fz_set_error_callback(ctx, quiet, NULL);
    int ok = 1;
    fz_try(ctx)
        fz_register_document_handlers(ctx);
    fz_catch(ctx)
        ok = 0;
    if (!ok) {
        fz_drop_context(ctx);
        ctx = NULL;
    }
    return ok;
}

void doc_shutdown(void)
{
    if (ctx)
        fz_drop_context(ctx);
    ctx = NULL;
}

static const char *const EXTENSIONS[] = { ".pdf", ".epub", ".cbz", ".xps", ".oxps", ".fb2", ".mobi", ".txt", ".html", ".xhtml", NULL };

const char *const *doc_extensions(void)
{
    return EXTENSIONS;
}

int doc_supported(const char *name)
{
    const char *const *ext = EXTENSIONS;
    const char *dot = path_ext(name);
    for (int i = 0; ext[i]; i++)
        if (strcasecmp(dot, ext[i]) == 0)
            return 1;
    return 0;
}

static char *meta(fz_document *d, const char *key)
{
    char buf[512] = "";
    int n = -1;
    fz_var(n);
    fz_try(ctx)
        n = fz_lookup_metadata(ctx, d, key, buf, sizeof buf);
    fz_catch(ctx)
        n = -1;
    if (n <= 0 || str_empty(buf))
        return NULL;
    if (strncmp(buf, "Microsoft Word", 14) == 0 || strcasecmp(buf, "untitled") == 0)
        return NULL;
    squash_space(buf);
    return xstrdup(buf);
}

static void toc_clear(Doc *d)
{
    for (int i = 0; i < d->toc.n; i++)
        free(d->toc.v[i].title);
    d->toc.n = 0;
}

static void toc_flatten(Doc *d, fz_outline *o, int level)
{
    fz_var(o);
    for (; o; o = o->next) {
        int page = -1;
        fz_var(page);
        if (o->page.page >= 0) {
            fz_try(ctx)
                page = fz_page_number_from_location(ctx, d->fz, o->page);
            fz_catch(ctx)
                page = -1;
        } else if (o->uri) {
            fz_try(ctx)
                page = fz_page_number_from_location(ctx, d->fz, fz_resolve_link(ctx, d->fz, o->uri, NULL, NULL));
            fz_catch(ctx)
                page = -1;
        }
        if (o->title && !str_empty(o->title)) {
            DocTocEntry e = { xstrdup(o->title), page, level };
            squash_space(e.title);
            vec_push(&d->toc, e);
        }
        if (o->down)
            toc_flatten(d, o->down, level + 1);
    }
}

static void toc_load(Doc *d)
{
    toc_clear(d);
    fz_outline *ol = NULL;
    fz_var(ol);
    fz_try(ctx)
        ol = fz_load_outline(ctx, d->fz);
    fz_catch(ctx)
        ol = NULL;
    if (ol) {
        toc_flatten(d, ol, 0);
        fz_drop_outline(ctx, ol);
    }
}

static void text_clear(Doc *d)
{
    for (int i = 0; i < TEXT_CACHE; i++) {
        if (d->text[i].st)
            fz_drop_stext_page(ctx, d->text[i].st);
        memset(&d->text[i], 0, sizeof d->text[i]);
    }
}

static int count_pages(fz_document *fz)
{
    int n = 0;
    fz_var(n);
    fz_try(ctx)
        n = fz_count_pages(ctx, fz);
    fz_catch(ctx)
        n = 0;
    return n;
}

Doc *doc_open(const char *path, const char *password, DocStatus *status)
{
    fz_document *fz = NULL;
    DocStatus st = DOC_OK;
    fz_var(fz);
    fz_var(st);
    fz_try(ctx)
    {
        fz = fz_open_document(ctx, path);
        if (fz_needs_password(ctx, fz)) {
            if (!fz_authenticate_password(ctx, fz, password ? password : ""))
                st = DOC_ERR_PASSWORD;
        }
    }
    fz_catch(ctx)
        st = DOC_ERR_OPEN;

    if (st == DOC_OK && fz && count_pages(fz) <= 0)
        st = DOC_ERR_EMPTY;
    if (st != DOC_OK) {
        if (fz)
            fz_drop_document(ctx, fz);
        if (status)
            *status = st;
        return NULL;
    }

    Doc *d = xcalloc(1, sizeof *d);
    d->fz = fz;
    d->path = xstrdup(path);
    d->reflowable = fz_is_document_reflowable(ctx, fz);
    d->pages = count_pages(fz);
    d->title = meta(fz, FZ_META_INFO_TITLE);
    if (!d->title)
        d->title = path_stem(path);
    d->author = meta(fz, FZ_META_INFO_AUTHOR);
    d->format = meta(fz, FZ_META_FORMAT);
    if (!d->format)
        d->format = xstrdup(_("Document"));
    toc_load(d);
    if (status)
        *status = DOC_OK;
    return d;
}

void doc_close(Doc *d)
{
    if (!d)
        return;
    text_clear(d);
    toc_clear(d);
    vec_free(&d->toc);
    fz_drop_document(ctx, d->fz);
    free(d->path);
    free(d->title);
    free(d->author);
    free(d->format);
    free(d);
}

int doc_reflowable(const Doc *d)
{
    return d->reflowable;
}

static void apply_css(const DocStyle *s)
{
    Str css = { 0 };
    str_printf(&css, "@page{margin:%.2fem %.2fem !important}", s->margin * 0.6f, s->margin);
    str_puts(&css, "body{margin:0 !important;padding:0 !important}");
    if (s->family)
        str_printf(&css, "body,p,div,span,li,blockquote,td,th,a,em,i,b,strong,h1,h2,h3,h4,h5,h6"
                         "{font-family:%s !important}", s->family);
    if (s->line_height > 0)
        str_printf(&css, "body,p,div,li,blockquote{line-height:%.2f !important}", s->line_height);
    if (s->align)
        str_printf(&css, "p,div,li,blockquote{text-align:%s !important}", s->align);
    fz_try(ctx)
    {
        fz_set_use_document_css(ctx, s->publisher_css || !s->family);
        fz_set_user_css(ctx, css.s);
    }
    fz_catch(ctx)
    {
    }
    str_free(&css);
}

void doc_set_style(Doc *d, const DocStyle *s, float page_w, float page_h)
{
    if (!d->reflowable)
        return;
    uint64_t h = hash_bytes(s, sizeof *s, 0);
    h = hash_str(s->family, h);
    h = hash_str(s->align, h);
    h = hash_bytes(&page_w, sizeof page_w, h);
    h = hash_bytes(&page_h, sizeof page_h, h);
    unsigned key = (unsigned)(h ^ (h >> 32)) | 1u;
    if (key == d->layout_key)
        return;
    apply_css(s);
    fz_try(ctx)
        fz_layout_document(ctx, d->fz, page_w, page_h, s->em);
    fz_catch(ctx)
    {
    }
    d->layout_key = key;
    d->pages = count_pages(d->fz);
    if (d->pages < 1)
        d->pages = 1;
    text_clear(d);
    toc_load(d);
}

unsigned doc_layout_key(const Doc *d)
{
    return d->layout_key;
}

int doc_pages(const Doc *d) { return d->pages; }
const char *doc_path(const Doc *d) { return d->path; }
const char *doc_title(const Doc *d) { return d->title; }
const char *doc_author(const Doc *d) { return d->author; }
const char *doc_format(const Doc *d) { return d->format; }
int doc_toc_count(const Doc *d) { return d->toc.n; }

const DocTocEntry *doc_toc(const Doc *d, int i)
{
    return i >= 0 && i < d->toc.n ? &d->toc.v[i] : NULL;
}

int doc_chapter_index(const Doc *d, int page)
{
    int best = -1, best_page = -1;
    for (int i = 0; i < d->toc.n; i++) {
        int p = d->toc.v[i].page;
        if (p >= 0 && p <= page && p >= best_page) {
            best = i;
            best_page = p;
        }
    }
    return best;
}

const char *doc_chapter_title(const Doc *d, int page)
{
    int i = doc_chapter_index(d, page);
    return i >= 0 ? d->toc.v[i].title : NULL;
}

int doc_chapter_end(const Doc *d, int page)
{
    int end = d->pages - 1;
    for (int i = 0; i < d->toc.n; i++) {
        int p = d->toc.v[i].page;
        if (p > page && p - 1 < end)
            end = p - 1;
    }
    return end;
}

#define MARK_SCALE 10000000L

long doc_mark(Doc *d, int page)
{
    if (!d->reflowable)
        return page;
    long m = page;
    fz_var(m);
    fz_try(ctx)
    {
        fz_location loc = fz_location_from_page_number(ctx, d->fz, page);
        int n = fz_count_chapter_pages(ctx, d->fz, loc.chapter);
        long frac = n > 0 ? (long)((double)loc.page / n * MARK_SCALE) : 0;
        m = (long)loc.chapter * MARK_SCALE + CLAMP(frac, 0, MARK_SCALE - 1);
    }
    fz_catch(ctx)
        m = page;
    return m;
}

int doc_find_mark(Doc *d, long mark)
{
    if (mark < 0)
        return -1;
    if (!d->reflowable)
        return mark >= 0 && mark < d->pages ? (int)mark : -1;
    int p = -1;
    fz_var(p);
    fz_try(ctx)
    {
        int chapter = (int)(mark / MARK_SCALE);
        double frac = (double)(mark % MARK_SCALE) / MARK_SCALE;
        if (chapter >= 0 && chapter < fz_count_chapters(ctx, d->fz)) {
            int n = fz_count_chapter_pages(ctx, d->fz, chapter);
            int in = n > 0 ? CLAMP((int)(frac * n + 1e-6), 0, n - 1) : 0;
            p = fz_page_number_from_location(ctx, d->fz, fz_make_location(chapter, in));
        }
    }
    fz_catch(ctx)
        p = -1;
    if (p < 0 || p >= d->pages)
        return -1;
    return p;
}

static int render_page(fz_document *fz, int pageno, int box_w, int box_h, int fit_width, int crop,
                       float zoom, Bitmap *out, DocView *view)
{
    fz_page *page = NULL;
    fz_pixmap *pix = NULL;
    fz_device *dev = NULL;
    int ok = 0;
    fz_var(page);
    fz_var(pix);
    fz_var(dev);
    fz_var(ok);
    fz_var(box_w);
    fz_var(box_h);
    memset(out, 0, sizeof *out);
    box_w = MAX(box_w, 16);
    box_h = MAX(box_h, 16);

    fz_try(ctx)
    {
        page = fz_load_page(ctx, fz, pageno);
        fz_rect r = fz_bound_page(ctx, page);
        if (crop) {
            fz_rect bb = fz_empty_rect;
            dev = fz_new_bbox_device(ctx, &bb);
            fz_run_page(ctx, page, dev, fz_identity, NULL);
            fz_close_device(ctx, dev);
            fz_drop_device(ctx, dev);
            dev = NULL;
            if (!fz_is_empty_rect(bb)) {
                bb.x0 -= 6;
                bb.y0 -= 6;
                bb.x1 += 6;
                bb.y1 += 6;
                fz_rect c = fz_intersect_rect(r, bb);
                if (!fz_is_empty_rect(c) && (c.x1 - c.x0) > (r.x1 - r.x0) * 0.25f)
                    r = c;
            }
        }
        float pw = r.x1 - r.x0, ph = r.y1 - r.y0;
        if (pw < 1 || ph < 1)
            fz_throw(ctx, FZ_ERROR_GENERIC, "empty page");
        float sc = fit_width ? box_w / pw : fminf(box_w / pw, box_h / ph);
        sc *= zoom;
        float lim = 8192.0f / fmaxf(pw, ph);
        if (sc > lim)
            sc = lim;

        fz_matrix ctm = fz_scale(sc, sc);
        fz_irect ib = fz_round_rect(fz_transform_rect(r, ctm));
        pix = fz_new_pixmap_with_bbox(ctx, fz_device_rgb(ctx), ib, NULL, 0);
        fz_clear_pixmap_with_value(ctx, pix, 255);
        dev = fz_new_draw_device(ctx, fz_identity, pix);
        fz_run_page(ctx, page, dev, ctm, NULL);
        fz_close_device(ctx, dev);

        int w = fz_pixmap_width(ctx, pix), h = fz_pixmap_height(ctx, pix);
        int n = fz_pixmap_components(ctx, pix);
        ptrdiff_t stride = fz_pixmap_stride(ctx, pix);
        unsigned char *src = fz_pixmap_samples(ctx, pix);
        out->w = w;
        out->h = h;
        out->stride = w * 3;
        out->px = malloc((size_t)out->stride * (size_t)h);
        if (!out->px)
            fz_throw(ctx, FZ_ERROR_GENERIC, "out of memory");
        for (int y = 0; y < h; y++) {
            unsigned char *s = src + y * stride;
            unsigned char *o = out->px + (size_t)y * out->stride;
            if (n == 3) {
                memcpy(o, s, (size_t)w * 3);
            } else {
                for (int x = 0; x < w; x++, s += n, o += 3) {
                    o[0] = s[0];
                    o[1] = s[n > 1 ? 1 : 0];
                    o[2] = s[n > 2 ? 2 : 0];
                }
            }
        }
        if (view) {
            view->scale = sc;
            view->src.x0 = ib.x0 / sc;
            view->src.y0 = ib.y0 / sc;
            view->src.x1 = ib.x1 / sc;
            view->src.y1 = ib.y1 / sc;
            view->w = w;
            view->h = h;
        }
        ok = 1;
    }
    fz_always(ctx)
    {
        fz_drop_device(ctx, dev);
        fz_drop_pixmap(ctx, pix);
        fz_drop_page(ctx, page);
    }
    fz_catch(ctx)
    {
        free(out->px);
        out->px = NULL;
        ok = 0;
    }
    return ok;
}

int doc_render(Doc *d, int page, int box_w, int box_h, int fit_width, int crop, float zoom,
               Bitmap *out, DocView *view)
{
    if (!d || page < 0 || page >= d->pages)
        return 0;
    return render_page(d->fz, page, box_w, box_h, fit_width, crop, zoom, out, view);
}

static fz_stext_page *text_page(Doc *d, int page)
{
    if (page < 0 || page >= d->pages)
        return NULL;
    TextSlot *victim = &d->text[0];
    for (int i = 0; i < TEXT_CACHE; i++) {
        TextSlot *s = &d->text[i];
        if (s->st && s->page == page && s->key == d->layout_key) {
            s->stamp = ++d->tick;
            return s->st;
        }
        if (!s->st || s->stamp < victim->stamp)
            victim = s;
    }
    fz_stext_page *st = NULL;
    fz_var(st);
    fz_var(victim);
    fz_stext_options opts = { FZ_STEXT_CLIP, 1.0f };
    fz_try(ctx)
        st = fz_new_stext_page_from_page_number(ctx, d->fz, page, &opts);
    fz_catch(ctx)
        st = NULL;
    if (!st)
        return NULL;
    if (victim->st)
        fz_drop_stext_page(ctx, victim->st);
    victim->st = st;
    victim->page = page;
    victim->key = d->layout_key;
    victim->stamp = ++d->tick;
    return st;
}

static void put_cp(Str *b, int c)
{
    char enc[4];
    str_putn(b, enc, (size_t)utf8_encode(enc, c));
}

char *doc_page_text(Doc *d, int page)
{
    fz_stext_page *st = text_page(d, page);
    if (!st)
        return xstrdup("");
    Str b = { 0 };
    for (fz_stext_block *bl = st->first_block; bl; bl = bl->next) {
        if (bl->type != FZ_STEXT_BLOCK_TEXT)
            continue;
        for (fz_stext_line *ln = bl->u.t.first_line; ln; ln = ln->next) {
            for (fz_stext_char *ch = ln->first_char; ch; ch = ch->next)
                put_cp(&b, ch->c);
            str_putc(&b, '\n');
        }
        str_putc(&b, '\n');
    }
    return str_take(&b);
}

static void to_dquads(const fz_quad *q, DQuad *out, int n)
{
    for (int i = 0; i < n; i++) {
        out[i].ul = (DPoint){ q[i].ul.x, q[i].ul.y };
        out[i].ur = (DPoint){ q[i].ur.x, q[i].ur.y };
        out[i].ll = (DPoint){ q[i].ll.x, q[i].ll.y };
        out[i].lr = (DPoint){ q[i].lr.x, q[i].lr.y };
    }
}

static int merge_lines(DQuad *q, int n)
{
    if (n < 2)
        return n;
    int m = 0;
    for (int i = 1; i < n; i++) {
        DQuad *c = &q[m], *x = &q[i];
        float h = c->ll.y - c->ul.y, hx = x->ll.y - x->ul.y;
        int flat = fabsf(c->ul.y - c->ur.y) < 0.5f && fabsf(x->ul.y - x->ur.y) < 0.5f;
        int same = flat && h > 0 && fabsf(x->ul.y - c->ul.y) < h * 0.35f && fabsf(hx - h) < h * 0.5f;
        float gap = x->ul.x - c->ur.x;
        if (same && gap > -1.0f && gap < h * 3.0f) {
            c->ul.y = c->ur.y = fminf(c->ul.y, x->ul.y);
            c->ll.y = c->lr.y = fmaxf(c->ll.y, x->ll.y);
            c->ur.x = c->lr.x = x->ur.x;
        } else {
            q[++m] = *x;
        }
    }
    return m + 1;
}

int doc_search(Doc *d, int page, const char *needle, DQuad *out, int max)
{
    fz_stext_page *st = text_page(d, page);
    if (!st || str_empty(needle) || max <= 0)
        return 0;
    fz_quad *q = xmalloc((size_t)max * sizeof *q);
    int n = 0;
    fz_var(n);
    fz_try(ctx)
        n = fz_search_stext_page(ctx, st, needle, NULL, q, max);
    fz_catch(ctx)
        n = 0;
    to_dquads(q, out, n);
    free(q);
    return n;
}

static int first_hit(fz_stext_page *st, const char *needle, int after_y, float y0, fz_quad *hit)
{
    enum { CAP = 256 };
    fz_quad q[CAP];
    int marks[CAP];
    int n = 0;
    fz_var(n);
    fz_try(ctx)
        n = fz_search_stext_page(ctx, st, needle, marks, q, CAP);
    fz_catch(ctx)
        n = 0;
    int found = 0;
    for (int i = 0; i < n; i++) {
        if (!marks[i] && i)
            continue;
        int j = i;
        while (j + 1 < n && !marks[j + 1])
            j++;
        if (!after_y || q[j].lr.y >= y0) {
            hit[0] = q[i];
            hit[1] = q[j];
            found = 1;
            break;
        }
    }
    return found;
}

int doc_find_span(Doc *d, int page, const char *head, const char *tail, DPoint *a, DPoint *b)
{
    fz_stext_page *st = text_page(d, page);
    if (!st || str_empty(head))
        return 0;
    fz_quad h[2], t[2];
    if (!first_hit(st, head, 0, 0, h))
        return 0;
    a->x = (h[0].ul.x + h[0].ll.x) / 2 + 0.5f;
    a->y = (h[0].ul.y + h[0].ll.y) / 2;
    if (!str_empty(tail) && first_hit(st, tail, 1, h[0].ul.y, t)) {
        b->x = (t[1].ur.x + t[1].lr.x) / 2 - 0.5f;
        b->y = (t[1].ur.y + t[1].lr.y) / 2;
    } else {
        b->x = st->mediabox.x1;
        b->y = st->mediabox.y1;
    }
    return 1;
}

int doc_select(Doc *d, int page, DPoint a, DPoint b, DQuad *out, int max)
{
    fz_stext_page *st = text_page(d, page);
    if (!st || max <= 0)
        return 0;
    fz_quad *q = xmalloc((size_t)max * sizeof *q);
    int n = 0;
    fz_var(n);
    fz_try(ctx)
        n = fz_highlight_selection(ctx, st, fz_make_point(a.x, a.y), fz_make_point(b.x, b.y), q, max);
    fz_catch(ctx)
        n = 0;
    to_dquads(q, out, n);
    free(q);
    return merge_lines(out, n);
}

char *doc_copy(Doc *d, int page, DPoint a, DPoint b)
{
    fz_stext_page *st = text_page(d, page);
    if (!st)
        return xstrdup("");
    char *s = NULL;
    fz_var(s);
    fz_try(ctx)
        s = fz_copy_selection(ctx, st, fz_make_point(a.x, a.y), fz_make_point(b.x, b.y), 0);
    fz_catch(ctx)
        s = NULL;
    char *r = xstrdup(s ? s : "");
    if (s)
        fz_free(ctx, s);
    return r;
}

int doc_snap_word(Doc *d, int page, DPoint p, DPoint *a, DPoint *b)
{
    fz_stext_page *st = text_page(d, page);
    if (!st)
        return 0;
    fz_point fa = fz_make_point(p.x, p.y), fb = fa;
    int ok = 1;
    fz_var(ok);
    fz_try(ctx)
        fz_snap_selection(ctx, st, &fa, &fb, FZ_SELECT_WORDS);
    fz_catch(ctx)
        ok = 0;
    if (!ok)
        return 0;
    *a = (DPoint){ fa.x, fa.y };
    *b = (DPoint){ fb.x, fb.y };
    return fa.x != fb.x || fa.y != fb.y;
}

int doc_snap_range(Doc *d, int page, DPoint *a, DPoint *b)
{
    fz_stext_page *st = text_page(d, page);
    if (!st)
        return 0;
    fz_point fa = fz_make_point(a->x, a->y), fb = fz_make_point(b->x, b->y);
    int ok = 1;
    fz_var(ok);
    fz_try(ctx)
        fz_snap_selection(ctx, st, &fa, &fb, FZ_SELECT_WORDS);
    fz_catch(ctx)
        ok = 0;
    if (!ok)
        return 0;
    *a = (DPoint){ fa.x, fa.y };
    *b = (DPoint){ fb.x, fb.y };
    return 1;
}

int doc_hit_text(Doc *d, int page, DPoint p)
{
    fz_stext_page *st = text_page(d, page);
    if (!st)
        return 0;
    for (fz_stext_block *bl = st->first_block; bl; bl = bl->next) {
        if (bl->type != FZ_STEXT_BLOCK_TEXT)
            continue;
        if (p.x < bl->bbox.x0 - 2 || p.x > bl->bbox.x1 + 2 || p.y < bl->bbox.y0 - 2 || p.y > bl->bbox.y1 + 2)
            continue;
        for (fz_stext_line *ln = bl->u.t.first_line; ln; ln = ln->next)
            if (p.x >= ln->bbox.x0 - 2 && p.x <= ln->bbox.x1 + 2 && p.y >= ln->bbox.y0 && p.y <= ln->bbox.y1)
                return 1;
    }
    return 0;
}

static int in_quad(fz_quad q, DPoint p)
{
    fz_rect r = fz_rect_from_quad(q);
    return p.x >= r.x0 && p.x <= r.x1 && p.y >= r.y0 && p.y <= r.y1;
}

char *doc_sentence_at(Doc *d, int page, DPoint a, DPoint b)
{
    fz_stext_page *st = text_page(d, page);
    if (!st)
        return xstrdup("");
    DPoint mid = { (a.x + b.x) / 2, (a.y + b.y) / 2 };
    for (fz_stext_block *bl = st->first_block; bl; bl = bl->next) {
        if (bl->type != FZ_STEXT_BLOCK_TEXT)
            continue;
        if (mid.x < bl->bbox.x0 || mid.x > bl->bbox.x1 || mid.y < bl->bbox.y0 || mid.y > bl->bbox.y1)
            continue;
        Str s = { 0 };
        size_t hit = (size_t)-1;
        for (fz_stext_line *ln = bl->u.t.first_line; ln; ln = ln->next) {
            for (fz_stext_char *ch = ln->first_char; ch; ch = ch->next) {
                if (hit == (size_t)-1 && in_quad(ch->quad, mid))
                    hit = s.n;
                put_cp(&s, ch->c);
            }
            if (s.n && s.s[s.n - 1] == '-')
                s.n--;
            else
                str_putc(&s, ' ');
        }
        if (!s.s)
            return xstrdup("");
        s.s[s.n] = 0;
        if (hit == (size_t)-1)
            hit = 0;
        size_t lo = hit, hi = hit;
        while (lo > 0 && !strchr(".!?", s.s[lo - 1]))
            lo--;
        while (hi < s.n && !strchr(".!?", s.s[hi]))
            hi++;
        if (hi < s.n)
            hi++;
        char *r = xstrndup(s.s + lo, hi - lo);
        str_free(&s);
        squash_space(r);
        if (strlen(r) > 400)
            utf8_truncate(r, 400);
        return r;
    }
    return xstrdup("");
}

int doc_links(Doc *d, int page, DocLink **out)
{
    fz_page *pg = NULL;
    fz_link *links = NULL;
    fz_link *l = NULL;
    VEC(DocLink) v = { 0 };
    fz_var(pg);
    fz_var(links);
    fz_var(l);
    fz_try(ctx)
    {
        pg = fz_load_page(ctx, d->fz, page);
        links = fz_load_links(ctx, pg);
        for (l = links; l; l = l->next) {
            if (!l->uri)
                continue;
            DocLink k = { { l->rect.x0, l->rect.y0, l->rect.x1, l->rect.y1 }, xstrdup(l->uri), -1, 0 };
            k.external = fz_is_external_link(ctx, l->uri);
            if (!k.external) {
                fz_try(ctx)
                    k.page = fz_page_number_from_location(ctx, d->fz, fz_resolve_link(ctx, d->fz, l->uri, NULL, NULL));
                fz_catch(ctx)
                    k.page = -1;
            }
            vec_push(&v, k);
        }
    }
    fz_always(ctx)
    {
        fz_drop_link(ctx, links);
        fz_drop_page(ctx, pg);
    }
    fz_catch(ctx)
    {
    }
    *out = v.v;
    return v.n;
}

void doc_links_free(DocLink *links, int n)
{
    for (int i = 0; i < n; i++)
        free(links[i].uri);
    free(links);
}

int doc_peek(const char *path, int box_w, int box_h, Bitmap *cover, DocInfo *info)
{
    DocStatus st;
    Doc *d = doc_open(path, NULL, &st);
    if (cover)
        memset(cover, 0, sizeof *cover);
    if (!d)
        return 0;
    if (info) {
        info->title = xstrdup(d->title);
        info->author = d->author ? xstrdup(d->author) : NULL;
        info->format = xstrdup(d->format);
        info->pages = d->pages;
        info->reflowable = d->reflowable;
    }
    int ok = cover ? render_page(d->fz, 0, box_w, box_h, 0, 0, 1.0f, cover, NULL) : 1;
    doc_close(d);
    return ok;
}

void doc_info_free(DocInfo *info)
{
    free(info->title);
    free(info->author);
    free(info->format);
    memset(info, 0, sizeof *info);
}

void bitmap_free(Bitmap *bm)
{
    free(bm->px);
    bm->px = NULL;
}
