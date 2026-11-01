#include "dict.h"
#include "util.h"

#include <dirent.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <zlib.h>

typedef struct {
    const char *word;
    uint64_t offset;
    uint32_t size;
} IdxEntry;

typedef struct {
    char *name;
    char *types;
    char *idx_data;
    IdxEntry *entries;
    int count;
    char *dict_path;
    int dz;
    unsigned char *whole;
    size_t whole_len;
    long data_start;
    int chlen;
    int chcnt;
    long *chunk_off;
} Dictionary;

static VEC(Dictionary) dicts;
static int loaded;

const char *dict_user_dir(void)
{
    static char buf[PATH_MAX];
    if (!buf[0]) {
        snprintf(buf, sizeof buf, "%s/dict", dir_data());
        path_mkdirs(buf);
    }
    return buf;
}

static uint32_t be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static char *read_gz(const char *path, size_t *len)
{
    gzFile g = gzopen(path, "rb");
    if (!g)
        return NULL;
    Str b = { 0 };
    char chunk[65536];
    int r;
    while ((r = gzread(g, chunk, sizeof chunk)) > 0)
        str_putn(&b, chunk, (size_t)r);
    gzclose(g);
    *len = b.n;
    return str_take(&b);
}

static char *with_ext(const char *base, const char *ext)
{
    return xasprintf("%s%s", base, ext);
}

static int ascii_casecmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        int ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z')
            ca += 32;
        if (cb >= 'A' && cb <= 'Z')
            cb += 32;
        if (ca != cb || !ca)
            return ca - cb;
    }
}

static int parse_dictzip(Dictionary *d)
{
    FILE *f = fopen(d->dict_path, "rb");
    if (!f)
        return 0;
    unsigned char h[10];
    int ok = 0;
    if (fread(h, 1, 10, f) != 10 || h[0] != 0x1f || h[1] != 0x8b || !(h[3] & 4))
        goto done;
    unsigned char xl[2];
    if (fread(xl, 1, 2, f) != 2)
        goto done;
    int xlen = xl[0] | (xl[1] << 8);
    unsigned char *extra = xmalloc((size_t)xlen);
    if (fread(extra, 1, (size_t)xlen, f) != (size_t)xlen) {
        free(extra);
        goto done;
    }
    for (int p = 0; p + 4 <= xlen;) {
        int sl = extra[p + 2] | (extra[p + 3] << 8);
        if (extra[p] == 'R' && extra[p + 1] == 'A' && p + 4 + sl <= xlen && sl >= 6) {
            unsigned char *ra = extra + p + 4;
            d->chlen = ra[2] | (ra[3] << 8);
            d->chcnt = ra[4] | (ra[5] << 8);
            if (6 + d->chcnt * 2 <= sl) {
                d->chunk_off = xmalloc((size_t)(d->chcnt + 1) * sizeof *d->chunk_off);
                long off = 0;
                for (int i = 0; i < d->chcnt; i++) {
                    d->chunk_off[i] = off;
                    off += ra[6 + i * 2] | (ra[7 + i * 2] << 8);
                }
                d->chunk_off[d->chcnt] = off;
                ok = 1;
            }
            break;
        }
        p += 4 + sl;
    }
    free(extra);
    if (!ok)
        goto done;
    if (h[3] & 8)
        while (fgetc(f) > 0)
            ;
    if (h[3] & 16)
        while (fgetc(f) > 0)
            ;
    if (h[3] & 2)
        fseek(f, 2, SEEK_CUR);
    d->data_start = ftell(f);
done:
    fclose(f);
    return ok;
}

static int inflate_chunk(Dictionary *d, int i, unsigned char *out)
{
    long clen = d->chunk_off[i + 1] - d->chunk_off[i];
    FILE *f = fopen(d->dict_path, "rb");
    if (!f)
        return -1;
    unsigned char *in = xmalloc((size_t)clen);
    int got = fseek(f, d->data_start + d->chunk_off[i], SEEK_SET) == 0 && fread(in, 1, (size_t)clen, f) == (size_t)clen;
    fclose(f);
    if (!got) {
        free(in);
        return -1;
    }
    z_stream zs = { 0 };
    int produced = -1;
    if (inflateInit2(&zs, -15) == Z_OK) {
        zs.next_in = in;
        zs.avail_in = (uInt)clen;
        zs.next_out = out;
        zs.avail_out = (uInt)d->chlen;
        int r = inflate(&zs, Z_SYNC_FLUSH);
        if (r == Z_OK || r == Z_STREAM_END || r == Z_BUF_ERROR)
            produced = (int)(d->chlen - zs.avail_out);
        inflateEnd(&zs);
    }
    free(in);
    return produced;
}

