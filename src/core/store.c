#include "store.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#define STORE_VERSION 3
#define MAX_FIELDS 24

Store db;

static const Settings DEFAULTS = {
    .theme = 0,
    .fit_width = 0,
    .crop = 0,
    .font_size = 4,
    .font_face = 0,
    .line_spacing = 1,
    .margins = 1,
    .align = 0,
    .columns = 0,
    .brightness = 10,
    .warmth = 0,
    .progress_mode = PROG_PAGE,
    .show_clock = 1,
    .lib_view = LIB_GRID,
    .lib_sort = SORT_RECENT,
    .lib_filter = FILTER_ALL,
    .lib_category = CAT_ALL,
    .goal_minutes = 15,
    .year_goal = 12,
    .remind_on = 0,
    .remind_hour = 20,
    .remind_minute = 0,
    .remind_streak = 1,
    .remind_weekly = 1,
    .side_library = 1,
    .side_collections = 1,
    .cps = 0,
    .spp = 0,
};

typedef struct {
    const char *name;
    int *value;
    int lo, hi;
} IntSetting;

static IntSetting *int_settings(int *n)
{
    static IntSetting t[] = {
        { "theme", &db.set.theme, 0, 3 },
        { "fit_width", &db.set.fit_width, 0, 1 },
        { "crop", &db.set.crop, 0, 1 },
        { "font_size", &db.set.font_size, 0, 11 },
        { "font_face", &db.set.font_face, 0, 3 },
        { "line_spacing", &db.set.line_spacing, 0, 2 },
        { "margins", &db.set.margins, 0, 2 },
        { "align", &db.set.align, 0, 2 },
        { "columns", &db.set.columns, 0, 2 },
        { "brightness", &db.set.brightness, 1, 10 },
        { "warmth", &db.set.warmth, 0, 10 },
        { "progress_mode", &db.set.progress_mode, 0, PROG_MODES - 1 },
        { "show_clock", &db.set.show_clock, 0, 1 },
        { "lib_view", &db.set.lib_view, 0, 1 },
        { "lib_sort", &db.set.lib_sort, 0, SORT_MODES - 1 },
        { "lib_filter", &db.set.lib_filter, 0, FILTER_FINISHED },
        { "lib_category", &db.set.lib_category, 0, CAT_MODES - 1 },
        { "goal_minutes", &db.set.goal_minutes, 0, 240 },
        { "year_goal", &db.set.year_goal, 0, 365 },
        { "remind_on", &db.set.remind_on, 0, 1 },
        { "remind_hour", &db.set.remind_hour, 0, 23 },
        { "remind_minute", &db.set.remind_minute, 0, 59 },
        { "remind_streak", &db.set.remind_streak, 0, 1 },
        { "remind_weekly", &db.set.remind_weekly, 0, 1 },
        { "side_library", &db.set.side_library, 0, 1 },
        { "side_collections", &db.set.side_collections, 0, 1 },
    };
    *n = COUNTOF(t);
    return t;
}

const char *store_file(void)
{
    static char path[PATH_MAX];
    if (!path[0])
        snprintf(path, sizeof path, "%s/library.db", dir_data());
    return path;
}

static void put(FILE *f, const char *s)
{
    for (; s && *s; s++) {
        switch (*s) {
        case '\\': fputs("\\\\", f); break;
        case '\t': fputs("\\t", f); break;
        case '\n': fputs("\\n", f); break;
        case '\r': fputs("\\r", f); break;
        default: fputc(*s, f);
        }
    }
}

static void put_field(FILE *f, const char *s)
{
    fputc('\t', f);
    put(f, s);
}

static void unescape(char *s)
{
    char *w = s;
    for (char *r = s; *r; r++) {
        if (*r == '\\' && r[1]) {
            r++;
            *w++ = *r == 't' ? '\t' : *r == 'n' ? '\n' : *r == 'r' ? '\r' : *r;
        } else {
            *w++ = *r;
        }
    }
    *w = 0;
}

static int split(char *line, char **f, int max)
{
    int n = 0;
    char *p = line;
    while (n < max) {
        f[n++] = p;
        char *t = strchr(p, '\t');
        if (!t)
            break;
        *t = 0;
        p = t + 1;
    }
    for (int i = 0; i < n; i++)
        unescape(f[i]);
    return n;
}

