#ifndef KINDC_PLUGIN_PLUGINS_H
#define KINDC_PLUGIN_PLUGINS_H

#include "core/store.h"
#include "plugin/kindc_plugin.h"

#include <stddef.h>

#define KINDC_VERSION "1.1"

typedef enum { PLUGIN_OFF, PLUGIN_ON, PLUGIN_FAILED, PLUGIN_INVALID } PluginState;

typedef struct Plugin {
    char *file;
    char *root;
    int removable;
    void *handle;
    const KindcPlugin *desc;
    char *id;
    char *name;
    char *version;
    char *author;
    char *description;
    char *data_dir;
    PluginState state;
    char error[256];
    KindcHost host;
    int gen;
    Catalog *catalog;
    char catalog_lang[32];
} Plugin;

typedef struct {
    Plugin *owner;
    char *label;
    int scopes;
    KindcCommandFn fn;
    void *user;
} PluginCommand;

const char *plugin_text(Plugin *p, const char *s);
const char *plugin_text_n(Plugin *p, const char *singular, const char *plural, long n);

void plugins_init(int activate);
void plugins_shutdown(void);
void plugins_rescan(void);
const char *plugins_dir(void);

int plugins_count(void);
Plugin *plugins_at(int i);
Plugin *plugins_find(const char *id);
int plugins_active_count(void);

int plugins_set_enabled(Plugin *p, int on);
int plugins_remove(Plugin *p, char *err, size_t n);
Plugin *plugins_install(const char *src, char *err, size_t n);
int plugins_scaffold(const char *name, const char *parent, char *out, size_t n);

int plugins_add_command(Plugin *p, const char *label, int scopes, KindcCommandFn fn, void *user);
int plugins_alive(const Plugin *p, int gen);
void plugins_refresh(void);
const char *plugins_state_label(const Plugin *p);

int plugins_command_count(int scope);
PluginCommand *plugins_command_at(int scope, int i);
void plugins_run_command(PluginCommand *c, const char *selection);

void plugins_emit(KindcEventType type, const BookRec *book, int page, const char *text, const char *note);
void plugins_fill_book(const BookRec *b, KindcBook *out);

const KindcHost *plugin_host_template(void);

#endif
