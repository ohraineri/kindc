#include "views.h"

#include "core/dict.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>


typedef struct {
    long today_secs;
    long week_secs;
    long month_secs;
    long total_secs;
    int week_pages;
    int streak;
    int best_streak;
    int finished_year;
    int finished_total;
    long days[7];
} Stats;

static int active_day(int day)
{
    DayStat *d = store_day(day, 0);
    return d && d->seconds >= 60;
}

static Stats compute_stats(void)
{
    Stats st;
    memset(&st, 0, sizeof st);
    long now = now_unix();
    int today = day_index(now);
    for (int i = 0; i < db.days.n; i++) {
        DayStat *d = &db.days.v[i];
        st.total_secs += d->seconds;
        if (d->day == today)
            st.today_secs = d->seconds;
        if (d->day > today - 7) {
            st.week_secs += d->seconds;
            st.week_pages += d->pages;
        }
        if (d->day > today - 30)
            st.month_secs += d->seconds;
        if (d->day > today - 7 && d->day <= today)
            st.days[6 - (today - d->day)] = d->seconds;
    }
    int start = active_day(today) ? today : today - 1;
    for (int d = start; active_day(d); d--)
        st.streak++;
    int run = 0;
    for (int i = 0; i < db.days.n; i++) {
        DayStat *d = &db.days.v[i];
        if (d->seconds < 60) {
            run = 0;
            continue;
        }
        run = (i > 0 && db.days.v[i - 1].day == d->day - 1 && db.days.v[i - 1].seconds >= 60) ? run + 1 : 1;
        st.best_streak = MAX(st.best_streak, run);
    }
    time_t tt = (time_t)now;
    struct tm tm;
    localtime_r(&tt, &tm);
    int year = tm.tm_year;
    for (int i = 0; i < db.books.n; i++) {
        BookRec *b = db.books.v[i];
        if (!b->finished)
            continue;
        st.finished_total++;
        time_t ft = (time_t)b->finished_at;
        struct tm fm;
        localtime_r(&ft, &fm);
        if (b->finished_at && fm.tm_year == year)
            st.finished_year++;
    }
    return st;
}

typedef struct {
    Sheet base;
} InsightsSheet;

static void insights_layout(Sheet *s)
{
    s->r = panel_rect(660, panel_header_h() + S(500));
}

static void short_duration(long secs, char *out, size_t n)
{
    long m = secs / 60;
    if (m < 60)
        snprintf(out, n, _("%ld min"), m);
    else
        snprintf(out, n, _("%ldh%02ld"), m / 60, m % 60);
}

static void stat_tile(int x, int y, int w, const char *value, const char *label)
{
    const Theme *t = theme();
    gfx_round(x, y, w, S(86), S(8), t->bar);
    gfx_text(app.f_title, value, x + w / 2, y + S(12), t->text, ALIGN_CENTER, w - S(12));
    gfx_text(app.f_small, label, x + w / 2, y + S(56), t->dim, ALIGN_CENTER, w - S(12));
}

