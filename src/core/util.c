#define _GNU_SOURCE
#include "util.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static void oom(void)
{
    fputs(_("kindc: out of memory\n"), stderr);
    abort();
}

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p)
        oom();
    return p;
}

void *xcalloc(size_t n, size_t size)
{
    void *p = calloc(n ? n : 1, size ? size : 1);
    if (!p)
        oom();
    return p;
}

void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q)
        oom();
    return q;
}

char *xstrdup(const char *s)
{
    return xstrndup(s ? s : "", s ? strlen(s) : 0);
}

char *xstrndup(const char *s, size_t n)
{
    char *d = xmalloc(n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

char *xasprintf(const char *fmt, ...)
{
    va_list ap, cp;
    va_start(ap, fmt);
    va_copy(cp, ap);
    int n = vsnprintf(NULL, 0, fmt, cp);
    va_end(cp);
    char *s = xmalloc((size_t)(n < 0 ? 0 : n) + 1);
    vsnprintf(s, (size_t)n + 1, fmt, ap);
    va_end(ap);
    return s;
}

void str_set(char **dst, const char *src)
{
    char *n = src ? xstrdup(src) : NULL;
    free(*dst);
    *dst = n;
}

int str_empty(const char *s)
{
    if (!s)
        return 1;
    for (; *s; s++)
        if (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r')
            return 0;
    return 1;
}

static void str_grow(Str *b, size_t extra)
{
    if (b->n + extra + 1 <= b->cap)
        return;
    size_t cap = b->cap ? b->cap : 64;
    while (cap < b->n + extra + 1)
        cap *= 2;
    b->s = xrealloc(b->s, cap);
    b->cap = cap;
}

void str_putn(Str *b, const char *s, size_t n)
{
    str_grow(b, n);
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}

void str_puts(Str *b, const char *s)
{
    if (s)
        str_putn(b, s, strlen(s));
}

void str_putc(Str *b, char c)
{
    str_putn(b, &c, 1);
}

void str_printf(Str *b, const char *fmt, ...)
{
    va_list ap, cp;
    va_start(ap, fmt);
    va_copy(cp, ap);
    int n = vsnprintf(NULL, 0, fmt, cp);
    va_end(cp);
    if (n > 0) {
        str_grow(b, (size_t)n);
        vsnprintf(b->s + b->n, (size_t)n + 1, fmt, ap);
        b->n += (size_t)n;
    }
    va_end(ap);
}

void str_clear(Str *b)
{
    b->n = 0;
    if (b->s)
        b->s[0] = 0;
}

char *str_take(Str *b)
{
    char *s = b->s ? b->s : xstrdup("");
    b->s = NULL;
    b->n = b->cap = 0;
    return s;
}

void str_free(Str *b)
{
    free(b->s);
    b->s = NULL;
    b->n = b->cap = 0;
}

int utf8_decode(const char *s, int *cp)
{
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80) {
        *cp = u[0];
        return u[0] ? 1 : 0;
    }
    if ((u[0] & 0xE0) == 0xC0 && (u[1] & 0xC0) == 0x80) {
        *cp = ((u[0] & 0x1F) << 6) | (u[1] & 0x3F);
        return 2;
    }
    if ((u[0] & 0xF0) == 0xE0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80) {
        *cp = ((u[0] & 0x0F) << 12) | ((u[1] & 0x3F) << 6) | (u[2] & 0x3F);
        return 3;
    }
    if ((u[0] & 0xF8) == 0xF0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80 &&
        (u[3] & 0xC0) == 0x80) {
        *cp = ((u[0] & 0x07) << 18) | ((u[1] & 0x3F) << 12) | ((u[2] & 0x3F) << 6) | (u[3] & 0x3F);
        return 4;
    }
    *cp = 0xFFFD;
    return 1;
}

int utf8_encode(char *out, int cp)
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

int utf8_prev(const char *s, int pos)
{
    if (pos <= 0)
        return 0;
    pos--;
    while (pos > 0 && ((unsigned char)s[pos] & 0xC0) == 0x80)
        pos--;
    return pos;
}

int utf8_count(const char *s)
{
    int n = 0;
    for (; s && *s; s++)
        if (((unsigned char)*s & 0xC0) != 0x80)
            n++;
    return n;
}

void utf8_truncate(char *s, size_t max_bytes)
{
    size_t n = strlen(s);
    if (n <= max_bytes)
        return;
    while (max_bytes > 0 && ((unsigned char)s[max_bytes] & 0xC0) == 0x80)
        max_bytes--;
    s[max_bytes] = 0;
}

static const char LATIN1[64] = "aaaaaaaceeeeiiiidnooooo\0ouuuuyts"
                               "aaaaaaaceeeeiiiidnooooo\0ouuuuyty";
static const char LATIN_EXT_A[129] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkk"
                                     "llllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";

int fold_codepoint(int cp)
{
    if (cp < 0x80)
        return (cp >= 'A' && cp <= 'Z') ? cp + 32 : cp;
    if (cp == 0xA0)
        return ' ';
    if (cp >= 0xC0 && cp <= 0xFF) {
        char c = LATIN1[cp - 0xC0];
        return c ? c : cp;
    }
    if (cp >= 0x100 && cp <= 0x17F)
        return LATIN_EXT_A[cp - 0x100];
    if (cp >= 0x391 && cp <= 0x3A9)
        return cp + 0x20;
    if (cp >= 0x410 && cp <= 0x42F)
        return cp + 0x20;
    if (cp >= 0x400 && cp <= 0x40F)
        return cp + 0x50;
    switch (cp) {
    case 0x2018: case 0x2019: case 0x201B: case 0x2032: return '\'';
    case 0x201C: case 0x201D: case 0x201F: case 0x2033: return '"';
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2212: return '-';
    case 0x2002: case 0x2003: case 0x2009: case 0x200A: case 0x202F: return ' ';
    }
    return cp;
}

char *fold_text(const char *s, int **map)
{
    size_t len = strlen(s);
    char *out = xmalloc(len * 4 + 1);
    int *m = map ? xmalloc((len * 4 + 1) * sizeof *m) : NULL;
    size_t o = 0;
    int last_space = 1;
    for (size_t i = 0; i < len;) {
        int cp;
        int k = utf8_decode(s + i, &cp);
        if (k <= 0)
            break;
        int f = fold_codepoint(cp);
        if (f == '\n' || f == '\r' || f == '\t')
            f = ' ';
        if (f == ' ' && last_space) {
            i += (size_t)k;
            continue;
        }
        last_space = f == ' ';
        char enc[4];
        int e = utf8_encode(enc, f);
        for (int j = 0; j < e; j++) {
            if (m)
                m[o] = (int)i;
            out[o++] = enc[j];
        }
        i += (size_t)k;
    }
    if (m)
        m[o] = (int)len;
    out[o] = 0;
    if (map)
        *map = m;
    return out;
}

int is_word_codepoint(int cp)
{
    if (cp < 0x80)
        return (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z');
    if (cp == 0xD7 || cp == 0xF7)
        return 0;
    if (cp >= 0x2000 && cp <= 0x2BFF)
        return 0;
    if (cp >= 0x3000 && cp <= 0x303F)
        return 0;
    return cp >= 0xC0;
}

void squash_space(char *s)
{
    char *w = s;
    int space = 1;
    for (char *r = s; *r; r++) {
        unsigned char c = (unsigned char)*r;
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\v') {
            if (!space)
                *w++ = ' ';
            space = 1;
        } else if (c == 0xC2 && (unsigned char)r[1] == 0xA0) {
            if (!space)
                *w++ = ' ';
            space = 1;
            r++;
        } else {
            *w++ = (char)c;
            space = 0;
        }
    }
    while (w > s && w[-1] == ' ')
        w--;
    *w = 0;
}

char *trim_word(const char *s)
{
    const char *b = s;
    while (*b) {
        int cp;
        int k = utf8_decode(b, &cp);
        if (is_word_codepoint(cp))
            break;
        b += k;
    }
    const char *e = b, *last = b;
    while (*e) {
        int cp;
        int k = utf8_decode(e, &cp);
        e += k;
        if (is_word_codepoint(cp))
            last = e;
        else if (cp != '-' && cp != '\'' && cp != 0x2019)
            break;
    }
    return xstrndup(b, (size_t)(last - b));
}

int path_is_dir(const char *p)
{
    struct stat st;
    return p && stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

int path_is_file(const char *p)
{
    struct stat st;
    return p && stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

int path_find_program(const char *name, char *out, size_t n)
{
    if (!name || !*name)
        return 0;
    if (strchr(name, '/')) {
        snprintf(out, n, "%s", name);
        return access(out, X_OK) == 0;
    }
    const char *path = getenv("PATH");
    char *copy = xstrdup(path ? path : "/usr/bin:/bin"), *save = NULL;
    int found = 0;
    for (char *dir = strtok_r(copy, ":", &save); dir && !found; dir = strtok_r(NULL, ":", &save)) {
        snprintf(out, n, "%s/%s", *dir ? dir : ".", name);
        found = access(out, X_OK) == 0;
    }
    free(copy);
    return found;
}

int path_stat(const char *p, long *size, long *mtime)
{
    struct stat st;
    if (stat(p, &st) != 0)
        return 0;
    if (size)
        *size = (long)st.st_size;
    if (mtime)
        *mtime = (long)st.st_mtime;
    return 1;
}

const char *path_base(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

const char *path_ext(const char *p)
{
    const char *b = path_base(p);
    const char *d = strrchr(b, '.');
    return d && d != b ? d : "";
}

char *path_join(const char *a, const char *b)
{
    size_t la = strlen(a);
    if (la && a[la - 1] == '/')
        return xasprintf("%s%s", a, b);
    return xasprintf("%s/%s", a, b);
}

char *path_stem(const char *p)
{
    const char *b = path_base(p);
    const char *d = strrchr(b, '.');
    char *s = d && d != b ? xstrndup(b, (size_t)(d - b)) : xstrdup(b);
    for (char *c = s; *c; c++)
        if (*c == '_')
            *c = ' ';
    return s;
}

int path_mkdirs(const char *dir)
{
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    return mkdir(tmp, 0755) == 0 || errno == EEXIST;
}

static const char *xdg_dir(char *buf, size_t n, const char *env, const char *fallback)
{
    if (buf[0])
        return buf;
    const char *x = getenv(env);
    const char *home = getenv("HOME");
    if (x && *x)
        snprintf(buf, n, "%s/kindc", x);
    else
        snprintf(buf, n, "%s/%s/kindc", home ? home : ".", fallback);
    path_mkdirs(buf);
    return buf;
}

const char *dir_data(void)
{
    static char buf[PATH_MAX];
    return xdg_dir(buf, sizeof buf, "XDG_DATA_HOME", ".local/share");
}

const char *dir_cache(void)
{
    static char buf[PATH_MAX];
    return xdg_dir(buf, sizeof buf, "XDG_CACHE_HOME", ".cache");
}

char *file_slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    Str b = { 0 };
    char chunk[65536];
    size_t r;
    while ((r = fread(chunk, 1, sizeof chunk, f)) > 0)
        str_putn(&b, chunk, r);
    fclose(f);
    if (len)
        *len = b.n;
    return str_take(&b);
}

long now_unix(void)
{
    return (long)time(NULL);
}

double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static long gmt_offset(long t)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    return tm.tm_gmtoff;
}

int day_index(long t)
{
    return (int)((t + gmt_offset(t)) / 86400);
}

long day_start(int day)
{
    long t = (long)day * 86400;
    return t - gmt_offset(t);
}

static const char *const WEEKDAYS[] = { N_("Sunday"), N_("Monday"), N_("Tuesday"), N_("Wednesday"),
                                        N_("Thursday"), N_("Friday"), N_("Saturday") };
static const char *const MONTHS[] = { N_("January"), N_("February"), N_("March"), N_("April"), N_("May"), N_("June"),
                                      N_("July"), N_("August"), N_("September"), N_("October"), N_("November"), N_("December") };

const char *month_abbr(int m)
{
    switch (CLAMP(m, 0, 11)) {
    case 0: return trc("abbreviated month", "Jan");
    case 1: return trc("abbreviated month", "Feb");
    case 2: return trc("abbreviated month", "Mar");
    case 3: return trc("abbreviated month", "Apr");
    case 4: return trc("abbreviated month", "May");
    case 5: return trc("abbreviated month", "Jun");
    case 6: return trc("abbreviated month", "Jul");
    case 7: return trc("abbreviated month", "Aug");
    case 8: return trc("abbreviated month", "Sep");
    case 9: return trc("abbreviated month", "Oct");
    case 10: return trc("abbreviated month", "Nov");
    default: return trc("abbreviated month", "Dec");
    }
}

const char *weekday_initial(int d)
{
    switch (((d % 7) + 7) % 7) {
    case 0: return trc("Sunday initial", "S");
    case 1: return trc("Monday initial", "M");
    case 2: return trc("Tuesday initial", "T");
    case 3: return trc("Wednesday initial", "W");
    case 4: return trc("Thursday initial", "T");
    case 5: return trc("Friday initial", "F");
    default: return trc("Saturday initial", "S");
    }
}

const char *weekday_abbr(int d)
{
    switch (((d % 7) + 7) % 7) {
    case 0: return trc("abbreviated weekday", "Sun");
    case 1: return trc("abbreviated weekday", "Mon");
    case 2: return trc("abbreviated weekday", "Tue");
    case 3: return trc("abbreviated weekday", "Wed");
    case 4: return trc("abbreviated weekday", "Thu");
    case 5: return trc("abbreviated weekday", "Fri");
    default: return trc("abbreviated weekday", "Sat");
    }
}

void format_date_long(long t, char *out, size_t n)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    snprintf(out, n, _("%1$s, %3$s %2$d, %4$d %5$02d:%6$02d:%7$02d"), _(WEEKDAYS[tm.tm_wday]), tm.tm_mday,
             _(MONTHS[tm.tm_mon]), tm.tm_year + 1900, tm.tm_hour, tm.tm_min, tm.tm_sec);
}

void format_date_short(long t, char *out, size_t n)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    snprintf(out, n, _("%2$s %1$d, %3$d"), tm.tm_mday, month_abbr(tm.tm_mon), tm.tm_year + 1900);
}

void format_duration(double secs, char *out, size_t n)
{
    long mins = (long)(secs / 60.0 + 0.5);
    if (mins < 1)
        snprintf(out, n, "%s", _("less than 1 min"));
    else if (mins < 60)
        snprintf(out, n, _("%ld min"), mins);
    else
        snprintf(out, n, _("%ld h %02ld min"), mins / 60, mins % 60);
}

uint64_t hash_bytes(const void *p, size_t n, uint64_t seed)
{
    const unsigned char *u = p;
    uint64_t h = seed ? seed : 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) {
        h ^= u[i];
        h *= 1099511628211ull;
    }
    return h;
}

uint64_t hash_str(const char *s, uint64_t seed)
{
    return hash_bytes(s, s ? strlen(s) : 0, seed);
}
