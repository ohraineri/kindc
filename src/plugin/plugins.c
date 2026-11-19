#include "plugin/plugins.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern const char kindc_plugin_header[];

static struct {
    VEC(Plugin *) list;
    VEC(PluginCommand) cmds;
    int activate;
    int emitting;
    int ready;
    char dir[PATH_MAX];
} P;

const char *plugins_dir(void)
{
    if (!P.dir[0])
        snprintf(P.dir, sizeof P.dir, "%s/plugins", dir_data());
    return P.dir;
}

static int valid_id(const char *id)
{
    if (str_empty(id) || strlen(id) > 64 || id[0] == '.')
        return 0;
    for (const char *c = id; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '_' || *c == '.'))
            return 0;
    return 1;
}

static void *open_lib(const char *file, const KindcPlugin **desc, char *err, size_t n)
{
    dlerror();
    void *h = dlopen(file, RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        const char *e = dlerror();
        snprintf(err, n, "%s", e ? e : _("could not be loaded"));
        return NULL;
    }
    void *sym = dlsym(h, KINDC_PLUGIN_SYMBOL);
    if (!sym) {
        snprintf(err, n, _("does not export %s() — use KINDC_PLUGIN(...)"), KINDC_PLUGIN_SYMBOL);
        dlclose(h);
        return NULL;
    }
    KindcPluginEntry entry;
    memcpy(&entry, &sym, sizeof entry);
    const KindcPlugin *d = entry();
    if (!d) {
        snprintf(err, n, _("%s() returned NULL"), KINDC_PLUGIN_SYMBOL);
        dlclose(h);
        return NULL;
    }
    if (d->api != KINDC_PLUGIN_API) {
        snprintf(err, n, _("built for API %d; this Kindc uses API %d"), d->api, KINDC_PLUGIN_API);
        dlclose(h);
        return NULL;
    }
    if (!valid_id(d->id)) {
        snprintf(err, n, _("invalid id (use lowercase letters, digits, - _ .)"));
        dlclose(h);
        return NULL;
    }
    *desc = d;
    return h;
}

static void copy_meta(Plugin *p, const KindcPlugin *d)
{
    str_set(&p->id, d->id);
    str_set(&p->name, !str_empty(d->name) ? d->name : d->id);
    str_set(&p->version, d->version);
    str_set(&p->author, d->author);
    str_set(&p->description, d->description);
}

static void drop_commands(Plugin *p)
{
    for (int i = P.cmds.n - 1; i >= 0; i--)
        if (P.cmds.v[i].owner == p) {
            free(P.cmds.v[i].label);
            vec_remove(&P.cmds, i);
        }
}

static void unload(Plugin *p)
{
    if (p->handle)
        dlclose(p->handle);
    p->handle = NULL;
    p->desc = NULL;
}

static int activate(Plugin *p)
{
    if (p->state == PLUGIN_ON)
        return 1;
    if (!p->handle) {
        p->handle = open_lib(p->file, &p->desc, p->error, sizeof p->error);
        if (!p->handle) {
            p->state = PLUGIN_INVALID;
            return 0;
        }
        copy_meta(p, p->desc);
    }
    p->gen++;
    p->state = PLUGIN_ON;
    p->error[0] = 0;
    if (p->desc->init && !p->desc->init(&p->host)) {
        drop_commands(p);
        p->gen++;
        p->state = PLUGIN_FAILED;
        snprintf(p->error, sizeof p->error, _("plugin initialization failed"));
        unload(p);
        return 0;
    }
    return 1;
}

static void deactivate(Plugin *p)
{
    if (p->state == PLUGIN_ON && p->desc && p->desc->shutdown)
        p->desc->shutdown(&p->host);
    drop_commands(p);
    p->gen++;
    unload(p);
    if (p->state == PLUGIN_ON)
        p->state = PLUGIN_OFF;
}

