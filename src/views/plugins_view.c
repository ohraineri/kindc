#include "plugin/plugins.h"
#include "views.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PM_MANAGE = 10000, PM_FOLDER, PM_NEW };
enum { PC_TOGGLE = 1, PC_COMMANDS, PC_REMOVE, PC_FOLDER };

static struct {
    int scope;
    char *selection;
    char target[128];
    ListSheet *list;
} V;

static void short_path(const char *path, char *out, size_t n)
{
    const char *home = getenv("HOME");
    size_t hl = home ? strlen(home) : 0;
    if (hl && !strncmp(path, home, hl) && (path[hl] == '/' || !path[hl]))
        snprintf(out, n, "~%s", path + hl);
    else
        snprintf(out, n, "%s", path);
}

static void open_folder(void)
{
    path_mkdirs(plugins_dir());
    char *url = xasprintf("file://%s", plugins_dir());
    if (SDL_OpenURL(url) != 0) {
        char p[PATH_MAX];
        short_path(plugins_dir(), p, sizeof p);
        gfx_toast(_("Plugins folder: %s"), p);
    }
    free(url);
}

static int pm_count(ListSheet *l)
{
    char dir[PATH_MAX];
    short_path(plugins_dir(), dir, sizeof dir);
    int n = plugins_count();
    char inst[48], act[48];
    snprintf(l->subtitle, sizeof l->subtitle, "%s · %s · %s", trnf(inst, sizeof inst, "%d installed", "%d installed", n),
             trnf(act, sizeof act, "%d enabled", "%d enabled", plugins_active_count()), dir);
    return n;
}

static void pm_row(ListSheet *l, int i, ListRow *out)
{
    Plugin *p = plugins_at(i);
    if (!p)
        return;
    snprintf(out->title, sizeof out->title, "%s%s%s", plugin_text(p, p->name), str_empty(p->version) ? "" : "  ",
             str_empty(p->version) ? "" : p->version);
    snprintf(out->right, sizeof out->right, "%s", plugins_state_label(p));
    out->accent = p->state == PLUGIN_ON;
    out->dim = p->state != PLUGIN_ON;
    out->icon = (p->state == PLUGIN_ON ? ICON_CHECK : ICON_CLOSE) + 1;
    char who[256] = "";
    if (!str_empty(p->author))
        snprintf(who, sizeof who, _("by %s · "), p->author);
    char where[PATH_MAX];
    short_path(p->root, where, sizeof where);
    if (p->state == PLUGIN_INVALID || p->state == PLUGIN_FAILED)
        snprintf(out->sub, sizeof out->sub, _("Error: %s\n%s"), p->error, where);
    else
        snprintf(out->sub, sizeof out->sub, "%s\n%s%s%s", str_empty(p->description) ? _("No description.") : plugin_text(p, p->description),
                 who, p->id, p->removable ? "" : _(" · outside the plugins folder"));
}

static void toggle(Plugin *p)
{
    if (!p)
        return;
    if (p->state == PLUGIN_INVALID) {
        gfx_toast(_("%s cannot be loaded: %s"), plugin_text(p, p->name), p->error);
        return;
    }
    int on = p->state != PLUGIN_ON;
    if (plugins_set_enabled(p, on))
        gfx_toast(on ? _("%s enabled") : _("%s disabled"), plugin_text(p, p->name));
    else
        gfx_toast(_("%s failed: %s"), plugin_text(p, p->name), p->error);
    app.dirty = 1;
}

static void pm_activate(ListSheet *l, int i)
{
    toggle(plugins_at(i));
}

static void do_remove(void *ctx)
{
    Plugin *p = plugins_find(V.target);
    for (int i = 0; !p && i < plugins_count(); i++)
        if (!strcmp(plugins_at(i)->root, V.target))
            p = plugins_at(i);
    if (!p)
        return;
    char name[256], err[512];
    snprintf(name, sizeof name, "%s", p->name);
    if (plugins_remove(p, err, sizeof err))
        gfx_toast(_("%s removed"), name);
    else
        gfx_toast("%s", err);
    if (V.list)
        list_clamp(V.list);
    app.dirty = 1;
}

static void ask_remove(Plugin *p)
{
    if (!p)
        return;
    snprintf(V.target, sizeof V.target, "%s", p->state == PLUGIN_INVALID ? p->root : p->id);
    char q[512];
    snprintf(q, sizeof q, _("Remove the plugin %s?"), plugin_text(p, p->name));
    confirm_open(q, _("Remove"), do_remove, NULL);
}

static void show_commands(Plugin *p)
{
    if (!p)
        return;
    Str s = { 0 };
    static const char *const SCOPE[3] = { N_("library"), N_("reader"), N_("text selection") };
    for (int i = 0; i < plugins_command_count(7); i++) {
        PluginCommand *c = plugins_command_at(7, i);
        if (c->owner != p)
            continue;
        str_printf(&s, "• %s —", c->label);
        for (int k = 0; k < 3; k++)
            if (c->scopes & (1 << k))
                str_printf(&s, " %s", _(SCOPE[k]));
        str_puts(&s, "\n");
    }
    if (!s.n)
        str_puts(&s, p->state == PLUGIN_ON ? _("This plugin adds no commands; it reacts to reading events.")
                                           : _("Enable the plugin to see its commands."));
    char *body = str_take(&s);
    text_open(_("Plugin commands"), plugin_text(p, p->name), body);
    free(body);
}

