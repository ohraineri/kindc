#include "i18n.h"

#include "util.h"

#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SOURCE_LANG "en"
#define SOURCE_NAME "English"

extern const char *const kindc_catalog_codes[];
extern const char *const kindc_catalog_data[];

typedef struct {
    char *key;
    char **forms;
    int nforms;
} Entry;

struct Catalog {
    Entry *slots;
    int cap;
    int n;
    int rejected;
    int nplurals;
    char *plural;
    char *language;
    char *name;
};

typedef struct {
    char *code;
    char *name;
    char *path;
    int builtin;
} Language;

static struct {
    VEC(Language) langs;
    Catalog *active;
    VEC(Catalog *) retired;
    char current[32];
    int ready;
} I;

static uint64_t key_hash(const char *k)
{
    return hash_str(k, 0);
}

static void table_put(Catalog *c, Entry e)
{
    if ((c->n + 1) * 2 > c->cap) {
        int cap = c->cap ? c->cap * 2 : 256;
        Entry *slots = xcalloc((size_t)cap, sizeof *slots);
        for (int i = 0; i < c->cap; i++) {
            if (!c->slots[i].key)
                continue;
            uint64_t h = key_hash(c->slots[i].key);
            int j = (int)(h & (uint64_t)(cap - 1));
            while (slots[j].key)
                j = (j + 1) & (cap - 1);
            slots[j] = c->slots[i];
        }
        free(c->slots);
        c->slots = slots;
        c->cap = cap;
    }
    uint64_t h = key_hash(e.key);
    int j = (int)(h & (uint64_t)(c->cap - 1));
    while (c->slots[j].key) {
        if (!strcmp(c->slots[j].key, e.key)) {
            for (int k = 0; k < c->slots[j].nforms; k++)
                free(c->slots[j].forms[k]);
            free(c->slots[j].forms);
            free(c->slots[j].key);
            c->slots[j] = e;
            return;
        }
        j = (j + 1) & (c->cap - 1);
    }
    c->slots[j] = e;
    c->n++;
}

static const Entry *table_get(const Catalog *c, const char *key)
{
    if (!c || !c->cap)
        return NULL;
    uint64_t h = key_hash(key);
    int j = (int)(h & (uint64_t)(c->cap - 1));
    while (c->slots[j].key) {
        if (!strcmp(c->slots[j].key, key))
            return &c->slots[j];
        j = (j + 1) & (c->cap - 1);
    }
    return NULL;
}

typedef struct {
    int pos;
    char type[4];
} Conv;

static int conversions(const char *s, Conv *out, int max)
{
    int n = 0, seq = 0;
    for (const char *p = s; *p; p++) {
        if (*p != '%')
            continue;
        p++;
        if (*p == '%')
            continue;
        if (!*p)
            return -1;
        int pos = 0;
        const char *q = p;
        while (isdigit((unsigned char)*q))
            q++;
        if (*q == '$' && q > p) {
            pos = atoi(p);
            p = q + 1;
        }
        while (*p && strchr("-+ #0'", *p))
            p++;
        if (*p == '*')
            return -1;
        while (isdigit((unsigned char)*p))
            p++;
        if (*p == '.') {
            p++;
            if (*p == '*')
                return -1;
            while (isdigit((unsigned char)*p))
                p++;
        }
        char len[3] = "";
        int ln = 0;
        while (*p && strchr("hlLqjzt", *p) && ln < 2)
            len[ln++] = *p++;
        len[ln] = 0;
        char c = *p;
        if (!c)
            return -1;
        char cls;
        if (strchr("diouxXc", c))
            cls = 'i';
        else if (strchr("feEgGaAF", c))
            cls = 'f';
        else if (c == 's')
            cls = 's';
        else if (c == 'p')
            cls = 'p';
        else
            return -1;
        if (n >= max)
            return -1;
        out[n].pos = pos ? pos : ++seq;
        snprintf(out[n].type, sizeof out[n].type, "%s%c", len, cls);
        n++;
    }
    return n;
}

int i18n_format_compatible(const char *source, const char *translation)
{
    Conv a[32], b[32];
    int na = conversions(source, a, 32);
    if (na < 0)
        return 1;
    int nb = conversions(translation, b, 32);
    if (nb < 0)
        return 0;
    if (na == 0)
        return nb == 0;
    for (int i = 0; i < nb; i++) {
        int ok = 0;
        for (int k = 0; k < na && !ok; k++)
            ok = a[k].pos == b[i].pos && !strcmp(a[k].type, b[i].type);
        if (!ok)
            return 0;
    }
    return 1;
}