static void plugin_free(Plugin *p)
{
    free(p->file);
    free(p->root);
    free(p->id);
    free(p->name);
    free(p->version);
    free(p->author);
    free(p->description);
    free(p->data_dir);
    i18n_retire(p->catalog);
    free(p);
}

static void plugin_catalog(Plugin *p)
{
    const char *lang = i18n_current();
    if (p->catalog_lang[0] && !strcmp(p->catalog_lang, lang))
        return;
    i18n_retire(p->catalog);
    p->catalog = NULL;
    snprintf(p->catalog_lang, sizeof p->catalog_lang, "%s", lang);
    char path[PATH_MAX];
    if (p->root && path_is_dir(p->root) && i18n_lookup_dirs(p->root, lang, path, sizeof path))
        p->catalog = catalog_load(path);
}

const char *plugin_text(Plugin *p, const char *s)
{
    if (!p || !s)
        return s;
    plugin_catalog(p);
    const char *t = catalog_tr(p->catalog, NULL, s);
    return t ? t : s;
}

const char *plugin_text_n(Plugin *p, const char *singular, const char *plural, long n)
{
    const char *fallback = n == 1 ? singular : plural;
    if (!p || !singular || !plural)
        return fallback;
    plugin_catalog(p);
    const char *t = catalog_trn(p->catalog, singular, plural, n);
    return t ? t : fallback;
}

static Plugin *find_file(const char *file)
{
    for (int i = 0; i < P.list.n; i++)
        if (!strcmp(P.list.v[i]->file, file))
            return P.list.v[i];
    return NULL;
}

Plugin *plugins_find(const char *id)
{
    for (int i = 0; i < P.list.n; i++)
        if (P.list.v[i]->id && !strcmp(P.list.v[i]->id, id) && P.list.v[i]->state != PLUGIN_INVALID)
            return P.list.v[i];
    return NULL;
}

static Plugin *add_candidate(const char *file, const char *root, int removable)
{
    Plugin *p = xcalloc(1, sizeof *p);
    p->file = xstrdup(file);
    p->root = xstrdup(root);
    p->removable = removable;
    p->host = *plugin_host_template();
    p->host.priv = p;
    const KindcPlugin *d = NULL;
    void *h = open_lib(file, &d, p->error, sizeof p->error);
    if (!h) {
        p->state = PLUGIN_INVALID;
        p->id = path_stem(root);
        p->name = xstrdup(p->id);
        vec_push(&P.list, p);
        return p;
    }
    if (plugins_find(d->id)) {
        snprintf(p->error, sizeof p->error, _("another plugin already uses the id \"%s\""), d->id);
        copy_meta(p, d);
        dlclose(h);
        p->state = PLUGIN_INVALID;
        vec_push(&P.list, p);
        return p;
    }
    copy_meta(p, d);
    p->handle = h;
    p->desc = d;
    p->state = PLUGIN_OFF;
    vec_push(&P.list, p);
    if (P.activate && store_plugin_enabled(p->id) != 0)
        activate(p);
    else
        unload(p);
    return p;
}

static int cmp_names(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void scan_dir(const char *dir, int removable)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    StrVec names = { 0 };
    struct dirent *e;
    while ((e = readdir(d)))
        if (e->d_name[0] != '.')
            vec_push(&names, xstrdup(e->d_name));
    closedir(d);
    if (names.n > 1)
        qsort(names.v, (size_t)names.n, sizeof *names.v, cmp_names);
    for (int i = 0; i < names.n; i++) {
        char *full = path_join(dir, names.v[i]);
        if (path_is_dir(full)) {
            char *so = path_join(full, "plugin.so");
            if (path_is_file(so) && !find_file(so))
                add_candidate(so, full, removable);
            free(so);
        } else if (!strcmp(path_ext(full), ".so") && !find_file(full)) {
            add_candidate(full, full, removable);
        }
        free(full);
        free(names.v[i]);
    }
    vec_free(&names);
}