static unsigned char *read_data(Dictionary *d, uint64_t off, uint32_t size)
{
    unsigned char *out = xmalloc((size_t)size + 1);
    out[size] = 0;
    if (d->whole) {
        if (off + size > d->whole_len) {
            free(out);
            return NULL;
        }
        memcpy(out, d->whole + off, size);
        return out;
    }
    if (!d->dz) {
        FILE *f = fopen(d->dict_path, "rb");
        int ok = f && fseek(f, (long)off, SEEK_SET) == 0 && fread(out, 1, size, f) == size;
        if (f)
            fclose(f);
        if (!ok) {
            free(out);
            return NULL;
        }
        return out;
    }
    unsigned char *buf = xmalloc((size_t)d->chlen);
    uint32_t done = 0;
    while (done < size) {
        uint64_t pos = off + done;
        int ci = (int)(pos / (uint64_t)d->chlen);
        int co = (int)(pos % (uint64_t)d->chlen);
        if (ci >= d->chcnt)
            break;
        int n = inflate_chunk(d, ci, buf);
        if (n <= co)
            break;
        uint32_t take = (uint32_t)MIN((uint32_t)(n - co), size - done);
        memcpy(out + done, buf + co, take);
        done += take;
    }
    free(buf);
    if (done < size) {
        free(out);
        return NULL;
    }
    return out;
}