typedef struct {
    const char *p;
    long n;
    int err;
} Expr;

static long expr_ternary(Expr *e);

static void skip_ws(Expr *e)
{
    while (*e->p == ' ' || *e->p == '\t' || *e->p == '\n')
        e->p++;
}

static long expr_primary(Expr *e)
{
    skip_ws(e);
    if (*e->p == '(') {
        e->p++;
        long v = expr_ternary(e);
        skip_ws(e);
        if (*e->p == ')')
            e->p++;
        else
            e->err = 1;
        return v;
    }
    if (*e->p == 'n') {
        e->p++;
        return e->n;
    }
    if (*e->p == '!') {
        e->p++;
        return !expr_primary(e);
    }
    if (*e->p == '-') {
        e->p++;
        return -expr_primary(e);
    }
    if (isdigit((unsigned char)*e->p)) {
        char *end;
        long v = strtol(e->p, &end, 10);
        e->p = end;
        return v;
    }
    e->err = 1;
    return 0;
}

static int take(Expr *e, const char *op)
{
    skip_ws(e);
    size_t l = strlen(op);
    if (strncmp(e->p, op, l))
        return 0;
    if (l == 1 && (op[0] == '<' || op[0] == '>' || op[0] == '!' || op[0] == '=') && e->p[1] == '=')
        return 0;
    if (l == 1 && (op[0] == '&' || op[0] == '|') && e->p[1] == op[0])
        return 0;
    e->p += l;
    return 1;
}

static long expr_mul(Expr *e)
{
    long v = expr_primary(e);
    for (;;) {
        if (take(e, "*"))
            v *= expr_primary(e);
        else if (take(e, "/")) {
            long d = expr_primary(e);
            v = d ? v / d : 0;
        } else if (take(e, "%")) {
            long d = expr_primary(e);
            v = d ? v % d : 0;
        } else
            return v;
    }
}

static long expr_add(Expr *e)
{
    long v = expr_mul(e);
    for (;;) {
        if (take(e, "+"))
            v += expr_mul(e);
        else if (take(e, "-"))
            v -= expr_mul(e);
        else
            return v;
    }
}

static long expr_rel(Expr *e)
{
    long v = expr_add(e);
    for (;;) {
        if (take(e, "<="))
            v = v <= expr_add(e);
        else if (take(e, ">="))
            v = v >= expr_add(e);
        else if (take(e, "<"))
            v = v < expr_add(e);
        else if (take(e, ">"))
            v = v > expr_add(e);
        else
            return v;
    }
}

static long expr_eq(Expr *e)
{
    long v = expr_rel(e);
    for (;;) {
        if (take(e, "=="))
            v = v == expr_rel(e);
        else if (take(e, "!="))
            v = v != expr_rel(e);
        else
            return v;
    }
}

static long expr_and(Expr *e)
{
    long v = expr_eq(e);
    while (take(e, "&&")) {
        long r = expr_eq(e);
        v = v && r;
    }
    return v;
}

static long expr_or(Expr *e)
{
    long v = expr_and(e);
    while (take(e, "||")) {
        long r = expr_and(e);
        v = v || r;
    }
    return v;
}

static long expr_ternary(Expr *e)
{
    long c = expr_or(e);
    if (!take(e, "?"))
        return c;
    long a = expr_ternary(e);
    if (!take(e, ":")) {
        e->err = 1;
        return 0;
    }
    long b = expr_ternary(e);
    return c ? a : b;
}

static int plural_index(const Catalog *c, long n)
{
    if (!c->plural)
        return n == 1 ? 0 : 1;
    Expr e = { c->plural, n < 0 ? -n : n, 0 };
    long v = expr_ternary(&e);
    if (e.err || v < 0 || v >= c->nplurals)
        return n == 1 ? 0 : 1;
    return (int)v;
}