static void scan_all(void)
{
    path_mkdirs(plugins_dir());
    scan_dir(plugins_dir(), 1);
    const char *extra = getenv("KINDC_PLUGIN_PATH");
    if (!extra)
        return;
    char *copy = xstrdup(extra), *save = NULL;
    for (char *t = strtok_r(copy, ":", &save); t; t = strtok_r(NULL, ":", &save))
        if (*t && strcmp(t, plugins_dir()))
            scan_dir(t, 0);
    free(copy);
}

void plugins_init(int activate_enabled)
{
    P.activate = activate_enabled;
    P.ready = 1;
    scan_all();
}

void plugins_shutdown(void)
{
    for (int i = P.list.n - 1; i >= 0; i--) {
        deactivate(P.list.v[i]);
        plugin_free(P.list.v[i]);
    }
    vec_free(&P.list);
    vec_free(&P.cmds);
    P.ready = 0;
}

void plugins_rescan(void)
{
    int act = P.activate;
    plugins_shutdown();
    plugins_init(act);
}

void plugins_refresh(void)
{
    for (int i = P.list.n - 1; i >= 0; i--) {
        Plugin *p = P.list.v[i];
        if (path_is_file(p->file))
            continue;
        deactivate(p);
        plugin_free(p);
        vec_remove(&P.list, i);
    }
    scan_all();
}

int plugins_count(void)
{
    return P.list.n;
}

Plugin *plugins_at(int i)
{
    return i >= 0 && i < P.list.n ? P.list.v[i] : NULL;
}

int plugins_active_count(void)
{
    int n = 0;
    for (int i = 0; i < P.list.n; i++)
        n += P.list.v[i]->state == PLUGIN_ON;
    return n;
}

const char *plugins_state_label(const Plugin *p)
{
    switch (p->state) {
    case PLUGIN_ON: return _("Enabled");
    case PLUGIN_OFF: return _("Disabled");
    case PLUGIN_FAILED: return _("Failed");
    default: return _("Invalid");
    }
}

int plugins_alive(const Plugin *p, int gen)
{
    for (int i = 0; i < P.list.n; i++)
        if (P.list.v[i] == p)
            return p->state == PLUGIN_ON && p->gen == gen;
    return 0;
}

int plugins_set_enabled(Plugin *p, int on)
{
    if (!p || p->state == PLUGIN_INVALID)
        return 0;
    store_set_plugin_enabled(p->id, on);
    if (!on) {
        deactivate(p);
        p->state = PLUGIN_OFF;
        return 1;
    }
    if (p->state == PLUGIN_FAILED)
        p->state = PLUGIN_OFF;
    return activate(p);
}

static int inside_plugins_dir(const char *path)
{
    char base[PATH_MAX], real[PATH_MAX];
    if (!realpath(plugins_dir(), base) || !realpath(path, real))
        return 0;
    size_t n = strlen(base);
    return !strncmp(real, base, n) && real[n] == '/';
}

static int rm_tree(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0)
        return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode))
        return unlink(path);
    DIR *d = opendir(path);
    if (!d)
        return -1;
    struct dirent *e;
    int rc = 0;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        char *child = path_join(path, e->d_name);
        if (rm_tree(child) != 0)
            rc = -1;
        free(child);
    }
    closedir(d);
    return rmdir(path) == 0 ? rc : -1;
}

static void forget(Plugin *p)
{
    for (int i = 0; i < P.list.n; i++)
        if (P.list.v[i] == p) {
            vec_remove(&P.list, i);
            break;
        }
    plugin_free(p);
}

int plugins_remove(Plugin *p, char *err, size_t n)
{
    if (!p->removable || !inside_plugins_dir(p->root)) {
        snprintf(err, n, _("%s is outside the plugins folder; disable it or delete %s"), p->name, p->root);
        return 0;
    }
    deactivate(p);
    if (rm_tree(p->root) != 0) {
        snprintf(err, n, _("could not delete %s: %s"), p->root, strerror(errno));
        return 0;
    }
    if (p->state != PLUGIN_INVALID && p->id)
        store_plugin_forget(p->id);
    forget(p);
    return 1;
}

