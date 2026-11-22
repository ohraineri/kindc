#include "kindc_plugin.h"

#include <stdio.h>
#include <string.h>

#define WORDS_PER_MINUTE 230

static int count_words(const char *s)
{
    int n = 0, in = 0;
    for (const unsigned char *c = (const unsigned char *)s; s && *c; c++) {
        int w = (*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || *c >= 0x80 ||
                *c == '\'' || *c == '-';
        if (w && !in)
            n++;
        in = w;
    }
    return n;
}

static int count_chars(const char *s)
{
    int n = 0;
    for (const unsigned char *c = (const unsigned char *)s; s && *c; c++)
        n += (*c & 0xC0) != 0x80;
    return n;
}

static void format_time(const KindcHost *h, double minutes, char *out, size_t n)
{
    if (minutes < 1)
        snprintf(out, n, "%s", KINDC_TR(h, "less than 1 min"));
    else if (minutes < 60)
        snprintf(out, n, KINDC_TR(h, "%.0f min"), minutes);
    else
        snprintf(out, n, KINDC_TR(h, "%d h %02d min"), (int)(minutes / 60), (int)minutes % 60);
}

static void selection_words(const KindcHost *h, void *user, const char *selection)
{
    char words[64], msg[160];
    int w = count_words(selection), c = count_chars(selection);
    snprintf(words, sizeof words, KINDC_TRN(h, "%d word", "%d words", w), w);
    snprintf(msg, sizeof msg, KINDC_TRN(h, "%s · %d character", "%s · %d characters", c), words, c);
    h->toast(h, msg);
}

static void page_words(const KindcHost *h, void *user, const char *selection)
{
    KindcBook b;
    if (!h->current_book(h, &b)) {
        h->toast(h, KINDC_TR(h, "Open a book first"));
        return;
    }
    int sample = 0, words = 0;
    for (int p = b.page; p < b.page + 5 && p <= b.pages; p++) {
        char *t = h->page_text(h, p);
        if (!t)
            continue;
        words += count_words(t);
        sample++;
        h->free_text(h, t);
    }
    char *t = h->page_text(h, b.page);
    int here = count_words(t);
    int chars = count_chars(t);
    h->free_text(h, t);
    double per_page = sample ? (double)words / sample : here;
    int left = b.pages - b.page;
    char page_time[48], book_time[48], body[1024];
    format_time(h, here / (double)WORDS_PER_MINUTE, page_time, sizeof page_time);
    format_time(h, per_page * left / WORDS_PER_MINUTE, book_time, sizeof book_time);
    snprintf(body, sizeof body,
             KINDC_TR(h, "Page %d of %d\n\n"
               "Words on this page: %d\n"
               "Characters on this page: %d\n"
               "Reading time for this page: %s\n\n"
               "Recent average: %.0f words per page\n"
               "Pages left: %d\n"
               "Estimate to the end: ~%.0f words, %s at %d words per minute"),
             b.page, b.pages, here, chars, page_time, per_page, left, per_page * left, book_time, WORDS_PER_MINUTE);
    h->show_text(h, KINDC_TR(h, "Word count"), body);
}

static int init(const KindcHost *h)
{
    h->add_command(h, KINDC_TR(h, "Count words"), KINDC_SCOPE_SELECTION, selection_words, NULL);
    h->add_command(h, KINDC_TR(h, "Words on this page"), KINDC_SCOPE_READER, page_words, NULL);
    return 1;
}

static const KindcPlugin plugin = {
    .api = KINDC_PLUGIN_API,
    .id = "word-count",
    .name = KINDC_N("Word count"),
    .version = "1.1.0",
    .author = "Kindc",
    .description = KINDC_N("Counts the words in the selection and on the page and estimates the time to the end of the book."),
    .init = init,
};

KINDC_PLUGIN(plugin)