static char *header_field(const char *header, const char *field)
{
    size_t fl = strlen(field);
    for (const char *p = header; p && *p;) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > fl && !strncasecmp(p, field, fl) && p[fl] == ':') {
            const char *v = p + fl + 1;
            while (*v == ' ')
                v++;
            char *out = xstrndup(v, (size_t)(p + len - v));
            while (*out && isspace((unsigned char)out[strlen(out) - 1]))
                out[strlen(out) - 1] = 0;
            return out;
        }
        p = nl ? nl + 1 : NULL;
    }
    return NULL;
}

static void parse_header(Catalog *c, const char *h)
{
    free(c->language);
    free(c->name);
    c->language = header_field(h, "Language");
    c->name = header_field(h, "X-Language-Name");
    char *pf = header_field(h, "Plural-Forms");
    if (pf) {
        const char *np = strstr(pf, "nplurals=");
        const char *pl = strstr(pf, "plural=");
        if (np && pl) {
            c->nplurals = CLAMP(atoi(np + 9), 1, 8);
            const char *start = pl + 7;
            const char *end = strchr(start, ';');
            free(c->plural);
            c->plural = end ? xstrndup(start, (size_t)(end - start)) : xstrdup(start);
        }
        free(pf);
    }
}

static int parse_string(const char *p, Str *out)
{
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p != '"')
        return 0;
    for (p++; *p && *p != '"'; p++) {
        if (*p != '\\') {
            str_putc(out, *p);
            continue;
        }
        p++;
        switch (*p) {
        case 'n': str_putc(out, '\n'); break;
        case 't': str_putc(out, '\t'); break;
        case 'r': str_putc(out, '\r'); break;
        case 'a': str_putc(out, '\a'); break;
        case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': {
            int v = 0, k = 0;
            while (k < 3 && *p >= '0' && *p <= '7') {
                v = v * 8 + (*p - '0');
                p++;
                k++;
            }
            p--;
            str_putc(out, (char)v);
            break;
        }
        case 0: return 1;
        default: str_putc(out, *p); break;
        }
    }
    return 1;
}

enum { F_NONE, F_CTXT, F_ID, F_PLURAL, F_STR };

typedef struct {
    Str ctxt, id, plural;
    Str forms[8];
    int nforms;
    int has_ctxt, has_id, has_plural;
    int fuzzy;
    int obsolete;
} Pending;

static void pending_reset(Pending *pe)
{
    str_free(&pe->ctxt);
    str_free(&pe->id);
    str_free(&pe->plural);
    for (int i = 0; i < 8; i++)
        str_free(&pe->forms[i]);
    memset(pe, 0, sizeof *pe);
}

static const char *str_c(Str *s)
{
    return s->s ? s->s : "";
}

static void pending_commit(Catalog *c, Pending *pe, const char *origin)
{
    if (!pe->has_id || pe->obsolete) {
        pending_reset(pe);
        return;
    }
    if (!pe->id.n && !pe->has_ctxt) {
        parse_header(c, str_c(&pe->forms[0]));
        pending_reset(pe);
        return;
    }
    int any = 0;
    for (int i = 0; i < pe->nforms; i++)
        any |= pe->forms[i].n > 0;
    if (pe->fuzzy || !any) {
        pending_reset(pe);
        return;
    }
    for (int i = 0; i < pe->nforms; i++) {
        const char *src = pe->has_plural && i > 0 ? str_c(&pe->plural) : str_c(&pe->id);
        if (pe->has_plural && i == 0 && !i18n_format_compatible(str_c(&pe->id), str_c(&pe->forms[0])))
            src = str_c(&pe->plural);
        if (pe->forms[i].n && !i18n_format_compatible(src, str_c(&pe->forms[i]))) {
            c->rejected++;
            if (getenv("KINDC_I18N_DEBUG"))
                fprintf(stderr, "kindc: %s: translation ignored (incompatible format): %s\n", origin, str_c(&pe->id));
            pending_reset(pe);
            return;
        }
    }
    Entry e;
    e.key = pe->has_ctxt ? xasprintf("%s\004%s", str_c(&pe->ctxt), str_c(&pe->id)) : xstrdup(str_c(&pe->id));
    e.nforms = pe->nforms;
    e.forms = xcalloc((size_t)e.nforms, sizeof *e.forms);
    for (int i = 0; i < e.nforms; i++)
        e.forms[i] = xstrdup(pe->forms[i].n ? str_c(&pe->forms[i]) : str_c(&pe->forms[0]));
    table_put(c, e);
    pending_reset(pe);
}