static int copy_file(const char *src, const char *dst, mode_t mode)
{
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.part", dst);
    FILE *in = fopen(src, "rb");
    if (!in)
        return -1;
    FILE *out = fopen(tmp, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    char buf[65536];
    size_t got;
    int rc = 0;
    while ((got = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, got, out) != got) {
            rc = -1;
            break;
        }
    if (ferror(in))
        rc = -1;
    fclose(in);
    if (fclose(out) != 0)
        rc = -1;
    if (rc == 0 && chmod(tmp, mode) == 0 && rename(tmp, dst) == 0)
        return 0;
    unlink(tmp);
    return -1;
}

static int copy_tree(const char *src, const char *dst)
{
    if (mkdir(dst, 0755) != 0 && errno != EEXIST)
        return -1;
    DIR *d = opendir(src);
    if (!d)
        return -1;
    struct dirent *e;
    int rc = 0;
    while ((e = readdir(d)) && rc == 0) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        char *a = path_join(src, e->d_name), *b = path_join(dst, e->d_name);
        struct stat st;
        if (lstat(a, &st) == 0) {
            if (S_ISDIR(st.st_mode))
                rc = copy_tree(a, b);
            else if (S_ISREG(st.st_mode))
                rc = copy_file(a, b, st.st_mode & 0777);
        }
        free(a);
        free(b);
    }
    closedir(d);
    return rc;
}

Plugin *plugins_install(const char *src, char *err, size_t n)
{
    char real[PATH_MAX];
    if (!realpath(src, real)) {
        snprintf(err, n, _("%s not found"), src);
        return NULL;
    }
    int is_dir = path_is_dir(real);
    char *file = is_dir ? path_join(real, "plugin.so") : xstrdup(real);
    if (!path_is_file(file)) {
        snprintf(err, n, is_dir ? _("the folder does not contain plugin.so") : _("%s is not a file"), real);
        free(file);
        return NULL;
    }
    if (!is_dir && strcmp(path_ext(file), ".so")) {
        snprintf(err, n, _("expected a .so file"));
        free(file);
        return NULL;
    }
    if (inside_plugins_dir(real)) {
        free(file);
        plugins_refresh();
        Plugin *p = NULL;
        for (int i = 0; i < P.list.n; i++)
            if (!strcmp(P.list.v[i]->root, real))
                p = P.list.v[i];
        if (p && p->state == PLUGIN_INVALID) {
            snprintf(err, n, "%s", p->error);
            return NULL;
        }
        if (p && p->state != PLUGIN_ON)
            plugins_set_enabled(p, 1);
        return p;
    }
    const KindcPlugin *d = NULL;
    void *h = open_lib(file, &d, err, n);
    free(file);
    if (!h)
        return NULL;
    char *id = xstrdup(d->id);
    dlclose(h);
    Plugin *old = plugins_find(id);
    if (old && !old->removable) {
        snprintf(err, n, _("%s is already installed in %s"), id, old->root);
        free(id);
        return NULL;
    }
    if (old) {
        deactivate(old);
        rm_tree(old->root);
        forget(old);
    }
    path_mkdirs(plugins_dir());
    char dest[PATH_MAX];
    snprintf(dest, sizeof dest, "%s/%s%s", plugins_dir(), id, is_dir ? "" : ".so");
    rm_tree(dest);
    if ((is_dir ? copy_tree(real, dest) : copy_file(real, dest, 0755)) != 0) {
        snprintf(err, n, _("could not copy to %s: %s"), dest, strerror(errno));
        rm_tree(dest);
        free(id);
        return NULL;
    }
    store_set_plugin_enabled(id, 1);
    char *so = is_dir ? path_join(dest, "plugin.so") : xstrdup(dest);
    Plugin *p = add_candidate(so, dest, 1);
    free(so);
    free(id);
    if (p->state == PLUGIN_INVALID || p->state == PLUGIN_FAILED) {
        snprintf(err, n, "%s", p->error);
        return p->state == PLUGIN_FAILED ? p : NULL;
    }
    return p;
}