static void insights_draw(Sheet *s)
{
    const Theme *t = theme();
    insights_layout(s);
    Stats st = compute_stats();
    SDL_Rect c = panel_draw(s, _("Reading insights"), _("Your reading time is measured while you read"));
    int pad = S(22), gap = S(12);
    int tw = (c.w - 2 * pad - 2 * gap) / 3;
    char v[64], tm[48];
    int y = c.y + S(18);
    snprintf(v, sizeof v, "%d", st.streak);
    stat_tile(c.x + pad, y, tw, v, trn("day in a row", "days in a row", st.streak));
    snprintf(v, sizeof v, "%d", st.best_streak);
    stat_tile(c.x + pad + tw + gap, y, tw, v, _("best streak"));
    snprintf(v, sizeof v, "%d", st.finished_year);
    stat_tile(c.x + pad + 2 * (tw + gap), y, tw, v, _("finished this year"));
    y += S(102);
    short_duration(st.today_secs, tm, sizeof tm);
    stat_tile(c.x + pad, y, tw, tm, _("today"));
    short_duration(st.week_secs, tm, sizeof tm);
    stat_tile(c.x + pad + tw + gap, y, tw, tm, _("last 7 days"));
    snprintf(v, sizeof v, "%d", st.week_pages);
    stat_tile(c.x + pad + 2 * (tw + gap), y, tw, v, _("pages this week"));
    y += S(110);

    gfx_text(app.f_bold, _("Minutes per day"), c.x + pad, y, t->text, ALIGN_LEFT, 0);
    y += gfx_font_h(app.f_bold) + S(10);
    int ch = S(130), cw = c.w - 2 * pad;
    long maxv = 60 * 10;
    for (int i = 0; i < 7; i++)
        maxv = MAX(maxv, st.days[i]);
    int bw = cw / 7;
    int today = day_index(now_unix());
    for (int i = 0; i < 7; i++) {
        int bx = c.x + pad + i * bw + bw / 4, w = bw / 2;
        int h = (int)((double)st.days[i] / maxv * (ch - S(24)));
        int by = y + ch - S(20) - h;
        gfx_fill(c.x + pad + i * bw + S(4), y + ch - S(20), bw - S(8), 1, t->line);
        if (h > 0)
            gfx_round(bx, by, w, h, S(3), i == 6 ? t->accent : t->dim);
        char mins[16];
        snprintf(mins, sizeof mins, "%ld", st.days[i] / 60);
        if (st.days[i] > 0)
            gfx_text(app.f_small, mins, bx + w / 2, by - gfx_font_h(app.f_small) - S(2), t->text, ALIGN_CENTER, 0);
        time_t dt = (time_t)day_start(today - (6 - i)) + 43200;
        struct tm tmv;
        localtime_r(&dt, &tmv);
        gfx_text(app.f_small, i == 6 ? _("today") : weekday_abbr(tmv.tm_wday), bx + w / 2, y + ch - S(16),
                 i == 6 ? t->accent : t->dim, ALIGN_CENTER, 0);
    }
    y += ch + S(12);
    char line[256], tot[48], month[48];
    format_duration((double)st.total_secs, tot, sizeof tot);
    format_duration((double)st.month_secs, month, sizeof month);
    char books[64];
    trnf(books, sizeof books, "%d book finished", "%d books finished", st.finished_total);
    snprintf(line, sizeof line, _("Total: %s · last 30 days: %s · %s"), tot, month, books);
    gfx_text(app.f_small, line, c.x + c.w / 2, y, t->dim, ALIGN_CENTER, c.w - 2 * pad);
}

static int insights_event(Sheet *s, const SDL_Event *e)
{
    int x, y;
    if (e->type == SDL_MOUSEBUTTONUP) {
        gfx_mouse(e, &x, &y);
        if (panel_close_hit(s, x, y))
            sheet_close(s);
        return 1;
    }
    if (e->type == SDL_KEYDOWN && (e->key.keysym.sym == SDLK_RETURN || e->key.keysym.sym == SDLK_i)) {
        sheet_close(s);
        return 1;
    }
    return e->type != SDL_KEYDOWN || e->key.keysym.sym != SDLK_ESCAPE;
}

static const SheetClass INSIGHTS_CLASS = { insights_layout, insights_draw, insights_event, NULL, NULL };

void insights_open(void)
{
    InsightsSheet *s = xcalloc(1, sizeof *s);
    s->base.cls = &INSIGHTS_CLASS;
    s->base.flags = SHEET_DIM | SHEET_DISMISS_OUTSIDE;
    sheet_push(&s->base);
}

static struct {
    int filter;
    VEC(int) map;
} vocab;

static const char *const VOCAB_FILTERS[3] = { N_("Learning"), N_("Mastered"), N_("All words") };

static void vocab_rebuild(void)
{
    vocab.map.n = 0;
    for (int i = db.vocab.n - 1; i >= 0; i--) {
        int m = db.vocab.v[i].mastered;
        if (vocab.filter == 2 || (vocab.filter == 0 && !m) || (vocab.filter == 1 && m))
            vec_push(&vocab.map, i);
    }
}

static int vocab_count(ListSheet *l)
{
    vocab_rebuild();
    int learning = 0;
    for (int i = 0; i < db.vocab.n; i++)
        learning += !db.vocab.v[i].mastered;
    char words[48];
    snprintf(l->subtitle, sizeof l->subtitle, _("%s · %d learning · %d mastered · showing: %s"),
             trnf(words, sizeof words, "%d word", "%d words", db.vocab.n), learning, db.vocab.n - learning,
             _(VOCAB_FILTERS[vocab.filter]));
    return vocab.map.n;
}