static long fl(char **f, int n, int i) { return i < n ? atol(f[i]) : 0; }
static double fd(char **f, int n, int i) { return i < n ? atof(f[i]) : 0; }
static char *fs(char **f, int n, int i) { return i < n && f[i][0] ? xstrdup(f[i]) : NULL; }

static BookRec *book_new(const char *path)
{
    BookRec *b = xcalloc(1, sizeof *b);
    b->path = xstrdup(path);
    b->added = now_unix();
    vec_push(&db.books, b);
    return b;
}

static void book_free(BookRec *b)
{
    for (int i = 0; i < b->ann.n; i++) {
        free(b->ann.v[i].text);
        free(b->ann.v[i].note);
    }
    vec_free(&b->ann);
    free(b->path);
    free(b->title);
    free(b->author);
    free(b->format);
    free(b);
}

static void coll_free(Collection *c)
{
    for (int i = 0; i < c->members.n; i++)
        free(c->members.v[i]);
    vec_free(&c->members);
    free(c->name);
    free(c);
}

static void load_legacy(void)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/state", dir_data());
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    char line[PATH_MAX + 8192];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        int page, total, n = 0, ival;
        long last;
        double dval;
        char bms[4096];
        if (sscanf(line, "theme %d", &ival) == 1) {
            db.set.theme = CLAMP(ival, 0, 3);
        } else if (sscanf(line, "fit %d", &ival) == 1) {
            db.set.fit_width = !!ival;
        } else if (sscanf(line, "crop %d", &ival) == 1) {
            db.set.crop = !!ival;
        } else if (sscanf(line, "spp %lf", &dval) == 1) {
            db.set.spp = dval;
        } else if (sscanf(line, "book %d %d %ld %4095s %n", &page, &total, &last, bms, &n) == 4 && n > 0) {
            BookRec *b = store_book(line + n, 1);
            b->page = page;
            b->mark = -1;
            b->pages = total;
            b->opened = last;
            b->progress = total > 0 ? (float)(page + 1) / (float)total : 0;
            if (strcmp(bms, "-") != 0) {
                char *save = NULL;
                for (char *t = strtok_r(bms, ",", &save); t; t = strtok_r(NULL, ",", &save)) {
                    Annot a = { .kind = ANN_BOOKMARK, .created = last, .page = atoi(t), .mark = atoi(t) };
                    book_add_annot(b, &a);
                }
            }
        }
    }
    fclose(f);
    db.dirty = 1;
}