static int load_one(const char *ifo)
{
    size_t len;
    char *text = file_slurp(ifo, &len);
    if (!text)
        return 0;
    if (strncmp(text, "StarDict's dict ifo file", 24) != 0) {
        free(text);
        return 0;
    }
    Dictionary d = { 0 };
    int bits = 32;
    char *save = NULL;
    for (char *ln = strtok_r(text, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
        ln[strcspn(ln, "\r")] = 0;
        char *eq = strchr(ln, '=');
        if (!eq)
            continue;
        *eq = 0;
        if (!strcmp(ln, "bookname"))
            d.name = xstrdup(eq + 1);
        else if (!strcmp(ln, "sametypesequence"))
            d.types = xstrdup(eq + 1);
        else if (!strcmp(ln, "idxoffsetbits"))
            bits = atoi(eq + 1);
    }
    free(text);

    char base[PATH_MAX];
    snprintf(base, sizeof base, "%.*s", (int)(strlen(ifo) - 4), ifo);
    char *idx = with_ext(base, ".idx");
    char *idxgz = with_ext(base, ".idx.gz");
    size_t ilen = 0;
    d.idx_data = path_is_file(idx) ? file_slurp(idx, &ilen) : path_is_file(idxgz) ? read_gz(idxgz, &ilen) : NULL;
    free(idx);
    free(idxgz);

    char *dict = with_ext(base, ".dict");
    char *dictdz = with_ext(base, ".dict.dz");
    if (path_is_file(dict)) {
        d.dict_path = dict;
        free(dictdz);
    } else if (path_is_file(dictdz)) {
        d.dict_path = dictdz;
        d.dz = 1;
        free(dict);
    } else {
        free(dict);
        free(dictdz);
    }

    if (!d.idx_data || !d.dict_path) {
        free(d.idx_data);
        free(d.dict_path);
        free(d.name);
        free(d.types);
        return 0;
    }
    if (d.dz && !parse_dictzip(&d)) {
        d.whole = (unsigned char *)read_gz(d.dict_path, &d.whole_len);
        if (!d.whole) {
            free(d.idx_data);
            free(d.dict_path);
            free(d.name);
            free(d.types);
            return 0;
        }
    }

    VEC(IdxEntry) e = { 0 };
    size_t osz = bits == 64 ? 8 : 4;
    for (size_t p = 0; p < ilen;) {
        const char *w = d.idx_data + p;
        size_t wl = strnlen(w, ilen - p);
        if (p + wl + 1 + osz + 4 > ilen)
            break;
        const unsigned char *q = (const unsigned char *)w + wl + 1;
        uint64_t off = osz == 8 ? ((uint64_t)be32(q) << 32) | be32(q + 4) : be32(q);
        IdxEntry ie = { w, off, be32(q + osz) };
        vec_push(&e, ie);
        p += wl + 1 + osz + 4;
    }
    d.entries = e.v;
    d.count = e.n;
    if (!d.name)
        d.name = path_stem(ifo);
    vec_push(&dicts, d);
    return 1;
}

static void scan_dir(const char *dir, int depth)
{
    DIR *dp = opendir(dir);
    if (!dp)
        return;
    StrVec names = { 0 };
    struct dirent *de;
    while ((de = readdir(dp)))
        if (de->d_name[0] != '.')
            vec_push(&names, xstrdup(de->d_name));
    closedir(dp);
    for (int i = 0; i < names.n; i++) {
        char *p = path_join(dir, names.v[i]);
        if (path_is_dir(p)) {
            if (depth > 0)
                scan_dir(p, depth - 1);
        } else if (!strcasecmp(path_ext(p), ".ifo")) {
            load_one(p);
        }
        free(p);
        free(names.v[i]);
    }
    vec_free(&names);
}

int dict_load(void)
{
    if (loaded)
        return dicts.n;
    loaded = 1;
    const char *home = getenv("HOME");
    char buf[PATH_MAX];
    scan_dir(dict_user_dir(), 2);
    if (home) {
        snprintf(buf, sizeof buf, "%s/.stardict/dic", home);
        scan_dir(buf, 2);
    }
    const char *env = getenv("KINDC_DICT");
    if (env)
        scan_dir(env, 2);
    scan_dir("/usr/share/stardict/dic", 2);
    return dicts.n;
}

void dict_unload(void)
{
    for (int i = 0; i < dicts.n; i++) {
        Dictionary *d = &dicts.v[i];
        free(d->name);
        free(d->types);
        free(d->idx_data);
        free(d->entries);
        free(d->dict_path);
        free(d->whole);
        free(d->chunk_off);
    }
    vec_free(&dicts);
    loaded = 0;
}

int dict_count(void)
{
    return dicts.n;
}

const char *dict_name(int i)
{
    return i >= 0 && i < dicts.n ? dicts.v[i].name : "";
}

static int find(const Dictionary *d, const char *w)
{
    int lo = 0, hi = d->count;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (ascii_casecmp(d->entries[mid].word, w) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    int best = -1;
    for (int i = lo; i < d->count && ascii_casecmp(d->entries[i].word, w) == 0; i++) {
        if (!strcmp(d->entries[i].word, w))
            return i;
        if (best < 0)
            best = i;
    }
    return best;
}

static void put_entity(Str *b, const char **pp)
{
    const char *p = *pp;
    static const struct { const char *name; const char *out; } ents[] = {
        { "&lt;", "<" }, { "&gt;", ">" }, { "&amp;", "&" }, { "&quot;", "\"" }, { "&apos;", "'" }, { "&nbsp;", " " },
    };
    for (int i = 0; i < COUNTOF(ents); i++) {
        size_t n = strlen(ents[i].name);
        if (!strncmp(p, ents[i].name, n)) {
            str_puts(b, ents[i].out);
            *pp = p + n;
            return;
        }
    }
    if (p[1] == '#') {
        char *end;
        long cp = p[2] == 'x' || p[2] == 'X' ? strtol(p + 3, &end, 16) : strtol(p + 2, &end, 10);
        if (*end == ';' && cp > 0 && cp < 0x110000) {
            char enc[4];
            str_putn(b, enc, (size_t)utf8_encode(enc, (int)cp));
            *pp = end + 1;
            return;
        }
    }
    str_putc(b, '&');
    *pp = p + 1;
}

static void strip_markup(Str *b, const char *s, size_t n)
{
    const char *end = s + n;
    for (const char *p = s; p < end && *p;) {
        if (*p == '<') {
            const char *q = memchr(p, '>', (size_t)(end - p));
            if (!q)
                break;
            size_t tl = (size_t)(q - p);
            if ((tl >= 3 && !strncasecmp(p, "<br", 3)) || (tl >= 3 && !strncasecmp(p, "</p", 3)) ||
                (tl >= 4 && !strncasecmp(p, "</li", 4)) || (tl >= 4 && !strncasecmp(p, "</div", 5)))
                str_putc(b, '\n');
            p = q + 1;
        } else if (*p == '&') {
            put_entity(b, &p);
        } else {
            str_putc(b, *p++);
        }
    }
}

static void render_item(Str *b, char type, const char *s, size_t n)
{
    if (b->n && b->s[b->n - 1] != '\n')
        str_putc(b, '\n');
    if (type == 't') {
        str_puts(b, "/");
        str_putn(b, s, strnlen(s, n));
        str_puts(b, "/\n");
    } else if (type == 'h' || type == 'g' || type == 'x' || type == 'k' || type == 'w') {
        strip_markup(b, s, n);
    } else if (type >= 'a' && type <= 'z') {
        str_putn(b, s, strnlen(s, n));
    }
}

static char *render(const Dictionary *d, const unsigned char *data, uint32_t size)
{
    Str b = { 0 };
    const char *p = (const char *)data, *end = p + size;
    if (d->types && *d->types) {
        size_t nt = strlen(d->types);
        for (size_t i = 0; i < nt && p < end; i++) {
            char t = d->types[i];
            int last = i == nt - 1;
            if (t >= 'a' && t <= 'z') {
                size_t len = last ? (size_t)(end - p) : strnlen(p, (size_t)(end - p));
                render_item(&b, t, p, len);
                p += len + 1;
            } else {
                size_t len = last ? (size_t)(end - p) : (p + 4 <= end ? be32((const unsigned char *)p) : 0);
                p += last ? len : len + 4;
            }
        }
    } else {
        while (p < end) {
            char t = *p++;
            if (t >= 'a' && t <= 'z') {
                size_t len = strnlen(p, (size_t)(end - p));
                render_item(&b, t, p, len);
                p += len + 1;
            } else {
                if (p + 4 > end)
                    break;
                p += 4 + be32((const unsigned char *)p);
            }
        }
    }
    char *s = str_take(&b);
    char *w = s;
    int nl = 0;
    for (char *r = s; *r; r++) {
        if (*r == '\r')
            continue;
        if (*r == '\n') {
            if (++nl > 2)
                continue;
        } else {
            nl = 0;
        }
        *w++ = *r;
    }
    *w = 0;
    while (w > s && (w[-1] == '\n' || w[-1] == ' '))
        *--w = 0;
    return s;
}

static char *lower_utf8(const char *s)
{
    Str b = { 0 };
    while (*s) {
        int cp;
        int k = utf8_decode(s, &cp);
        if (k <= 0)
            break;
        if ((cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7))
            cp += 32;
        char enc[4];
        str_putn(&b, enc, (size_t)utf8_encode(enc, cp));
        s += k;
    }
    return str_take(&b);
}

static int ends_with(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a > b + 1 && !strcmp(s + a - b, suf);
}

static void add_variant(StrVec *v, char *w)
{
    for (int i = 0; i < v->n; i++) {
        if (!strcmp(v->v[i], w)) {
            free(w);
            return;
        }
    }
    vec_push(v, w);
}

static void add_stem(StrVec *v, const char *w, const char *suf, const char *rep)
{
    if (!ends_with(w, suf))
        return;
    size_t n = strlen(w) - strlen(suf);
    add_variant(v, xasprintf("%.*s%s", (int)n, w, rep));
}

int dict_lookup(const char *word, DictEntry *out)
{
    memset(out, 0, sizeof *out);
    dict_load();
    if (!dicts.n)
        return 0;
    char *clean = trim_word(word);
    if (!*clean) {
        free(clean);
        return 0;
    }
    StrVec cand = { 0 };
    add_variant(&cand, xstrdup(clean));
    char *low = lower_utf8(clean);
    add_variant(&cand, xstrdup(low));
    static const char *rules[][2] = {
        { "'s", "" }, { "ies", "y" }, { "es", "" }, { "s", "" }, { "ing", "" }, { "ing", "e" },
        { "ed", "" }, { "ed", "e" }, { "ly", "" }, { "er", "" }, { "est", "" },
        { "ões", "ão" }, { "ães", "ão" }, { "ais", "al" }, { "éis", "el" }, { "óis", "ol" }, { "ns", "m" },
        { "as", "o" }, { "a", "o" }, { "inho", "o" }, { "inha", "a" }, { "íssimo", "o" },
        { "ando", "ar" }, { "endo", "er" }, { "indo", "ir" }, { "ado", "ar" }, { "ido", "er" }, { "ido", "ir" },
        { "ou", "ar" }, { "eu", "er" }, { "iu", "ir" }, { "am", "ar" }, { "em", "er" },
    };
    for (int i = 0; i < COUNTOF(rules); i++)
        add_stem(&cand, low, rules[i][0], rules[i][1]);
    free(low);

    int found = 0;
    for (int c = 0; c < cand.n && !found; c++) {
        for (int i = 0; i < dicts.n && !found; i++) {
            Dictionary *d = &dicts.v[i];
            int k = find(d, cand.v[c]);
            if (k < 0)
                continue;
            unsigned char *data = read_data(d, d->entries[k].offset, d->entries[k].size);
            if (!data)
                continue;
            out->dictionary = xstrdup(d->name);
            out->headword = xstrdup(d->entries[k].word);
            out->definition = render(d, data, d->entries[k].size);
            free(data);
            found = 1;
        }
    }
    for (int i = 0; i < cand.n; i++)
        free(cand.v[i]);
    vec_free(&cand);
    free(clean);
    return found;
}

void dict_entry_free(DictEntry *e)
{
    free(e->dictionary);
    free(e->headword);
    free(e->definition);
    memset(e, 0, sizeof *e);
}
