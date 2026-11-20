#include "plugin/plugins.h"
#include "views/views.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROMPT_SLOTS 16

typedef struct {
    Plugin *owner;
    int gen;
    KindcInputFn fn;
    void *user;
} PromptSlot;

static PromptSlot prompts[PROMPT_SLOTS];
static int prompt_next;

static Plugin *self(const KindcHost *h)
{
    return h ? (Plugin *)h->priv : NULL;
}

static int usable(const KindcHost *h)
{
    Plugin *p = self(h);
    return p && p->state == PLUGIN_ON;
}

static void h_toast(const KindcHost *h, const char *message)
{
    if (usable(h) && message) {
        gfx_toast("%s", message);
        app.dirty = 1;
    }
}

static void h_show_text(const KindcHost *h, const char *title, const char *body)
{
    if (usable(h))
        text_open(title ? title : self(h)->name, self(h)->name, body ? body : "");
}

static void prompt_done(void *ctx, const char *text)
{
    PromptSlot *s = ctx;
    if (s->owner && plugins_alive(s->owner, s->gen))
        s->fn(&s->owner->host, s->user, text);
    memset(s, 0, sizeof *s);
}

static void h_prompt(const KindcHost *h, const char *title, const char *hint, const char *initial, KindcInputFn fn,
                     void *user)
{
    if (!usable(h) || !fn)
        return;
    PromptSlot *s = &prompts[prompt_next];
    prompt_next = (prompt_next + 1) % PROMPT_SLOTS;
    *s = (PromptSlot){ self(h), self(h)->gen, fn, user };
    input_open(title ? title : self(h)->name, hint ? hint : "", initial ? initial : "", INPUT_TEXT, prompt_done, s);
}

static int h_add_command(const KindcHost *h, const char *label, int scopes, KindcCommandFn fn, void *user)
{
    return plugins_add_command(self(h), label, scopes, fn, user);
}

static int h_current_book(const KindcHost *h, KindcBook *out)
{
    const BookRec *b = reader_book();
    if (!usable(h) || !b || !out)
        return 0;
    plugins_fill_book(b, out);
    out->page = reader_current_page() + 1;
    return 1;
}

static const BookRec *visible_book(int index)
{
    for (int i = 0; i < db.books.n; i++)
        if (!db.books.v[i]->hidden && index-- == 0)
            return db.books.v[i];
    return NULL;
}

static int h_book_count(const KindcHost *h)
{
    int n = 0;
    for (int i = 0; i < db.books.n; i++)
        n += !db.books.v[i]->hidden;
    return usable(h) ? n : 0;
}

static int h_book_at(const KindcHost *h, int index, KindcBook *out)
{
    const BookRec *b = visible_book(index);
    if (!usable(h) || !b || !out)
        return 0;
    plugins_fill_book(b, out);
    return 1;
}

static int h_annotation_count(const KindcHost *h, const char *path)
{
    BookRec *b = path ? store_book(path, 0) : NULL;
    return usable(h) && b ? b->ann.n : 0;
}

static int h_annotation_at(const KindcHost *h, const char *path, int index, KindcAnnotation *out)
{
    BookRec *b = path ? store_book(path, 0) : NULL;
    if (!usable(h) || !b || !out || index < 0 || index >= b->ann.n)
        return 0;
    const Annot *a = &b->ann.v[index];
    out->kind = (KindcAnnKind)a->kind;
    out->color = a->color;
    out->page = a->page + 1;
    out->created = a->created;
    out->text = a->text ? a->text : "";
    out->note = a->note ? a->note : "";
    return 1;
}

static char *h_page_text(const KindcHost *h, int page)
{
    return usable(h) ? reader_page_text(page - 1) : NULL;
}

static void h_free_text(const KindcHost *h, char *text)
{
    free(text);
}

static int h_go_to_page(const KindcHost *h, int page)
{
    return usable(h) && reader_jump(page - 1);
}

static int h_open_url(const KindcHost *h, const char *url)
{
    return usable(h) && url && SDL_OpenURL(url) == 0;
}

static const char *h_config_get(const KindcHost *h, const char *key)
{
    Plugin *p = self(h);
    return p && p->id && key ? store_plugin_get(p->id, key) : NULL;
}

static void h_config_set(const KindcHost *h, const char *key, const char *value)
{
    Plugin *p = self(h);
    if (p && p->id && !str_empty(key))
        store_plugin_set(p->id, key, value);
}

static const char *h_data_dir(const KindcHost *h)
{
    Plugin *p = self(h);
    if (!p || !p->id)
        return NULL;
    if (!p->data_dir) {
        p->data_dir = xasprintf("%s/plugin-data/%s", dir_data(), p->id);
        path_mkdirs(p->data_dir);
    }
    return p->data_dir;
}

static void h_log(const KindcHost *h, const char *message)
{
    Plugin *p = self(h);
    fprintf(stderr, "kindc [%s] %s\n", p && p->id ? p->id : "?", message ? message : "");
}

static const char *h_tr(const KindcHost *h, const char *msgid)
{
    return plugin_text(self(h), msgid);
}

static const char *h_trn(const KindcHost *h, const char *singular, const char *plural, long n)
{
    return plugin_text_n(self(h), singular, plural, n);
}

static const char *h_language(const KindcHost *h)
{
    (void)h;
    return i18n_current();
}

static const KindcHost TEMPLATE = {
    .api = KINDC_PLUGIN_API,
    .app_version = KINDC_VERSION,
    .toast = h_toast,
    .show_text = h_show_text,
    .prompt = h_prompt,
    .add_command = h_add_command,
    .current_book = h_current_book,
    .book_count = h_book_count,
    .book_at = h_book_at,
    .annotation_count = h_annotation_count,
    .annotation_at = h_annotation_at,
    .page_text = h_page_text,
    .free_text = h_free_text,
    .go_to_page = h_go_to_page,
    .open_url = h_open_url,
    .config_get = h_config_get,
    .config_set = h_config_set,
    .data_dir = h_data_dir,
    .log = h_log,
    .tr = h_tr,
    .trn = h_trn,
    .language = h_language,
};

const KindcHost *plugin_host_template(void)
{
    return &TEMPLATE;
}