void store_load(void)
{
    db.set = DEFAULTS;
    FILE *f = fopen(store_file(), "r");
    if (!f) {
        load_legacy();
        return;
    }
    BookRec *book = NULL;
    Collection *coll = NULL;
    Str line = { 0 };
    char chunk[4096];
    int nset;
    IntSetting *ints = int_settings(&nset);
    for (;;) {
        str_clear(&line);
        int got = 0;
        while (fgets(chunk, sizeof chunk, f)) {
            got = 1;
            str_puts(&line, chunk);
            if (line.n && line.s[line.n - 1] == '\n')
                break;
        }
        if (!got)
            break;
        if (line.n && line.s[line.n - 1] == '\n')
            line.s[--line.n] = 0;
        char *fv[MAX_FIELDS];
        int n = split(line.s, fv, MAX_FIELDS);
        const char *t = fv[0];
        if (!strcmp(t, "set") && n >= 3) {
            if (!strcmp(fv[1], "cps"))
                db.set.cps = atof(fv[2]);
            else if (!strcmp(fv[1], "spp"))
                db.set.spp = atof(fv[2]);
            else if (!strcmp(fv[1], "language"))
                snprintf(db.set.language, sizeof db.set.language, "%s", fv[2]);
            for (int i = 0; i < nset; i++)
                if (!strcmp(fv[1], ints[i].name))
                    *ints[i].value = CLAMP(atoi(fv[2]), ints[i].lo, ints[i].hi);
        } else if (!strcmp(t, "book") && n >= 2 && fv[1][0]) {
            book = store_book(fv[1], 1);
            book->title = fs(fv, n, 2);
            book->author = fs(fv, n, 3);
            book->format = fs(fv, n, 4);
            book->mark = fl(fv, n, 5);
            book->page = (int)fl(fv, n, 6);
            book->pages = (int)fl(fv, n, 7);
            book->progress = (float)fd(fv, n, 8);
            book->opened = fl(fv, n, 9);
            book->added = fl(fv, n, 10);
            book->finished = (int)fl(fv, n, 11);
            book->finished_at = fl(fv, n, 12);
            book->rating = (int)fl(fv, n, 13);
            book->hidden = (int)fl(fv, n, 14);
            book->seconds = fl(fv, n, 15);
            book->size = fl(fv, n, 16);
            book->mtime = fl(fv, n, 17);
            book->imported = (int)fl(fv, n, 18);
        } else if (!strcmp(t, "ann") && book && n >= 12) {
            Annot a = { 0 };
            a.kind = (AnnKind)CLAMP(fl(fv, n, 1), 0, 2);
            a.color = (int)CLAMP(fl(fv, n, 2), 0, HL_COLORS - 1);
            a.created = fl(fv, n, 3);
            a.mark = fl(fv, n, 4);
            a.page = (int)fl(fv, n, 5);
            a.layout = (unsigned)strtoul(fv[6], NULL, 10);
            a.a.x = (float)fd(fv, n, 7);
            a.a.y = (float)fd(fv, n, 8);
            a.b.x = (float)fd(fv, n, 9);
            a.b.y = (float)fd(fv, n, 10);
            a.text = fs(fv, n, 11);
            a.note = fs(fv, n, 12);
            vec_push(&book->ann, a);
        } else if (!strcmp(t, "coll") && n >= 2) {
            coll = store_collection(fv[1], 1);
            coll->created = fl(fv, n, 2);
        } else if (!strcmp(t, "item") && coll && n >= 2) {
            if (!collection_has(coll, fv[1]))
                vec_push(&coll->members, xstrdup(fv[1]));
        } else if (!strcmp(t, "vocab") && n >= 2) {
            VocabEntry v = { xstrdup(fv[1]), fs(fv, n, 2), fs(fv, n, 3), fl(fv, n, 4), (int)fl(fv, n, 5),
                             (int)fl(fv, n, 6) };
            vec_push(&db.vocab, v);
        } else if (!strcmp(t, "badge") && n >= 3 && fv[1][0]) {
            if (!store_badge(fv[1])) {
                Badge b = { xstrdup(fv[1]), fl(fv, n, 2) };
                vec_push(&db.badges, b);
            }
        } else if (!strcmp(t, "plugin") && n >= 3 && fv[1][0]) {
            store_set_plugin_enabled(fv[1], atoi(fv[2]));
        } else if (!strcmp(t, "pcfg") && n >= 4 && fv[1][0] && fv[2][0]) {
            store_plugin_set(fv[1], fv[2], fv[3]);
        } else if (!strcmp(t, "day") && n >= 4) {
            DayStat *d = store_day((int)fl(fv, n, 1), 1);
            d->seconds = fl(fv, n, 2);
            d->pages = (int)fl(fv, n, 3);
        }
    }
    str_free(&line);
    fclose(f);
    for (int i = 0; i < db.books.n; i++)
        book_sort_annots(db.books.v[i]);
}