static void vocab_row(ListSheet *l, int i, ListRow *out)
{
    (void)l;
    VocabEntry *v = &db.vocab.v[vocab.map.v[i]];
    snprintf(out->title, sizeof out->title, "%s", v->word);
    char date[48];
    format_date_short(v->when, date, sizeof date);
    snprintf(out->right, sizeof out->right, "%s%s", v->mastered ? _("✓ mastered · ") : "", date);
    out->accent = v->mastered;
    if (v->context && *v->context)
        snprintf(out->sub, sizeof out->sub, trn("“%s” \n%s · looked up %d time", "“%s” \n%s · looked up %d times", v->lookups),
                 v->context, v->book ? v->book : "", v->lookups);
    else
        snprintf(out->sub, sizeof out->sub, trn("%s · looked up %d time", "%s · looked up %d times", v->lookups),
                 v->book ? v->book : "", v->lookups);
    char *f = fold_text(v->word, NULL);
    char *c = v->context ? fold_text(v->context, NULL) : NULL;
    if (c) {
        char *hit = strstr(c, f);
        if (hit) {
            int *map = NULL;
            char *again = fold_text(v->context, &map);
            int start = map[hit - c], end = map[hit - c + (ptrdiff_t)strlen(f)];
            out->mark_start = start + 3;
            out->mark_len = end - start;
            free(again);
            free(map);
        }
    }
    free(f);
    free(c);
}

static void vocab_activate(ListSheet *l, int i)
{
    (void)l;
    VocabEntry *v = &db.vocab.v[vocab.map.v[i]];
    DictEntry e;
    if (dict_lookup(v->word, &e)) {
        text_open(e.headword, e.dictionary, e.definition);
        dict_entry_free(&e);
    } else {
        gfx_toast(_("Definition unavailable"));
    }
}

static int vocab_key(ListSheet *l, int i, SDL_Keycode k, Uint16 mod)
{
    (void)mod;
    if (k == SDLK_f || k == SDLK_TAB) {
        vocab.filter = (vocab.filter + 1) % 3;
        l->sel = l->top = 0;
        app.dirty = 1;
        return 1;
    }
    if (i < 0 || i >= vocab.map.n)
        return 0;
    VocabEntry *v = &db.vocab.v[vocab.map.v[i]];
    if (k == SDLK_m || k == SDLK_SPACE) {
        v->mastered = !v->mastered;
        store_touch();
        gfx_toast(v->mastered ? _("“%s” marked as mastered") : _("“%s” back to learning"), v->word);
        list_clamp(l);
        app.dirty = 1;
        return 1;
    }
    if (k == SDLK_DELETE || k == SDLK_x) {
        store_remove_vocab(vocab.map.v[i]);
        list_clamp(l);
        app.dirty = 1;
        return 1;
    }
    return 0;
}

static const ListOps VOCAB_OPS = { vocab_count, vocab_row, vocab_activate, vocab_key, NULL, NULL, NULL };

void vocab_open(void)
{
    vocab.filter = 0;
    ListSheet *l = list_open(_("Vocabulary Builder"), &VOCAB_OPS, NULL, 3);
    snprintf(l->footer, sizeof l->footer, "%s", _("Enter definition · M mastered · Del delete · F filter"));
    snprintf(l->empty, sizeof l->empty, "%s",
             _("Words you look up in the dictionary while reading show up here, with the sentence they were in."));
}

static void add_line(Str *b, const char *label, const char *value)
{
    if (value && *value)
        str_printf(b, "%s: %s\n", label, value);
}