Catalog *catalog_parse(const char *text, size_t len, const char *origin)
{
    Catalog *c = xcalloc(1, sizeof *c);
    c->nplurals = 2;
    Pending pe;
    memset(&pe, 0, sizeof pe);
    int field = F_NONE, form = 0;
    const char *p = text, *end = text + len;
    if (len >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3))
        p += 3;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t ll = nl ? (size_t)(nl - p) : (size_t)(end - p);
        char *line = xstrndup(p, ll);
        p = nl ? nl + 1 : end;
        char *s = line;
        while (*s == ' ' || *s == '\t')
            s++;
        if (ll && s[strlen(s) - 1] == '\r')
            s[strlen(s) - 1] = 0;
        if (!strncmp(s, "#~", 2)) {
            if (field == F_STR)
                pending_commit(c, &pe, origin);
            field = F_NONE;
        } else if (!strncmp(s, "#,", 2)) {
            if (field == F_STR)
                pending_commit(c, &pe, origin);
            field = F_NONE;
            if (strstr(s, "fuzzy"))
                pe.fuzzy = 1;
        } else if (s[0] == '#' || !s[0]) {
            if (field == F_STR && !s[0])
                pending_commit(c, &pe, origin);
            if (!s[0])
                field = field == F_STR ? F_NONE : field;
        } else if (!strncmp(s, "msgctxt", 7)) {
            if (field == F_STR)
                pending_commit(c, &pe, origin);
            pe.has_ctxt = 1;
            parse_string(s + 7, &pe.ctxt);
            field = F_CTXT;
        } else if (!strncmp(s, "msgid_plural", 12)) {
            pe.has_plural = 1;
            parse_string(s + 12, &pe.plural);
            field = F_PLURAL;
        } else if (!strncmp(s, "msgid", 5)) {
            if (field == F_STR)
                pending_commit(c, &pe, origin);
            pe.has_id = 1;
            parse_string(s + 5, &pe.id);
            field = F_ID;
        } else if (!strncmp(s, "msgstr[", 7)) {
            form = atoi(s + 7);
            const char *q = strchr(s, ']');
            if (form >= 0 && form < 8 && q) {
                parse_string(q + 1, &pe.forms[form]);
                pe.nforms = MAX(pe.nforms, form + 1);
                field = F_STR;
            }
        } else if (!strncmp(s, "msgstr", 6)) {
            form = 0;
            parse_string(s + 6, &pe.forms[0]);
            pe.nforms = MAX(pe.nforms, 1);
            field = F_STR;
        } else if (s[0] == '"') {
            Str *dst = field == F_CTXT ? &pe.ctxt
                     : field == F_ID ? &pe.id
                     : field == F_PLURAL ? &pe.plural
                     : field == F_STR ? &pe.forms[form]
                                      : NULL;
            if (dst)
                parse_string(s, dst);
        }
        free(line);
    }
    if (field == F_STR)
        pending_commit(c, &pe, origin);
    pending_reset(&pe);
    return c;
}

Catalog *catalog_load(const char *path)
{
    size_t len = 0;
    char *text = file_slurp(path, &len);
    if (!text)
        return NULL;
    Catalog *c = catalog_parse(text, len, path);
    free(text);
    return c;
}

void catalog_free(Catalog *c)
{
    if (!c)
        return;
    for (int i = 0; i < c->cap; i++) {
        if (!c->slots[i].key)
            continue;
        free(c->slots[i].key);
        for (int k = 0; k < c->slots[i].nforms; k++)
            free(c->slots[i].forms[k]);
        free(c->slots[i].forms);
    }
    free(c->slots);
    free(c->plural);
    free(c->language);
    free(c->name);
    free(c);
}

const char *catalog_tr(const Catalog *c, const char *context, const char *msgid)
{
    if (!c || !msgid || !*msgid)
        return NULL;
    const Entry *e;
    if (context) {
        char *key = xasprintf("%s\004%s", context, msgid);
        e = table_get(c, key);
        free(key);
    } else {
        e = table_get(c, msgid);
    }
    return e && e->nforms ? e->forms[0] : NULL;
}

const char *catalog_trn(const Catalog *c, const char *singular, const char *plural, long n)
{
    const Entry *e = c && singular ? table_get(c, singular) : NULL;
    if (!e || !e->nforms)
        return NULL;
    int k = plural_index(c, n);
    return e->forms[CLAMP(k, 0, e->nforms - 1)];
}