static void install_submit(void *ctx, const char *text)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s", text);
    squash_space(path);
    if (path[0] == '~') {
        char *full = xasprintf("%s%s", getenv("HOME") ? getenv("HOME") : "", path + 1);
        snprintf(path, sizeof path, "%s", full);
        free(full);
    }
    if (!path[0])
        return;
    plugins_drop_file(path);
}

static void context_chosen(void *ctx, int id)
{
    Plugin *p = plugins_find(V.target);
    if (!p && id != PC_FOLDER)
        return;
    switch (id) {
    case PC_TOGGLE: toggle(p); break;
    case PC_COMMANDS: show_commands(p); break;
    case PC_REMOVE: ask_remove(p); break;
    case PC_FOLDER: open_folder(); break;
    }
}

static void pm_context(ListSheet *l, int i, int x, int y)
{
    Plugin *p = plugins_at(i);
    if (!p)
        return;
    snprintf(V.target, sizeof V.target, "%s", p->id);
    MenuSheet *m = menu_new(plugin_text(p, p->name), context_chosen, NULL);
    menu_add(m, PC_TOGGLE, p->state == PLUGIN_ON ? _("Disable") : _("Enable"), _("Enter"));
    if (p->state == PLUGIN_INVALID)
        menu_disable_last(m);
    menu_add(m, PC_COMMANDS, _("Commands"), "C");
    menu_add(m, PC_REMOVE, _("Remove"), _("Del"));
    if (!p->removable)
        menu_disable_last(m);
    menu_add_separator(m);
    menu_add(m, PC_FOLDER, _("Open plugins folder"), "O");
    menu_anchor(m, x, y);
    menu_show(m);
}

static int pm_key(ListSheet *l, int i, SDL_Keycode k, Uint16 mod)
{
    Plugin *p = plugins_at(i);
    switch (k) {
    case SDLK_SPACE: toggle(p); return 1;
    case SDLK_DELETE:
    case SDLK_x: ask_remove(p); return 1;
    case SDLK_c: show_commands(p); return 1;
    case SDLK_o: open_folder(); return 1;
    case SDLK_i:
        input_open(_("Install plugin"), _("Path to a .so file or to a folder with plugin.so"), "", INPUT_TEXT,
                   install_submit, NULL);
        return 1;
    case SDLK_r:
        plugins_rescan();
        list_clamp(l);
        gfx_toast(trn("Plugins reloaded: %d enabled", "Plugins reloaded: %d enabled", plugins_active_count()), plugins_active_count());
        app.dirty = 1;
        return 1;
    }
    return 0;
}

static void pm_destroy(ListSheet *l)
{
    if (V.list == l)
        V.list = NULL;
}

static const ListOps MANAGER_OPS = { pm_count, pm_row, pm_activate, pm_key, pm_context, NULL, pm_destroy };

void plugins_manager_open(void)
{
    plugins_refresh();
    ListSheet *l = list_open(_("Plugins"), &MANAGER_OPS, NULL, 3);
    snprintf(l->footer, sizeof l->footer, "%s", _("Enter enable/disable · Del remove · I install · C commands · O folder · R reload"));
    snprintf(l->empty, sizeof l->empty, "%s",
             _("No plugins installed. Drop a .so file on the window, press I to install, or copy it to the plugins folder (O opens the folder)."));
    V.list = l;
}

static void menu_chosen(void *ctx, int id)
{
    if (id == PM_MANAGE) {
        plugins_manager_open();
        return;
    }
    if (id == PM_FOLDER) {
        open_folder();
        return;
    }
    PluginCommand *c = plugins_command_at(V.scope, id);
    if (c)
        plugins_run_command(c, V.selection);
    app.dirty = 1;
}

void plugins_menu_open(int scope, const char *selection, int x, int y)
{
    V.scope = scope;
    str_set(&V.selection, selection);
    int n = plugins_command_count(scope);
    if (!n && scope != KINDC_SCOPE_SELECTION) {
        plugins_manager_open();
        return;
    }
    MenuSheet *m = menu_new(scope == KINDC_SCOPE_SELECTION ? _("Plugins for the selection") : _("Plugins"), menu_chosen, NULL);
    for (int i = 0; i < n; i++)
        menu_add(m, i, plugins_command_at(scope, i)->label, NULL);
    menu_add_separator(m);
    menu_add(m, PM_MANAGE, _("Manage plugins…"), NULL);
    if (x >= 0)
        menu_anchor(m, x, y);
    menu_show(m);
}

int plugins_drop_file(const char *path)
{
    char err[512] = "";
    Plugin *p = plugins_install(path, err, sizeof err);
    if (p && p->state == PLUGIN_ON) {
        int n = 0;
        for (int i = 0; i < plugins_command_count(7); i++)
            n += plugins_command_at(7, i)->owner == p;
        gfx_toast(_("Plugin %s %s installed and enabled%s"), plugin_text(p, p->name), p->version ? p->version : "",
                  n ? _(" · commands in the Plugins menu") : "");
    } else {
        gfx_toast(_("Plugin not installed: %s"), err[0] ? err : _("unknown error"));
    }
    if (V.list)
        list_clamp(V.list);
    app.dirty = 1;
    return p != NULL;
}