void store_save(void)
{
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", store_file());
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    fprintf(f, "kindc\t%d\n", STORE_VERSION);
    int nset;
    IntSetting *ints = int_settings(&nset);
    for (int i = 0; i < nset; i++)
        fprintf(f, "set\t%s\t%d\n", ints[i].name, *ints[i].value);
    fprintf(f, "set\tcps\t%.4f\nset\tspp\t%.4f\n", db.set.cps, db.set.spp);
    if (db.set.language[0])
        fputs("set", f), put_field(f, "language"), put_field(f, db.set.language), fputc('\n', f);

    for (int i = 0; i < db.books.n; i++) {
        BookRec *b = db.books.v[i];
        fputs("book", f);
        put_field(f, b->path);
        put_field(f, b->title);
        put_field(f, b->author);
        put_field(f, b->format);
        fprintf(f, "\t%ld\t%d\t%d\t%.6f\t%ld\t%ld\t%d\t%ld\t%d\t%d\t%ld\t%ld\t%ld\t%d\n", b->mark, b->page,
                b->pages, b->progress, b->opened, b->added, b->finished, b->finished_at, b->rating,
                b->hidden, b->seconds, b->size, b->mtime, b->imported);
        for (int j = 0; j < b->ann.n; j++) {
            Annot *a = &b->ann.v[j];
            fprintf(f, "ann\t%d\t%d\t%ld\t%ld\t%d\t%u\t%.3f\t%.3f\t%.3f\t%.3f", a->kind, a->color, a->created,
                    a->mark, a->page, a->layout, a->a.x, a->a.y, a->b.x, a->b.y);
            put_field(f, a->text);
            put_field(f, a->note);
            fputc('\n', f);
        }
    }
    for (int i = 0; i < db.colls.n; i++) {
        Collection *c = db.colls.v[i];
        fputs("coll", f);
        put_field(f, c->name);
        fprintf(f, "\t%ld\n", c->created);
        for (int j = 0; j < c->members.n; j++) {
            fputs("item", f);
            put_field(f, c->members.v[j]);
            fputc('\n', f);
        }
    }
    for (int i = 0; i < db.vocab.n; i++) {
        VocabEntry *v = &db.vocab.v[i];
        fputs("vocab", f);
        put_field(f, v->word);
        put_field(f, v->context);
        put_field(f, v->book);
        fprintf(f, "\t%ld\t%d\t%d\n", v->when, v->mastered, v->lookups);
    }
    for (int i = 0; i < db.days.n; i++)
        fprintf(f, "day\t%d\t%ld\t%d\n", db.days.v[i].day, db.days.v[i].seconds, db.days.v[i].pages);
    for (int i = 0; i < db.badges.n; i++) {
        fputs("badge", f);
        put_field(f, db.badges.v[i].id);
        fprintf(f, "\t%ld\n", db.badges.v[i].when);
    }
    for (int i = 0; i < db.plugins.n; i++) {
        fputs("plugin", f);
        put_field(f, db.plugins.v[i].id);
        fprintf(f, "\t%d\n", db.plugins.v[i].enabled);
    }
    for (int i = 0; i < db.plugin_kv.n; i++) {
        PluginKV *kv = &db.plugin_kv.v[i];
        fputs("pcfg", f);
        put_field(f, kv->id);
        put_field(f, kv->key);
        put_field(f, kv->value);
        fputc('\n', f);
    }
    if (fclose(f) == 0)
        rename(tmp, store_file());
    db.dirty = 0;
}

void store_touch(void)
{
    if (!db.dirty)
        db.dirty_at = now_ms();
    db.dirty = 1;
}

int store_autosave(void)
{
    if (db.dirty && now_ms() - db.dirty_at > 1500) {
        store_save();
        return 1;
    }
    return 0;
}

void store_free(void)
{
    for (int i = 0; i < db.books.n; i++)
        book_free(db.books.v[i]);
    vec_free(&db.books);
    for (int i = 0; i < db.colls.n; i++)
        coll_free(db.colls.v[i]);
    vec_free(&db.colls);
    for (int i = 0; i < db.vocab.n; i++) {
        free(db.vocab.v[i].word);
        free(db.vocab.v[i].context);
        free(db.vocab.v[i].book);
    }
    vec_free(&db.vocab);
    vec_free(&db.days);
    for (int i = 0; i < db.plugins.n; i++)
        free(db.plugins.v[i].id);
    vec_free(&db.plugins);
    for (int i = 0; i < db.badges.n; i++)
        free(db.badges.v[i].id);
    vec_free(&db.badges);
    for (int i = 0; i < db.plugin_kv.n; i++) {
        free(db.plugin_kv.v[i].id);
        free(db.plugin_kv.v[i].key);
        free(db.plugin_kv.v[i].value);
    }
    vec_free(&db.plugin_kv);
}

long store_badge(const char *id)
{
    for (int i = 0; i < db.badges.n; i++)
        if (!strcmp(db.badges.v[i].id, id))
            return db.badges.v[i].when ? db.badges.v[i].when : 1;
    return 0;
}

int store_award_badge(const char *id)
{
    if (store_badge(id))
        return 0;
    Badge b = { xstrdup(id), now_unix() };
    vec_push(&db.badges, b);
    store_touch();
    return 1;
}

