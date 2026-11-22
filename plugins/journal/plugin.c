#include "kindc_plugin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static struct {
    char path[1024];
    char title[512];
    time_t opened;
    int first_page;
    int last_page;
} S;

static void journal_path(const KindcHost *h, char *out, size_t n)
{
    snprintf(out, n, "%s/journal.md", h->data_dir(h));
}

static void stamp(char *out, size_t n)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(out, n, "%Y-%m-%d %H:%M", &tm);
}

static void append(const KindcHost *h, const char *fmt, const char *a, const char *b)
{
    char path[1200], when[32];
    journal_path(h, path, sizeof path);
    FILE *f = fopen(path, "a");
    if (!f)
        return;
    stamp(when, sizeof when);
    fprintf(f, "- **%s** — ", when);
    fprintf(f, fmt, a ? a : "", b ? b : "");
    fputc('\n', f);
    fclose(f);
}

static void close_session(const KindcHost *h)
{
    if (!S.path[0])
        return;
    long minutes = (long)(time(NULL) - S.opened) / 60;
    if (minutes >= 1 || S.last_page != S.first_page) {
        char detail[160];
        snprintf(detail, sizeof detail, KINDC_TR(h, "%ld min, pages %d–%d"), minutes, S.first_page, S.last_page);
        append(h, KINDC_TR(h, "Read *%s* (%s)"), S.title, detail);
    }
    S.path[0] = 0;
}

static void on_event(const KindcHost *h, const KindcEvent *ev)
{
    if (!ev->book)
        return;
    switch (ev->type) {
    case KINDC_EVENT_BOOK_OPEN:
        close_session(h);
        snprintf(S.path, sizeof S.path, "%s", ev->book->path);
        snprintf(S.title, sizeof S.title, "%s", ev->book->title);
        S.opened = time(NULL);
        S.first_page = S.last_page = ev->page;
        break;
    case KINDC_EVENT_PAGE:
        S.last_page = ev->page;
        break;
    case KINDC_EVENT_BOOK_CLOSE:
        close_session(h);
        break;
    case KINDC_EVENT_HIGHLIGHT:
        append(h, KINDC_TR(h, "Highlight in *%s*: “%s”"), ev->book->title, ev->text);
        break;
    case KINDC_EVENT_NOTE:
        append(h, KINDC_TR(h, "Note in *%s*: %s"), ev->book->title, ev->note);
        break;
    case KINDC_EVENT_BOOK_FINISHED:
        append(h, KINDC_TR(h, "Finished *%s*%s"), ev->book->title, "");
        break;
    default:
        break;
    }
}

static void show_journal(const KindcHost *h, void *user, const char *selection)
{
    char path[1200];
    journal_path(h, path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) {
        h->show_text(h, KINDC_TR(h, "Reading journal"), KINDC_TR(h, "The journal is still empty. It records your sessions, highlights and notes."));
        return;
    }
    enum { KEEP = 80 };
    char *lines[KEEP] = { 0 };
    char buf[4096];
    int n = 0;
    while (fgets(buf, sizeof buf, f)) {
        free(lines[n % KEEP]);
        lines[n % KEEP] = strdup(buf);
        n++;
    }
    fclose(f);
    size_t cap = 1;
    for (int i = 0; i < KEEP; i++)
        cap += lines[i] ? strlen(lines[i]) : 0;
    char *body = calloc(cap + 256, 1);
    if (body) {
        snprintf(body, 256, KINDC_TR(h, "File: %s\n\n"), path);
        for (int i = n > KEEP ? n - KEEP : 0; i < n; i++)
            strcat(body, lines[i % KEEP]);
        h->show_text(h, KINDC_TR(h, "Reading journal"), body);
        free(body);
    }
    for (int i = 0; i < KEEP; i++)
        free(lines[i]);
}

static void book_highlights(const KindcHost *h, void *user, const char *selection)
{
    KindcBook b;
    if (!h->current_book(h, &b)) {
        h->toast(h, KINDC_TR(h, "Open a book first"));
        return;
    }
    int n = h->annotation_count(h, b.path);
    size_t cap = 512;
    for (int i = 0; i < n; i++) {
        KindcAnnotation a;
        if (h->annotation_at(h, b.path, i, &a))
            cap += strlen(a.text) + strlen(a.note) + 64;
    }
    char *body = calloc(cap, 1);
    if (!body)
        return;
    size_t len = 0;
    int shown = 0;
    for (int i = 0; i < n; i++) {
        KindcAnnotation a;
        if (!h->annotation_at(h, b.path, i, &a) || a.kind == KINDC_ANN_BOOKMARK)
            continue;
        len += (size_t)snprintf(body + len, cap - len, "p. %d  “%s”\n", a.page, a.text);
        if (*a.note)
            len += (size_t)snprintf(body + len, cap - len, "      ✎ %s\n", a.note);
        len += (size_t)snprintf(body + len, cap - len, "\n");
        shown++;
    }
    if (!shown)
        snprintf(body, cap, KINDC_TR(h, "No highlights or notes in %s yet."), b.title);
    h->show_text(h, KINDC_TR(h, "Book highlights"), body);
    free(body);
}

static void shutdown_plugin(const KindcHost *h)
{
    close_session(h);
}

static int init(const KindcHost *h)
{
    memset(&S, 0, sizeof S);
    KindcBook b;
    if (h->current_book(h, &b)) {
        snprintf(S.path, sizeof S.path, "%s", b.path);
        snprintf(S.title, sizeof S.title, "%s", b.title);
        S.opened = time(NULL);
        S.first_page = S.last_page = b.page;
    }
    h->add_command(h, KINDC_TR(h, "Reading journal"), KINDC_SCOPE_LIBRARY | KINDC_SCOPE_READER, show_journal, NULL);
    h->add_command(h, KINDC_TR(h, "Highlights in this book"), KINDC_SCOPE_READER, book_highlights, NULL);
    return 1;
}

static const KindcPlugin plugin = {
    .api = KINDC_PLUGIN_API,
    .id = "journal",
    .name = KINDC_N("Reading journal"),
    .version = "1.1.0",
    .author = "Kindc",
    .description = KINDC_N("Records sessions, highlights, notes and finished books in a Markdown journal."),
    .init = init,
    .shutdown = shutdown_plugin,
    .on_event = on_event,
};

KINDC_PLUGIN(plugin)
