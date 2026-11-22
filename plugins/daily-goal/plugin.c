#include "kindc_plugin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static struct {
    char book[1024];
    int last_page;
} S;

static long today(void)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    return (tm.tm_year + 1900L) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
}

static int get_int(const KindcHost *h, const char *key, int fallback)
{
    const char *v = h->config_get(h, key);
    return v && *v ? atoi(v) : fallback;
}

static void set_int(const KindcHost *h, const char *key, long value)
{
    char buf[32];
    snprintf(buf, sizeof buf, "%ld", value);
    h->config_set(h, key, buf);
}

static int goal(const KindcHost *h)
{
    return get_int(h, "goal", 20);
}

static int pages_today(const KindcHost *h)
{
    return get_int(h, "day", 0) == today() ? get_int(h, "pages", 0) : 0;
}

static void bar(int done, int total, char *out, size_t n)
{
    int cells = 20, full = total > 0 ? done * cells / total : 0;
    if (full > cells)
        full = cells;
    size_t k = 0;
    for (int i = 0; i < cells && k + 4 < n; i++) {
        const char *c = i < full ? "\xE2\x96\xA0" : "\xE2\x96\xA1";
        memcpy(out + k, c, 3);
        k += 3;
    }
    out[k] = 0;
}

static void on_event(const KindcHost *h, const KindcEvent *ev)
{
    if (!ev->book)
        return;
    if (ev->type == KINDC_EVENT_BOOK_OPEN) {
        snprintf(S.book, sizeof S.book, "%s", ev->book->path);
        S.last_page = ev->page;
        return;
    }
    if (ev->type != KINDC_EVENT_PAGE)
        return;
    if (strcmp(S.book, ev->book->path)) {
        snprintf(S.book, sizeof S.book, "%s", ev->book->path);
        S.last_page = ev->page;
        return;
    }
    int delta = ev->page - S.last_page;
    S.last_page = ev->page;
    if (delta <= 0 || delta > 3)
        return;
    int before = pages_today(h), after = before + delta;
    set_int(h, "day", today());
    set_int(h, "pages", after);
    if (before < goal(h) && after >= goal(h)) {
        char msg[128];
        snprintf(msg, sizeof msg, KINDC_TRN(h, "Daily goal met: %d page today!", "Daily goal met: %d pages today!", after), after);
        h->toast(h, msg);
    }
}

static void show(const KindcHost *h, void *user, const char *selection)
{
    int done = pages_today(h), g = goal(h);
    char b[128], body[512];
    bar(done, g, b, sizeof b);
    snprintf(body, sizeof body, KINDC_TR(h, "%s\n\n%d of %d pages today (%d%%)\n\n%s"), b, done, g, g ? done * 100 / g : 0,
             done >= g ? KINDC_TR(h, "Goal met. Enjoy your reading!") : KINDC_TR(h, "Only pages turned forward count."));
    h->show_text(h, KINDC_TR(h, "Daily goal"), body);
}

static void goal_set(const KindcHost *h, void *user, const char *text)
{
    int v = atoi(text);
    if (v < 1 || v > 2000) {
        h->toast(h, KINDC_TR(h, "Enter a number of pages between 1 and 2000"));
        return;
    }
    set_int(h, "goal", v);
    char msg[64];
    snprintf(msg, sizeof msg, KINDC_TRN(h, "Daily goal: %d page", "Daily goal: %d pages", v), v);
    h->toast(h, msg);
}

static void goal_prompt(const KindcHost *h, void *user, const char *selection)
{
    char cur[16];
    snprintf(cur, sizeof cur, "%d", goal(h));
    h->prompt(h, KINDC_TR(h, "Daily goal"), KINDC_TR(h, "How many pages per day?"), cur, goal_set, NULL);
}

static int init(const KindcHost *h)
{
    memset(&S, 0, sizeof S);
    h->add_command(h, KINDC_TR(h, "Daily goal"), KINDC_SCOPE_LIBRARY | KINDC_SCOPE_READER, show, NULL);
    h->add_command(h, KINDC_TR(h, "Set daily goal…"), KINDC_SCOPE_LIBRARY | KINDC_SCOPE_READER, goal_prompt, NULL);
    return 1;
}

static const KindcPlugin plugin = {
    .api = KINDC_PLUGIN_API,
    .id = "daily-goal",
    .name = KINDC_N("Daily goal"),
    .version = "1.1.0",
    .author = "Kindc",
    .description = KINDC_N("Sets a goal of pages per day and tells you when you reach it."),
    .init = init,
    .on_event = on_event,
};

KINDC_PLUGIN(plugin)
