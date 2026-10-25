#include "search.h"

#include <stdlib.h>

#define MAX_HITS 2000
#define CONTEXT 70
#define CHARS_PER_LOCATION 150

Search *search_new(const char *needle, int pages)
{
    Search *s = xcalloc(1, sizeof *s);
    s->needle = xstrdup(needle);
    squash_space(s->needle);
    s->folded = fold_text(s->needle, NULL);
    s->pages = pages;
    s->done = !*s->folded;
    return s;
}

static int is_space(char c)
{
    return c == ' ' || c == '\n' || c == '\t' || c == '\r';
}

static char *squashed(const char *s, size_t n)
{
    char *t = xstrndup(s, n);
    squash_space(t);
    return t;
}

static void add_hit(Search *s, int page, const char *text, int start, int end)
{
    int len = (int)strlen(text);
    int lo = MAX(0, start - CONTEXT), hi = MIN(len, end + CONTEXT);
    while (lo > 0 && ((unsigned char)text[lo] & 0xC0) == 0x80)
        lo--;
    while (hi < len && ((unsigned char)text[hi] & 0xC0) == 0x80)
        hi++;
    while (lo < start && lo > 0 && !is_space(text[lo - 1]) && start - lo > CONTEXT / 2)
        lo++;
    while (lo < start && ((unsigned char)text[lo] & 0xC0) == 0x80)
        lo++;

    char *pre = squashed(text + lo, (size_t)(start - lo));
    char *mid = squashed(text + start, (size_t)(end - start));
    char *post = squashed(text + end, (size_t)(hi - end));
    Str b = { 0 };
    if (lo > 0)
        str_puts(&b, "\xE2\x80\xA6");
    str_puts(&b, pre);
    if (*pre && start > lo && is_space(text[start - 1]))
        str_putc(&b, ' ');
    SearchHit h = { page, NULL, (int)b.n, (int)strlen(mid) };
    str_puts(&b, mid);
    if (*post && is_space(text[end]))
        str_putc(&b, ' ');
    str_puts(&b, post);
    if (hi < len)
        str_puts(&b, "\xE2\x80\xA6");
    h.snippet = str_take(&b);
    free(pre);
    free(mid);
    free(post);
    vec_push(&s->hits, h);
}

int search_step(Search *s, Doc *d, double budget_ms)
{
    if (s->done)
        return 0;
    double until = now_ms() + budget_ms;
    size_t nl = strlen(s->folded);
    do {
        int page = s->next_page++;
        char *text = doc_page_text(d, page);
        int *map = NULL;
        char *f = fold_text(text, &map);
        for (char *p = f; (p = strstr(p, s->folded)); p += nl) {
            int a = map[p - f], b = map[p - f + (ptrdiff_t)nl];
            if (s->hits.n >= MAX_HITS) {
                s->truncated = 1;
                break;
            }
            add_hit(s, page, text, a, b);
        }
        free(map);
        free(f);
        free(text);
        if (s->next_page >= s->pages || s->truncated)
            s->done = 1;
    } while (!s->done && now_ms() < until);
    return 1;
}

void search_free(Search *s)
{
    if (!s)
        return;
    for (int i = 0; i < s->hits.n; i++)
        free(s->hits.v[i].snippet);
    vec_free(&s->hits);
    free(s->needle);
    free(s->folded);
    free(s);
}

void index_reset(TextIndex *ix, int pages, unsigned key)
{
    free(ix->chars);
    memset(ix, 0, sizeof *ix);
    ix->pages = pages;
    ix->key = key;
    ix->chars = xmalloc((size_t)MAX(pages, 1) * sizeof *ix->chars);
    for (int i = 0; i < pages; i++)
        ix->chars[i] = -1;
}

static void index_page(TextIndex *ix, Doc *d, int p)
{
    char *t = doc_page_text(d, p);
    squash_space(t);
    ix->chars[p] = utf8_count(t);
    ix->total += ix->chars[p];
    ix->filled++;
    free(t);
}

int index_step(TextIndex *ix, Doc *d, int around, double budget_ms)
{
    if (!ix->chars || ix->filled >= ix->pages)
        return 0;
    double until = now_ms() + budget_ms;
    for (int r = 0; r <= 3; r++) {
        int ps[2] = { around + r, around - r };
        for (int k = 0; k < 2; k++)
            if (ps[k] >= 0 && ps[k] < ix->pages && ix->chars[ps[k]] < 0)
                index_page(ix, d, ps[k]);
    }
    while (ix->filled < ix->pages && now_ms() < until) {
        while (ix->next < ix->pages && ix->chars[ix->next] >= 0)
            ix->next++;
        if (ix->next >= ix->pages)
            break;
        index_page(ix, d, ix->next);
    }
    return 1;
}

int index_ready(const TextIndex *ix)
{
    return ix->chars && ix->filled >= ix->pages;
}

static double avg_chars(const TextIndex *ix)
{
    return ix->filled > 0 ? (double)ix->total / ix->filled : 1500.0;
}

long index_chars_range(const TextIndex *ix, int from, int to)
{
    if (!ix->chars)
        return 0;
    double avg = avg_chars(ix);
    double sum = 0;
    for (int p = MAX(from, 0); p <= to && p < ix->pages; p++)
        sum += ix->chars[p] >= 0 ? ix->chars[p] : avg;
    return (long)sum;
}

long index_chars_before(const TextIndex *ix, int page)
{
    return index_chars_range(ix, 0, page - 1);
}

long index_location(const TextIndex *ix, int page)
{
    return 1 + index_chars_before(ix, page) / CHARS_PER_LOCATION;
}

long index_locations(const TextIndex *ix)
{
    return 1 + index_chars_range(ix, 0, ix->pages - 1) / CHARS_PER_LOCATION;
}

void index_free(TextIndex *ix)
{
    free(ix->chars);
    memset(ix, 0, sizeof *ix);
}
