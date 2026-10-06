#ifndef KINDC_CORE_UTIL_H
#define KINDC_CORE_UTIL_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define COUNTOF(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))

#define VEC(T) struct { T *v; int n, cap; }

#define vec_reserve(vec, want)                                                         \
    do {                                                                               \
        if ((want) > (vec)->cap) {                                                     \
            int nc_ = (vec)->cap ? (vec)->cap : 8;                                     \
            while (nc_ < (want))                                                       \
                nc_ *= 2;                                                              \
            (vec)->v = xrealloc((vec)->v, (size_t)nc_ * sizeof *(vec)->v);             \
            (vec)->cap = nc_;                                                          \
        }                                                                              \
    } while (0)

#define vec_push(vec, item)                                                            \
    do {                                                                               \
        vec_reserve((vec), (vec)->n + 1);                                              \
        (vec)->v[(vec)->n++] = (item);                                                 \
    } while (0)

#define vec_remove(vec, i)                                                             \
    do {                                                                               \
        int i_ = (i);                                                                  \
        memmove(&(vec)->v[i_], &(vec)->v[i_ + 1],                                      \
                (size_t)((vec)->n - i_ - 1) * sizeof *(vec)->v);                       \
        (vec)->n--;                                                                    \
    } while (0)

#define vec_free(vec)                                                                  \
    do {                                                                               \
        free((vec)->v);                                                                \
        (vec)->v = NULL;                                                               \
        (vec)->n = (vec)->cap = 0;                                                     \
    } while (0)

typedef VEC(char *) StrVec;

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t size);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);
char *xasprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void str_set(char **dst, const char *src);
int str_empty(const char *s);

typedef struct {
    char *s;
    size_t n, cap;
} Str;

void str_putn(Str *b, const char *s, size_t n);
void str_puts(Str *b, const char *s);
void str_putc(Str *b, char c);
void str_printf(Str *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void str_clear(Str *b);
char *str_take(Str *b);
void str_free(Str *b);

int utf8_decode(const char *s, int *cp);
int utf8_encode(char *out, int cp);
int utf8_prev(const char *s, int pos);
int utf8_count(const char *s);
void utf8_truncate(char *s, size_t max_bytes);

int fold_codepoint(int cp);
char *fold_text(const char *s, int **map);
int is_word_codepoint(int cp);
void squash_space(char *s);
char *trim_word(const char *s);

int path_is_dir(const char *p);
int path_is_file(const char *p);
int path_find_program(const char *name, char *out, size_t n);
int path_stat(const char *p, long *size, long *mtime);
const char *path_base(const char *p);
const char *path_ext(const char *p);
char *path_join(const char *a, const char *b);
char *path_stem(const char *p);
int path_mkdirs(const char *dir);
const char *dir_data(void);
const char *dir_cache(void);
char *file_slurp(const char *path, size_t *len);

long now_unix(void);
double now_ms(void);
int day_index(long t);
long day_start(int day);
void format_date_long(long t, char *out, size_t n);
void format_date_short(long t, char *out, size_t n);
void format_duration(double secs, char *out, size_t n);
const char *month_abbr(int m);
const char *weekday_initial(int d);
const char *weekday_abbr(int d);

uint64_t hash_bytes(const void *p, size_t n, uint64_t seed);
uint64_t hash_str(const char *s, uint64_t seed);

#include "i18n.h"

#endif