const char *catalog_language(const Catalog *c)
{
    return c ? c->language : NULL;
}

const char *catalog_name(const Catalog *c)
{
    return c ? c->name : NULL;
}

int catalog_size(const Catalog *c)
{
    return c ? c->n : 0;
}

int catalog_rejected(const Catalog *c)
{
    return c ? c->rejected : 0;
}

const char *tr(const char *msgid)
{
    const char *t = catalog_tr(I.active, NULL, msgid);
    return t ? t : msgid;
}

const char *trn(const char *singular, const char *plural, long n)
{
    const char *t = catalog_trn(I.active, singular, plural, n);
    return t ? t : n == 1 ? singular : plural;
}

char *trnf(char *buf, size_t size, const char *singular, const char *plural, long n)
{
    const char *fmt = trn(singular, plural, n);
    const char *p = strchr(fmt, '%');
    while (p && p[1] == '%')
        p = strchr(p + 2, '%');
    if (p && strstr(fmt, "%ld"))
        snprintf(buf, size, fmt, n);
    else if (p)
        snprintf(buf, size, fmt, (int)n);
    else
        snprintf(buf, size, "%s", fmt);
    return buf;
}

const char *trc(const char *context, const char *msgid)
{
    const char *t = catalog_tr(I.active, context, msgid);
    return t ? t : msgid;
}

const char *i18n_user_dir(void)
{
    static char dir[PATH_MAX];
    if (!dir[0])
        snprintf(dir, sizeof dir, "%s/locale", dir_data());
    return dir;
}

static int find_lang(const char *code)
{
    for (int i = 0; i < I.langs.n; i++)
        if (!strcasecmp(I.langs.v[i].code, code))
            return i;
    return -1;
}

static void add_lang(const char *code, const char *name, const char *path, int builtin)
{
    int at = find_lang(code);
    if (at >= 0) {
        Language *l = &I.langs.v[at];
        if (path) {
            str_set(&l->path, path);
            l->builtin = builtin;
        }
        if (name && *name)
            str_set(&l->name, name);
        return;
    }
    Language l = { xstrdup(code), xstrdup(name && *name ? name : code), path ? xstrdup(path) : NULL, builtin };
    vec_push(&I.langs, l);
}

static void normalize(const char *in, char *out, size_t n)
{
    size_t k = 0;
    for (const char *p = in; *p && *p != '.' && *p != '@' && k + 1 < n; p++)
        out[k++] = *p == '-' ? '_' : *p;
    out[k] = 0;
}

static Catalog *builtin_catalog(int index)
{
    const char *data = kindc_catalog_data[index];
    char origin[64];
    snprintf(origin, sizeof origin, "<%s.po>", kindc_catalog_codes[index]);
    return catalog_parse(data, strlen(data), origin);
}

static void scan_user_dir(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l < 4 || strcmp(e->d_name + l - 3, ".po"))
            continue;
        char code[64];
        snprintf(code, sizeof code, "%.*s", (int)(l - 3), e->d_name);
        char *path = path_join(dir, e->d_name);
        Catalog *c = catalog_load(path);
        if (c) {
            add_lang(code, catalog_name(c), path, 0);
            catalog_free(c);
        }
        free(path);
    }
    closedir(d);
}

static void build_list(void)
{
    add_lang(SOURCE_LANG, SOURCE_NAME, NULL, 1);
    for (int i = 0; kindc_catalog_codes[i]; i++) {
        Catalog *c = builtin_catalog(i);
        add_lang(kindc_catalog_codes[i], catalog_name(c), NULL, 1);
        catalog_free(c);
    }
    const char *extra = getenv("KINDC_LOCALE_DIR");
    if (extra && *extra)
        scan_user_dir(extra);
    scan_user_dir(i18n_user_dir());
}

static int match_code(const char *want)
{
    char norm[64];
    normalize(want, norm, sizeof norm);
    if (!norm[0])
        return -1;
    int i = find_lang(norm);
    if (i >= 0)
        return i;
    char base[64];
    snprintf(base, sizeof base, "%s", norm);
    char *us = strchr(base, '_');
    if (us)
        *us = 0;
    i = find_lang(base);
    if (i >= 0)
        return i;
    for (int k = 0; k < I.langs.n; k++) {
        const char *c = I.langs.v[k].code;
        if (!strncasecmp(c, base, strlen(base)) && (c[strlen(base)] == '_' || !c[strlen(base)]))
            return k;
    }
    return -1;
}

