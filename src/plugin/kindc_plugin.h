#ifndef KINDC_PLUGIN_H
#define KINDC_PLUGIN_H

#ifdef __cplusplus
extern "C" {
#endif

#define KINDC_PLUGIN_API 1
#define KINDC_PLUGIN_SYMBOL "kindc_plugin"

#if defined(__GNUC__)
#define KINDC_EXPORT __attribute__((visibility("default")))
#else
#define KINDC_EXPORT
#endif

typedef enum {
    KINDC_EVENT_BOOK_OPEN = 1,
    KINDC_EVENT_BOOK_CLOSE,
    KINDC_EVENT_PAGE,
    KINDC_EVENT_HIGHLIGHT,
    KINDC_EVENT_NOTE,
    KINDC_EVENT_BOOK_FINISHED,
    KINDC_EVENT_LOOKUP
} KindcEventType;

typedef enum {
    KINDC_SCOPE_LIBRARY = 1,
    KINDC_SCOPE_READER = 2,
    KINDC_SCOPE_SELECTION = 4
} KindcScope;

typedef enum {
    KINDC_ANN_BOOKMARK = 0,
    KINDC_ANN_HIGHLIGHT = 1,
    KINDC_ANN_NOTE = 2
} KindcAnnKind;

typedef struct {
    const char *path;
    const char *title;
    const char *author;
    const char *format;
    int page;
    int pages;
    float progress;
    int finished;
    int rating;
    long seconds_read;
    long last_opened;
} KindcBook;

typedef struct {
    KindcAnnKind kind;
    int color;
    int page;
    long created;
    const char *text;
    const char *note;
} KindcAnnotation;

typedef struct {
    KindcEventType type;
    const KindcBook *book;
    int page;
    const char *text;
    const char *note;
} KindcEvent;

typedef struct KindcHost KindcHost;

typedef void (*KindcCommandFn)(const KindcHost *host, void *user, const char *selection);
typedef void (*KindcInputFn)(const KindcHost *host, void *user, const char *text);

struct KindcHost {
    int api;
    void *priv;
    const char *app_version;
    void (*toast)(const KindcHost *h, const char *message);
    void (*show_text)(const KindcHost *h, const char *title, const char *body);
    void (*prompt)(const KindcHost *h, const char *title, const char *hint, const char *initial, KindcInputFn fn,
                   void *user);
    int (*add_command)(const KindcHost *h, const char *label, int scopes, KindcCommandFn fn, void *user);
    int (*current_book)(const KindcHost *h, KindcBook *out);
    int (*book_count)(const KindcHost *h);
    int (*book_at)(const KindcHost *h, int index, KindcBook *out);
    int (*annotation_count)(const KindcHost *h, const char *book_path);
    int (*annotation_at)(const KindcHost *h, const char *book_path, int index, KindcAnnotation *out);
    char *(*page_text)(const KindcHost *h, int page);
    void (*free_text)(const KindcHost *h, char *text);
    int (*go_to_page)(const KindcHost *h, int page);
    int (*open_url)(const KindcHost *h, const char *url);
    const char *(*config_get)(const KindcHost *h, const char *key);
    void (*config_set)(const KindcHost *h, const char *key, const char *value);
    const char *(*data_dir)(const KindcHost *h);
    void (*log)(const KindcHost *h, const char *message);
    const char *(*tr)(const KindcHost *h, const char *msgid);
    const char *(*trn)(const KindcHost *h, const char *singular, const char *plural, long n);
    const char *(*language)(const KindcHost *h);
};

static inline int kindc_host_at_least(const KindcHost *h, int major, int minor)
{
    if (!h || !h->app_version)
        return 0;
    int a = 0, b = 0;
    const char *s = h->app_version;
    while (*s >= '0' && *s <= '9')
        a = a * 10 + (*s++ - '0');
    if (*s == '.')
        s++;
    while (*s >= '0' && *s <= '9')
        b = b * 10 + (*s++ - '0');
    return a > major || (a == major && b >= minor);
}

#define KINDC_HAS_I18N(h) kindc_host_at_least((h), 1, 1)
#define KINDC_TR(h, s) (KINDC_HAS_I18N(h) ? (h)->tr((h), (s)) : (s))
#define KINDC_TRN(h, s, p, n) (KINDC_HAS_I18N(h) ? (h)->trn((h), (s), (p), (n)) : ((n) == 1 ? (s) : (p)))
#define KINDC_N(s) (s)
#define KINDC_LANGUAGE(h) (KINDC_HAS_I18N(h) ? (h)->language(h) : "en")

typedef struct {
    int api;
    const char *id;
    const char *name;
    const char *version;
    const char *author;
    const char *description;
    int (*init)(const KindcHost *host);
    void (*shutdown)(const KindcHost *host);
    void (*on_event)(const KindcHost *host, const KindcEvent *event);
} KindcPlugin;

typedef const KindcPlugin *(*KindcPluginEntry)(void);

#define KINDC_PLUGIN(descriptor)                                                                                    \
    KINDC_EXPORT const KindcPlugin *kindc_plugin(void);                                                               \
    KINDC_EXPORT const KindcPlugin *kindc_plugin(void) { return &(descriptor); }

#ifdef __cplusplus
}
#endif

#endif