int store_plugin_enabled(const char *id)
{
    for (int i = 0; i < db.plugins.n; i++)
        if (!strcmp(db.plugins.v[i].id, id))
            return db.plugins.v[i].enabled;
    return -1;
}

void store_set_plugin_enabled(const char *id, int enabled)
{
    store_touch();
    for (int i = 0; i < db.plugins.n; i++)
        if (!strcmp(db.plugins.v[i].id, id)) {
            db.plugins.v[i].enabled = !!enabled;
            return;
        }
    PluginPref p = { xstrdup(id), !!enabled };
    vec_push(&db.plugins, p);
}

static int plugin_kv_find(const char *id, const char *key)
{
    for (int i = 0; i < db.plugin_kv.n; i++)
        if (!strcmp(db.plugin_kv.v[i].id, id) && !strcmp(db.plugin_kv.v[i].key, key))
            return i;
    return -1;
}

const char *store_plugin_get(const char *id, const char *key)
{
    int i = plugin_kv_find(id, key);
    return i < 0 ? NULL : db.plugin_kv.v[i].value;
}

void store_plugin_set(const char *id, const char *key, const char *value)
{
    store_touch();
    int i = plugin_kv_find(id, key);
    if (!value) {
        if (i >= 0) {
            free(db.plugin_kv.v[i].id);
            free(db.plugin_kv.v[i].key);
            free(db.plugin_kv.v[i].value);
            vec_remove(&db.plugin_kv, i);
        }
        return;
    }
    if (i >= 0) {
        str_set(&db.plugin_kv.v[i].value, value);
        return;
    }
    PluginKV kv = { xstrdup(id), xstrdup(key), xstrdup(value) };
    vec_push(&db.plugin_kv, kv);
}

void store_plugin_forget(const char *id)
{
    store_touch();
    for (int i = db.plugin_kv.n - 1; i >= 0; i--)
        if (!strcmp(db.plugin_kv.v[i].id, id))
            store_plugin_set(id, db.plugin_kv.v[i].key, NULL);
    for (int i = 0; i < db.plugins.n; i++)
        if (!strcmp(db.plugins.v[i].id, id)) {
            free(db.plugins.v[i].id);
            vec_remove(&db.plugins, i);
            return;
        }
}

BookRec *store_book(const char *path, int create)
{
    for (int i = 0; i < db.books.n; i++)
        if (!strcmp(db.books.v[i]->path, path))
            return db.books.v[i];
    if (!create)
        return NULL;
    store_touch();
    return book_new(path);
}

int store_book_index(const BookRec *b)
{
    for (int i = 0; i < db.books.n; i++)
        if (db.books.v[i] == b)
            return i;
    return -1;
}

static int ann_cmp(const void *x, const void *y)
{
    const Annot *a = x, *b = y;
    if (a->page != b->page)
        return a->page < b->page ? -1 : 1;
    if (a->a.y != b->a.y)
        return a->a.y < b->a.y ? -1 : 1;
    if (a->a.x != b->a.x)
        return a->a.x < b->a.x ? -1 : 1;
    return (a->created > b->created) - (a->created < b->created);
}

void book_sort_annots(BookRec *b)
{
    if (b->ann.n > 1)
        qsort(b->ann.v, (size_t)b->ann.n, sizeof *b->ann.v, ann_cmp);
}

Annot *book_add_annot(BookRec *b, const Annot *a)
{
    Annot c = *a;
    c.text = a->text ? xstrdup(a->text) : NULL;
    c.note = a->note ? xstrdup(a->note) : NULL;
    if (!c.created)
        c.created = now_unix();
    vec_push(&b->ann, c);
    book_sort_annots(b);
    store_touch();
    for (int i = 0; i < b->ann.n; i++)
        if (b->ann.v[i].created == c.created && b->ann.v[i].kind == c.kind && b->ann.v[i].page == c.page &&
            b->ann.v[i].a.x == c.a.x && b->ann.v[i].a.y == c.a.y)
            return &b->ann.v[i];
    return NULL;
}

void book_remove_annot(BookRec *b, int i)
{
    if (i < 0 || i >= b->ann.n)
        return;
    free(b->ann.v[i].text);
    free(b->ann.v[i].note);
    vec_remove(&b->ann, i);
    store_touch();
}