const char *i18n_resolve(const char *preferred)
{
    if (!I.ready)
        i18n_init(NULL);
    const char *env = getenv("KINDC_LANG");
    const char *order[6] = { env, preferred, NULL, getenv("LC_ALL"), getenv("LC_MESSAGES"), getenv("LANG") };
    char language[256] = "";
    const char *lv = getenv("LANGUAGE");
    if (lv)
        snprintf(language, sizeof language, "%s", lv);
    for (int k = 0; k < 6; k++) {
        if (k == 2) {
            char *save = NULL;
            for (char *t = strtok_r(language, ":", &save); t; t = strtok_r(NULL, ":", &save)) {
                int i = match_code(t);
                if (i >= 0)
                    return I.langs.v[i].code;
            }
            continue;
        }
        const char *v = order[k];
        if (!v || !*v)
            continue;
        if (k >= 3 && (!strcmp(v, "C") || !strcmp(v, "POSIX") || !strncmp(v, "C.", 2)))
            return SOURCE_LANG;
        int i = match_code(v);
        if (i >= 0)
            return I.langs.v[i].code;
        if (k >= 3)
            break;
    }
    return SOURCE_LANG;
}

static Catalog *open_catalog(int i)
{
    Language *l = &I.langs.v[i];
    if (!strcmp(l->code, SOURCE_LANG) && !l->path)
        return NULL;
    if (l->path)
        return catalog_load(l->path);
    for (int k = 0; kindc_catalog_codes[k]; k++)
        if (!strcmp(kindc_catalog_codes[k], l->code))
            return builtin_catalog(k);
    return NULL;
}

int i18n_set(const char *code)
{
    if (!I.ready)
        i18n_init(NULL);
    const char *resolved = i18n_resolve(code);
    int i = find_lang(resolved);
    if (i < 0)
        return 0;
    if (I.current[0] && !strcmp(I.current, I.langs.v[i].code))
        return 1;
    Catalog *c = open_catalog(i);
    if (I.active)
        vec_push(&I.retired, I.active);
    I.active = c;
    snprintf(I.current, sizeof I.current, "%s", I.langs.v[i].code);
    return 1;
}

void i18n_init(const char *preferred)
{
    if (!I.ready) {
        I.ready = 1;
        build_list();
    }
    i18n_set(preferred);
}

void i18n_shutdown(void)
{
    catalog_free(I.active);
    I.active = NULL;
    for (int i = 0; i < I.retired.n; i++)
        catalog_free(I.retired.v[i]);
    vec_free(&I.retired);
    for (int i = 0; i < I.langs.n; i++) {
        free(I.langs.v[i].code);
        free(I.langs.v[i].name);
        free(I.langs.v[i].path);
    }
    vec_free(&I.langs);
    I.ready = 0;
    I.current[0] = 0;
}

void i18n_retire(Catalog *c)
{
    if (c)
        vec_push(&I.retired, c);
}

const char *i18n_current(void)
{
    return I.current[0] ? I.current : SOURCE_LANG;
}

int i18n_count(void)
{
    if (!I.ready)
        i18n_init(NULL);
    return I.langs.n;
}

const char *i18n_code(int i)
{
    return i >= 0 && i < I.langs.n ? I.langs.v[i].code : NULL;
}

const char *i18n_name(int i)
{
    return i >= 0 && i < I.langs.n ? I.langs.v[i].name : NULL;
}

const char *i18n_name_of(const char *code)
{
    int i = code ? find_lang(code) : -1;
    return i >= 0 ? I.langs.v[i].name : code;
}

const char *i18n_lookup_dirs(const char *root, const char *code, char *out, size_t n)
{
    char norm[64], base[64];
    normalize(code, norm, sizeof norm);
    snprintf(base, sizeof base, "%s", norm);
    char *us = strchr(base, '_');
    if (us)
        *us = 0;
    const char *tries[2] = { norm, base };
    for (int i = 0; i < 2; i++) {
        snprintf(out, n, "%s/locale/%s.po", root, tries[i]);
        if (path_is_file(out))
            return out;
    }
    return NULL;
}
