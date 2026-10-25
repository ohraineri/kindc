#ifndef KINDC_CORE_SEARCH_H
#define KINDC_CORE_SEARCH_H

#include "document.h"
#include "util.h"

typedef struct {
    int page;
    char *snippet;
    int mark_start;
    int mark_len;
} SearchHit;

typedef struct {
    char *needle;
    char *folded;
    int next_page;
    int pages;
    int done;
    int truncated;
    VEC(SearchHit) hits;
} Search;

Search *search_new(const char *needle, int pages);
int search_step(Search *s, Doc *d, double budget_ms);
void search_free(Search *s);

typedef struct {
    int pages;
    int filled;
    int next;
    unsigned key;
    int *chars;
    long total;
} TextIndex;

void index_reset(TextIndex *ix, int pages, unsigned key);
int index_step(TextIndex *ix, Doc *d, int around, double budget_ms);
int index_ready(const TextIndex *ix);
long index_chars_before(const TextIndex *ix, int page);
long index_chars_range(const TextIndex *ix, int from, int to);
long index_location(const TextIndex *ix, int page);
long index_locations(const TextIndex *ix);
void index_free(TextIndex *ix);

#endif