int book_bookmark_at(const BookRec *b, int page, long mark)
{
    (void)mark;
    for (int i = 0; i < b->ann.n; i++)
        if (b->ann.v[i].kind == ANN_BOOKMARK && b->ann.v[i].page == page)
            return i;
    return -1;
}

int book_count_kind(const BookRec *b, AnnKind kind)
{
    int n = 0;
    for (int i = 0; i < b->ann.n; i++)
        n += b->ann.v[i].kind == kind;
    return n;
}

void book_reset_progress(BookRec *b)
{
    b->page = 0;
    b->mark = 0;
    b->progress = 0;
    b->finished = 0;
    b->finished_at = 0;
    store_touch();
}

Collection *store_collection(const char *name, int create)
{
    for (int i = 0; i < db.colls.n; i++)
        if (!strcmp(db.colls.v[i]->name, name))
            return db.colls.v[i];
    if (!create)
        return NULL;
    Collection *c = xcalloc(1, sizeof *c);
    c->name = xstrdup(name);
    c->created = now_unix();
    vec_push(&db.colls, c);
    store_touch();
    return c;
}

void store_remove_collection(Collection *c)
{
    for (int i = 0; i < db.colls.n; i++) {
        if (db.colls.v[i] == c) {
            vec_remove(&db.colls, i);
            coll_free(c);
            store_touch();
            return;
        }
    }
}

int collection_has(const Collection *c, const char *path)
{
    for (int i = 0; i < c->members.n; i++)
        if (!strcmp(c->members.v[i], path))
            return 1;
    return 0;
}

int collection_toggle(Collection *c, const char *path)
{
    store_touch();
    for (int i = 0; i < c->members.n; i++) {
        if (!strcmp(c->members.v[i], path)) {
            free(c->members.v[i]);
            vec_remove(&c->members, i);
            return 0;
        }
    }
    vec_push(&c->members, xstrdup(path));
    return 1;
}

int collection_count_present(const Collection *c)
{
    int n = 0;
    for (int i = 0; i < c->members.n; i++) {
        BookRec *b = store_book(c->members.v[i], 0);
        if (!b || !b->hidden)
            n++;
    }
    return n;
}

VocabEntry *store_add_vocab(const char *word, const char *context, const char *book)
{
    char *folded = fold_text(word, NULL);
    for (int i = 0; i < db.vocab.n; i++) {
        char *f2 = fold_text(db.vocab.v[i].word, NULL);
        int same = !strcmp(f2, folded);
        free(f2);
        if (same) {
            VocabEntry *v = &db.vocab.v[i];
            v->lookups++;
            v->when = now_unix();
            if (context && *context)
                str_set(&v->context, context);
            if (book)
                str_set(&v->book, book);
            free(folded);
            store_touch();
            return v;
        }
    }
    free(folded);
    VocabEntry v = { xstrdup(word), context ? xstrdup(context) : NULL, book ? xstrdup(book) : NULL, now_unix(), 0, 1 };
    vec_push(&db.vocab, v);
    store_touch();
    return &db.vocab.v[db.vocab.n - 1];
}

void store_remove_vocab(int i)
{
    if (i < 0 || i >= db.vocab.n)
        return;
    free(db.vocab.v[i].word);
    free(db.vocab.v[i].context);
    free(db.vocab.v[i].book);
    vec_remove(&db.vocab, i);
    store_touch();
}

DayStat *store_day(int day, int create)
{
    for (int i = db.days.n - 1; i >= 0; i--)
        if (db.days.v[i].day == day)
            return &db.days.v[i];
    if (!create)
        return NULL;
    DayStat d = { day, 0, 0 };
    int at = db.days.n;
    while (at > 0 && db.days.v[at - 1].day > day)
        at--;
    vec_reserve(&db.days, db.days.n + 1);
    memmove(&db.days.v[at + 1], &db.days.v[at], (size_t)(db.days.n - at) * sizeof *db.days.v);
    db.days.v[at] = d;
    db.days.n++;
    return &db.days.v[at];
}

void store_log_reading(long seconds, int pages)
{
    if (seconds <= 0 && pages <= 0)
        return;
    DayStat *d = store_day(day_index(now_unix()), 1);
    d->seconds += seconds;
    d->pages += pages;
    store_touch();
}
