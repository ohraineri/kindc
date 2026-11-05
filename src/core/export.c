#include "export.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

static const char *kind_label(AnnKind k)
{
    return k == ANN_HIGHLIGHT ? _("Your Highlight") : k == ANN_NOTE ? _("Your Note") : _("Your Bookmark");
}

static const char *const COLOR_NAMES[HL_COLORS] = { N_("yellow"), N_("blue"), N_("pink"), N_("orange") };

static char *book_heading(const BookRec *b)
{
    char *title = b->title ? xstrdup(b->title) : path_stem(b->path);
    char *r = b->author ? xasprintf("%s (%s)", title, b->author) : xstrdup(title);
    free(title);
    return r;
}

static void write_clip(FILE *f, const BookRec *b, const Annot *a, const char *heading)
{
    char date[128];
    format_date_long(a->created, date, sizeof date);
    fprintf(f, _("%s\r\n- %s on page %d | Added on %s\r\n\r\n"), heading, kind_label(a->kind), a->page + 1, date);
    if (a->kind == ANN_HIGHLIGHT && a->text)
        fputs(a->text, f);
    else if (a->kind == ANN_NOTE)
        fputs(a->note ? a->note : "", f);
    fputs("\r\n==========\r\n", f);
    if (a->kind == ANN_HIGHLIGHT && a->note && *a->note) {
        fprintf(f, _("%s\r\n- %s on page %d | Added on %s\r\n\r\n%s\r\n==========\r\n"), heading,
                kind_label(ANN_NOTE), a->page + 1, date, a->note);
    }
    (void)b;
}

int export_clippings(char *out_path, size_t n)
{
    snprintf(out_path, n, "%s/My Clippings.txt", dir_data());
    FILE *f = fopen(out_path, "wb");
    if (!f)
        return -1;
    fputs("\xEF\xBB\xBF", f);
    int count = 0;
    for (int i = 0; i < db.books.n; i++) {
        BookRec *b = db.books.v[i];
        if (!b->ann.n)
            continue;
        char *heading = book_heading(b);
        for (int j = 0; j < b->ann.n; j++, count++)
            write_clip(f, b, &b->ann.v[j], heading);
        free(heading);
    }
    fclose(f);
    return count;
}

static char *safe_name(const char *s)
{
    char *r = xstrdup(s);
    for (char *p = r; *p; p++)
        if (*p == '/' || *p == '\\' || *p == ':' || *p == '*' || *p == '?' || *p == '"' || *p == '<' ||
            *p == '>' || *p == '|')
            *p = '-';
    utf8_truncate(r, 120);
    return r;
}

int export_notebook(const BookRec *b, char *out_path, size_t n)
{
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s/notes", dir_data());
    path_mkdirs(dir);
    char *title = b->title ? xstrdup(b->title) : path_stem(b->path);
    char *fname = safe_name(title);
    snprintf(out_path, n, "%s/%s.md", dir, fname);
    free(fname);
    FILE *f = fopen(out_path, "w");
    if (!f) {
        free(title);
        return -1;
    }
    fprintf(f, "# %s\n\n", title);
    if (b->author)
        fprintf(f, "*%s*\n\n", b->author);
    char hs[40], ns[40], bs[40];
    fprintf(f, "%s · %s · %s\n\n---\n\n", trnf(hs, sizeof hs, "%d highlight", "%d highlights", book_count_kind(b, ANN_HIGHLIGHT)),
            trnf(ns, sizeof ns, "%d note", "%d notes", book_count_kind(b, ANN_NOTE)),
            trnf(bs, sizeof bs, "%d bookmark", "%d bookmarks", book_count_kind(b, ANN_BOOKMARK)));
    int count = 0;
    for (int i = 0; i < b->ann.n; i++) {
        const Annot *a = &b->ann.v[i];
        char date[64];
        format_date_short(a->created, date, sizeof date);
        if (a->kind == ANN_HIGHLIGHT) {
            fprintf(f, _("**Highlight (%s)** — page %d · %s\n\n> "), _(COLOR_NAMES[a->color]), a->page + 1, date);
            for (const char *p = a->text ? a->text : ""; *p; p++) {
                fputc(*p, f);
                if (*p == '\n')
                    fputs("> ", f);
            }
            fputs("\n\n", f);
            if (a->note && *a->note)
                fprintf(f, _("**Note:** %s\n\n"), a->note);
        } else if (a->kind == ANN_NOTE) {
            fprintf(f, _("**Note** — page %d · %s\n\n%s\n\n"), a->page + 1, date, a->note ? a->note : "");
        } else {
            fprintf(f, _("**Bookmark** — page %d · %s\n\n"), a->page + 1, date);
        }
        count++;
    }
    fclose(f);
    free(title);
    return count;
}

static void cover_cache_path(const char *path, long size, long mtime, int max_w, int max_h, char *out, size_t n)
{
    uint64_t h = hash_str(path, 0);
    h = hash_bytes(&size, sizeof size, h);
    h = hash_bytes(&mtime, sizeof mtime, h);
    h = hash_bytes(&max_w, sizeof max_w, h);
    h = hash_bytes(&max_h, sizeof max_h, h);
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s/covers", dir_cache());
    path_mkdirs(dir);
    snprintf(out, n, "%s/%016llx.ppm", dir, (unsigned long long)h);
}

int cover_cache_load(const char *path, long size, long mtime, int max_w, int max_h, Bitmap *out)
{
    char file[PATH_MAX];
    cover_cache_path(path, size, mtime, max_w, max_h, file, sizeof file);
    FILE *f = fopen(file, "rb");
    if (!f)
        return 0;
    int w, h, mx;
    int ok = 0;
    if (fscanf(f, "P6 %d %d %d", &w, &h, &mx) == 3 && fgetc(f) != EOF && w > 0 && h > 0 && w <= 4096 &&
        h <= 4096 && mx == 255) {
        out->w = w;
        out->h = h;
        out->stride = w * 3;
        out->px = xmalloc((size_t)out->stride * (size_t)h);
        ok = fread(out->px, 1, (size_t)out->stride * (size_t)h, f) == (size_t)out->stride * (size_t)h;
        if (!ok)
            bitmap_free(out);
    }
    fclose(f);
    return ok;
}

void cover_cache_save(const char *path, long size, long mtime, int max_w, int max_h, const Bitmap *bm)
{
    char file[PATH_MAX], tmp[PATH_MAX + 8];
    cover_cache_path(path, size, mtime, max_w, max_h, file, sizeof file);
    snprintf(tmp, sizeof tmp, "%s.tmp", file);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", bm->w, bm->h);
    int ok = 1;
    for (int y = 0; y < bm->h && ok; y++)
        ok = fwrite(bm->px + (size_t)y * bm->stride, 1, (size_t)bm->w * 3, f) == (size_t)bm->w * 3;
    if (fclose(f) == 0 && ok)
        rename(tmp, file);
    else
        remove(tmp);
}