void book_info_open(const BookRec *b)
{
    if (!b)
        return;
    Str s = { 0 };
    char tmp[128];
    add_line(&s, _("Title"), b->title);
    add_line(&s, _("Author"), b->author);
    add_line(&s, _("Format"), b->format);
    if (b->pages > 0) {
        snprintf(tmp, sizeof tmp, "%d", b->pages);
        add_line(&s, _("Pages"), tmp);
    }
    if (b->size > 0) {
        if (b->size >= 1 << 20)
            snprintf(tmp, sizeof tmp, _("%.1f MB"), b->size / 1048576.0);
        else
            snprintf(tmp, sizeof tmp, _("%.0f KB"), b->size / 1024.0);
        add_line(&s, _("Size"), tmp);
    }
    str_puts(&s, "\n");
    if (b->finished) {
        add_line(&s, _("Progress"), _("Completed"));
    } else if (b->opened) {
        snprintf(tmp, sizeof tmp, _("%d%% (page %d)"), (int)lroundf(b->progress * 100), b->page + 1);
        add_line(&s, _("Progress"), tmp);
    } else {
        add_line(&s, _("Progress"), _("Not started"));
    }
    if (b->seconds > 0) {
        format_duration((double)b->seconds, tmp, sizeof tmp);
        add_line(&s, _("Reading time"), tmp);
    }
    if (b->opened) {
        format_date_long(b->opened, tmp, sizeof tmp);
        add_line(&s, _("Last read"), tmp);
    }
    if (b->added) {
        format_date_short(b->added, tmp, sizeof tmp);
        add_line(&s, _("Added on"), tmp);
    }
    if (b->rating > 0) {
        char stars[64] = "";
        for (int i = 0; i < 5; i++)
            strcat(stars, i < b->rating ? "★" : "☆");
        add_line(&s, _("Rating"), stars);
    }
    int nh = book_count_kind(b, ANN_HIGHLIGHT), nn = book_count_kind(b, ANN_NOTE), nb = book_count_kind(b, ANN_BOOKMARK);
    char hs[40], ns[40], bs[40];
    snprintf(tmp, sizeof tmp, "%s · %s · %s", trnf(hs, sizeof hs, "%d highlight", "%d highlights", nh),
             trnf(ns, sizeof ns, "%d note", "%d notes", nn), trnf(bs, sizeof bs, "%d bookmark", "%d bookmarks", nb));
    add_line(&s, _("Annotations"), tmp);
    Str colls = { 0 };
    for (int i = 0; i < db.colls.n; i++)
        if (collection_has(db.colls.v[i], b->path))
            str_printf(&colls, "%s%s", colls.n ? ", " : "", db.colls.v[i]->name);
    add_line(&s, _("Collections"), colls.s);
    str_free(&colls);
    str_puts(&s, "\n");
    add_line(&s, _("File"), b->path);
    char *body = str_take(&s);
    text_open(_("Book information"), b->title, body);
    free(body);
}

static const char *const HELP_LIBRARY =
    N_("LIBRARY\n"
    "Arrows · PgUp/PgDn · Home/End — move\n"
    "Enter or click — open book · C — continue the current book\n"
    "Ctrl+O or + in the bar — add books (files or folders) · drop books on the window\n"
    ". or right click — book menu (collections, read/unread, notes, info)\n"
    "/ or Ctrl+F — search (type straight into the bar; Esc clears)\n"
    "1–4 — All books, Books, Comics, Documents\n"
    "F — filter by status · S — sort · V — grid or list\n"
    "K — add the book to a collection · N — new collection\n"
    "L — mark as read/unread · Del — remove from library\n"
    "O — Notes and highlights from all books (X exports)\n"
    "G — Reading habits: daily goal, streak, yearly goal, achievements\n"
    "   Enter opens Goals and reminders · T sends a test notification\n"
    "I — book info · Shift+I — reading insights · W — vocabulary\n"
    "E — export all highlights to My Clippings.txt\n"
    "P — plugins (commands and manager) · drop a .so on the window to install\n"
    "M — theme · R — reload · F10 — menu · Esc — back/quit\n");

static const char *const HELP_READER =
    N_("READER\n"
    "→ · click on the right · swipe left — next page\n"
    "← · click on the left · swipe right — previous page\n"
    "Space · PgDn · ↑ ↓ · wheel — scroll (zoomed pages)\n"
    "Click in the center or at the top · Tab — show/hide menus\n"
    "Top right corner · B — bookmark page\n"
    "Press and hold · double click · Shift+drag — select text\n"
    "   Then: highlight in 4 colors, note, copy, dictionary, search\n"
    "Click a highlight — change color, edit note, delete\n"
    "T — table of contents · N — notes and highlights · O — page overview\n"
    "/ or Ctrl+F — search the book · F3 / Shift+F3 — next/previous\n"
    "G — go to page or % · Alt+← — back to previous position\n"
    "A — Aa: font, size, spacing, margins, alignment, theme, brightness and warm light\n"
    "+ − 0 · Ctrl+wheel — font size (EPUB) or zoom (PDF)\n"
    "W — fit width · C — crop margins (PDF)\n"
    "Click the footer — switch between page, location and time left\n"
    "D — dictionary for the selection · Ctrl+C — copy selection · I — info\n"
    "Ctrl+P — plugins · selection › Plugins — plugin commands for the passage\n"
    "M — theme · F/F11 — full screen · Esc/Q — library · Ctrl+Q — quit\n");

void help_open(int in_reader)
{
    char *body = in_reader ? xasprintf("%s\n%s", _(HELP_READER), _(HELP_LIBRARY))
                           : xasprintf("%s\n%s", _(HELP_LIBRARY), _(HELP_READER));
    text_open(_("Shortcuts"), "Kindc", body);
    free(body);
}