int plugins_add_command(Plugin *p, const char *label, int scopes, KindcCommandFn fn, void *user)
{
    if (!p || p->state != PLUGIN_ON || str_empty(label) || !fn || !(scopes & 7))
        return 0;
    PluginCommand c = { p, xstrdup(label), scopes & 7, fn, user };
    vec_push(&P.cmds, c);
    return 1;
}

int plugins_command_count(int scope)
{
    int n = 0;
    for (int i = 0; i < P.cmds.n; i++)
        n += (P.cmds.v[i].scopes & scope) && P.cmds.v[i].owner->state == PLUGIN_ON;
    return n;
}

PluginCommand *plugins_command_at(int scope, int i)
{
    for (int k = 0; k < P.cmds.n; k++)
        if ((P.cmds.v[k].scopes & scope) && P.cmds.v[k].owner->state == PLUGIN_ON && i-- == 0)
            return &P.cmds.v[k];
    return NULL;
}

void plugins_run_command(PluginCommand *c, const char *selection)
{
    if (!c || c->owner->state != PLUGIN_ON)
        return;
    Plugin *owner = c->owner;
    KindcCommandFn fn = c->fn;
    void *user = c->user;
    fn(&owner->host, user, selection);
}

void plugins_fill_book(const BookRec *b, KindcBook *out)
{
    memset(out, 0, sizeof *out);
    if (!b)
        return;
    out->path = b->path;
    out->title = b->title ? b->title : path_base(b->path);
    out->author = b->author ? b->author : "";
    out->format = b->format ? b->format : "";
    out->page = b->page + 1;
    out->pages = b->pages;
    out->progress = b->progress;
    out->finished = b->finished;
    out->rating = b->rating;
    out->seconds_read = b->seconds;
    out->last_opened = b->opened;
}

void plugins_emit(KindcEventType type, const BookRec *book, int page, const char *text, const char *note)
{
    if (!P.ready || P.emitting || !P.list.n)
        return;
    KindcBook kb;
    plugins_fill_book(book, &kb);
    KindcEvent ev = { type, book ? &kb : NULL, page, text, note };
    P.emitting = 1;
    for (int i = 0; i < P.list.n; i++) {
        Plugin *p = P.list.v[i];
        if (p->state == PLUGIN_ON && p->desc && p->desc->on_event)
            p->desc->on_event(&p->host, &ev);
    }
    P.emitting = 0;
}

static char *replace_all(const char *s, const char *a, const char *b)
{
    Str out = { 0 };
    size_t la = strlen(a);
    for (const char *hit; (hit = strstr(s, a)); s = hit + la) {
        str_putn(&out, s, (size_t)(hit - s));
        str_puts(&out, b);
    }
    str_puts(&out, s);
    return str_take(&out);
}

static const char TEMPLATE_C[] =
    "#include \"kindc_plugin.h\"\n"
    "\n"
    "#include <stdio.h>\n"
    "\n"
    "static void hello(const KindcHost *h, void *user, const char *selection)\n"
    "{\n"
    "    (void)user;\n"
    "    (void)selection;\n"
    "    KindcBook book;\n"
    "    char msg[512];\n"
    "    if (h->current_book(h, &book))\n"
    "        snprintf(msg, sizeof msg, \"Hello! Page %d of %d of %s.\", book.page, book.pages, book.title);\n"
    "    else\n"
    "        snprintf(msg, sizeof msg, \"Hello from the @NAME@ plugin!\");\n"
    "    h->toast(h, msg);\n"
    "}\n"
    "\n"
    "static void on_event(const KindcHost *h, const KindcEvent *ev)\n"
    "{\n"
    "    if (ev->type == KINDC_EVENT_BOOK_FINISHED && ev->book) {\n"
    "        char msg[512];\n"
    "        snprintf(msg, sizeof msg, \"Congratulations on finishing %s!\", ev->book->title);\n"
    "        h->toast(h, msg);\n"
    "    }\n"
    "}\n"
    "\n"
    "static int init(const KindcHost *h)\n"
    "{\n"
    "    h->add_command(h, \"Say hello\", KINDC_SCOPE_LIBRARY | KINDC_SCOPE_READER, hello, NULL);\n"
    "    return 1;\n"
    "}\n"
    "\n"
    "static const KindcPlugin plugin = {\n"
    "    .api = KINDC_PLUGIN_API,\n"
    "    .id = \"@ID@\",\n"
    "    .name = \"@NAME@\",\n"
    "    .version = \"0.1.0\",\n"
    "    .author = \"\",\n"
    "    .description = \"Describe what the plugin does here.\",\n"
    "    .init = init,\n"
    "    .on_event = on_event,\n"
    "};\n"
    "\n"
    "KINDC_PLUGIN(plugin)\n";

static const char TEMPLATE_MK[] =
    "NAME    := @ID@\n"
    "CC      ?= cc\n"
    "CFLAGS  ?= -O2 -Wall -Wextra\n"
    "PLUGINS ?= $(or $(XDG_DATA_HOME),$(HOME)/.local/share)/kindc/plugins\n"
    "\n"
    "$(NAME).so: plugin.c kindc_plugin.h\n"
    "\t$(CC) $(CFLAGS) -fPIC -shared -o $@ plugin.c\n"
    "\n"
    "install: $(NAME).so\n"
    "\tinstall -Dm755 $(NAME).so $(PLUGINS)/$(NAME).so\n"
    "\n"
    "uninstall:\n"
    "\trm -f $(PLUGINS)/$(NAME).so\n"
    "\n"
    "clean:\n"
    "\trm -f $(NAME).so\n"
    "\n"
    ".PHONY: install uninstall clean\n";

static int write_text(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (!f)
        return -1;
    fputs(text, f);
    return fclose(f);
}

int plugins_scaffold(const char *name, const char *parent, char *out, size_t n)
{
    char id[65];
    size_t k = 0;
    for (const char *c = name; *c && k < sizeof id - 1; c++) {
        char ch = *c >= 'A' && *c <= 'Z' ? (char)(*c - 'A' + 'a') : *c;
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')
            id[k++] = ch;
        else if ((ch == ' ' || ch == '.') && k && id[k - 1] != '-')
            id[k++] = '-';
    }
    while (k && id[k - 1] == '-')
        k--;
    id[k] = 0;
    if (!valid_id(id)) {
        snprintf(out, n, _("invalid name: use unaccented letters, digits and hyphens"));
        return 0;
    }
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s/%s", parent, id);
    if (path_is_dir(dir) || path_is_file(dir)) {
        snprintf(out, n, _("%s already exists"), dir);
        return 0;
    }
    if (!path_mkdirs(dir)) {
        snprintf(out, n, _("could not create %s"), dir);
        return 0;
    }
    char *q = replace_all(name, "\\", "");
    char *safe = replace_all(q, "\"", "");
    char *c = replace_all(TEMPLATE_C, "@ID@", id);
    char *c2 = replace_all(c, "@NAME@", safe);
    free(q);
    free(safe);
    char *mk = replace_all(TEMPLATE_MK, "@ID@", id);
    char *ph = path_join(dir, "kindc_plugin.h"), *pc = path_join(dir, "plugin.c"), *pm = path_join(dir, "Makefile");
    int ok = write_text(ph, kindc_plugin_header) == 0 && write_text(pc, c2) == 0 && write_text(pm, mk) == 0;
    free(c);
    free(c2);
    free(mk);
    free(ph);
    free(pc);
    free(pm);
    snprintf(out, n, ok ? "%s" : _("failed to write to %s"), dir);
    return ok;
}
