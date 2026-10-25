#include "core/dict.h"
#include "core/habits.h"
#include "core/notify.h"
#include "core/picker.h"
#include "plugin/plugins.h"
#include "views/views.h"

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

App app;

static struct {
    const char *keys;
    const char *snapshot;
    int waits;
} automation;

typedef struct {
    const char *text;
    const char *text_bold;
    const char *display;
    const char *display_bold;
} FontFamily;

static const FontFamily FAMILIES[] = {
    { "SF-Pro-Text-Regular.otf", "SF-Pro-Text-Semibold.otf", "SF-Pro-Display-Regular.otf", "SF-Pro-Display-Bold.otf" },
    { "SFProText-Regular.ttf", "SFProText-Semibold.ttf", "SFProDisplay-Regular.ttf", "SFProDisplay-Bold.ttf" },
    { "Inter-Regular.ttf", "Inter-SemiBold.ttf", "Inter-Regular.ttf", "Inter-Bold.ttf" },
    { "Inter-Regular.otf", "Inter-SemiBold.otf", "Inter-Regular.otf", "Inter-Bold.otf" },
    { "Roboto-Regular.ttf", "Roboto-Medium.ttf", "Roboto-Regular.ttf", "Roboto-Bold.ttf" },
    { "Cantarell-Regular.otf", "Cantarell-Bold.otf", "Cantarell-Regular.otf", "Cantarell-ExtraBold.otf" },
    { "NotoSans-Regular.ttf", "NotoSans-SemiBold.ttf", "NotoSans-Regular.ttf", "NotoSans-Bold.ttf" },
    { "DejaVuSans.ttf", "DejaVuSans-Bold.ttf", "DejaVuSans.ttf", "DejaVuSans-Bold.ttf" },
    { "LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf", "LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf" },
};

typedef struct {
    char text[PATH_MAX];
    char text_bold[PATH_MAX];
    char display[PATH_MAX];
    char display_bold[PATH_MAX];
} FontSet;

static int find_in(const char *dir, const char *name, int depth, char *out, size_t n)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (access(path, R_OK) == 0) {
        snprintf(out, n, "%s", path);
        return 1;
    }
    if (depth <= 0)
        return 0;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    struct dirent *e;
    int found = 0;
    while (!found && (e = readdir(d))) {
        if (e->d_name[0] == '.')
            continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (path_is_dir(path))
            found = find_in(path, name, depth - 1, out, n);
    }
    closedir(d);
    return found;
}

static int font_roots(char roots[][PATH_MAX], int max)
{
    int n = 0;
    const char *home = getenv("HOME");
    const char *data = getenv("XDG_DATA_HOME");
    if (data && *data && n < max)
        snprintf(roots[n++], PATH_MAX, "%s/fonts", data);
    if (home && *home) {
        if (n < max)
            snprintf(roots[n++], PATH_MAX, "%s/.local/share/fonts", home);
        if (n < max)
            snprintf(roots[n++], PATH_MAX, "%s/.fonts", home);
    }
    const char *sys[] = { "/usr/local/share/fonts", "/usr/share/fonts" };
    for (int i = 0; i < COUNTOF(sys) && n < max; i++)
        snprintf(roots[n++], PATH_MAX, "%s", sys[i]);
    return n;
}

static int find_file(char roots[][PATH_MAX], int nroots, const char *name, char *out)
{
    for (int r = 0; r < nroots; r++)
        if (find_in(roots[r], name, 4, out, PATH_MAX))
            return 1;
    return 0;
}

static int find_fonts(FontSet *fs)
{
    memset(fs, 0, sizeof *fs);
    const char *env = getenv("KINDC_FONT");
    if (env && access(env, R_OK) == 0) {
        const char *envb = getenv("KINDC_FONT_BOLD");
        snprintf(fs->text, sizeof fs->text, "%s", env);
        snprintf(fs->text_bold, sizeof fs->text_bold, "%s", envb && access(envb, R_OK) == 0 ? envb : "");
        snprintf(fs->display, sizeof fs->display, "%s", fs->text);
        snprintf(fs->display_bold, sizeof fs->display_bold, "%s", fs->text_bold);
        return 1;
    }
    char roots[6][PATH_MAX];
    int nroots = font_roots(roots, 6);
    for (int i = 0; i < COUNTOF(FAMILIES); i++) {
        const FontFamily *f = &FAMILIES[i];
        if (!find_file(roots, nroots, f->text, fs->text))
            continue;
        if (!find_file(roots, nroots, f->text_bold, fs->text_bold) &&
            !find_file(roots, nroots, f->display_bold, fs->text_bold))
            fs->text_bold[0] = 0;
        if (!find_file(roots, nroots, f->display, fs->display))
            snprintf(fs->display, sizeof fs->display, "%s", fs->text);
        if (!find_file(roots, nroots, f->display_bold, fs->display_bold))
            snprintf(fs->display_bold, sizeof fs->display_bold, "%s", fs->text_bold);
        return 1;
    }
    return 0;
}

static TTF_Font *open_font(const char *path, const char *fallback, float size)
{
    int synth = !path[0];
    TTF_Font *f = TTF_OpenFont(synth ? fallback : path, S(size));
    if (!f)
        return NULL;
    if (synth)
        TTF_SetFontStyle(f, TTF_STYLE_BOLD);
#ifdef TTF_HINTING_LIGHT_SUBPIXEL
    TTF_SetFontHinting(f, TTF_HINTING_LIGHT_SUBPIXEL);
#else
    TTF_SetFontHinting(f, TTF_HINTING_LIGHT);
#endif
    TTF_SetFontKerning(f, 1);
    return f;
}

static int load_fonts(void)
{
    FontSet fs;
    if (!find_fonts(&fs)) {
        fprintf(stderr, "%s", _("kindc: no TTF font found (set KINDC_FONT=/path/font.ttf)\n"));
        return 0;
    }
    app.f_small = open_font(fs.text, fs.text, 13);
    app.f_small_bold = open_font(fs.text_bold, fs.text, 13);
    app.f_normal = open_font(fs.text, fs.text, 16);
    app.f_bold = open_font(fs.text_bold, fs.text, 16);
    app.f_large = open_font(fs.display, fs.text, 20);
    app.f_title = open_font(fs.display_bold, fs.display, 28);
    if (!app.f_small || !app.f_small_bold || !app.f_normal || !app.f_bold || !app.f_large || !app.f_title) {
        fprintf(stderr, _("kindc: failed to open font %s: %s\n"), fs.text, TTF_GetError());
        return 0;
    }
    return 1;
}

static void close_fonts(void)
{
    TTF_Font **all[] = { &app.f_small, &app.f_small_bold, &app.f_normal, &app.f_bold, &app.f_large, &app.f_title };
    for (int i = 0; i < COUNTOF(all); i++) {
        if (*all[i])
            TTF_CloseFont(*all[i]);
        *all[i] = NULL;
    }
}

static void update_size(void)
{
    int ww, wh;
    SDL_GetWindowSize(app.win, &ww, &wh);
    SDL_GetRendererOutputSize(app.ren, &app.w, &app.h);
    app.ms = ww > 0 ? (float)app.w / (float)ww : 1.0f;
}

void app_switch(const View *v)
{
    if (app.view == v)
        return;
    sheet_close_all();
    if (app.view && app.view->leave)
        app.view->leave();
    app.view = v;
    if (v->enter)
        v->enter();
    app.dirty = 1;
}

void app_redraw(void)
{
    app.dirty = 1;
}

static void xdg_documents(char *out, size_t n)
{
    out[0] = 0;
    const char *home = getenv("HOME");
    const char *cfg = getenv("XDG_CONFIG_HOME");
    char path[PATH_MAX];
    if (cfg && *cfg)
        snprintf(path, sizeof path, "%s/user-dirs.dirs", cfg);
    else
        snprintf(path, sizeof path, "%s/.config/user-dirs.dirs", home ? home : "");
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    char line[PATH_MAX];
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "XDG_DOCUMENTS_DIR=\"", 19) != 0)
            continue;
        char *v = line + 19, *end = strchr(v, '"');
        if (end)
            *end = 0;
        if (!strncmp(v, "$HOME", 5))
            snprintf(out, n, "%s%s", home ? home : "", v + 5);
        else
            snprintf(out, n, "%s", v);
        break;
    }
    fclose(f);
    if (home && !strcmp(out, home))
        out[0] = 0;
}

static void default_dir(char *out, size_t n)
{
    const char *env = getenv("KINDC_DIR");
    const char *home = getenv("HOME");
    if (env && path_is_dir(env)) {
        snprintf(out, n, "%s", env);
        return;
    }
    char docs[PATH_MAX];
    xdg_documents(docs, sizeof docs);
    const char *tries[] = { "%s/Books", docs[0] ? "%s/Books" : NULL, docs[0] ? "%s" : NULL, "%s/Documents", NULL };
    const char *bases[] = { home, docs, docs, home };
    for (int i = 0; i < 4; i++) {
        if (!tries[i] || !bases[i])
            continue;
        snprintf(out, n, tries[i], bases[i]);
        if (path_is_dir(out))
            return;
    }
    snprintf(out, n, "%s", home ? home : ".");
}

static int is_input_event(Uint32 type)
{
    return type == SDL_KEYDOWN || type == SDL_TEXTINPUT || type == SDL_MOUSEBUTTONDOWN ||
           type == SDL_MOUSEBUTTONUP || type == SDL_MOUSEWHEEL || type == SDL_MOUSEMOTION;
}

static const char *path_join_tmp(const char *a, const char *b)
{
    static char buf[PATH_MAX];
    snprintf(buf, sizeof buf, "%s/%s", a, b);
    return buf;
}

static int drop_fresh = 1;
static Uint32 drop_last;

static void handle_event(const SDL_Event *e)
{
    if (is_input_event(e->type))
        app.last_input = SDL_GetTicks();
    switch (e->type) {
    case SDL_QUIT:
        app.running = 0;
        return;
    case SDL_WINDOWEVENT:
        if (e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e->window.event == SDL_WINDOWEVENT_RESIZED) {
            update_size();
            if (app.view && app.view->resize)
                app.view->resize();
            sheet_relayout();
        }
        app.dirty = 1;
        return;
    case SDL_DROPBEGIN:
        drop_fresh = 1;
        return;
    case SDL_DROPFILE: {
        char *file = e->drop.file;
        if (file) {
            if (!strcmp(path_ext(file), ".so") || path_is_file(path_join_tmp(file, "plugin.so"))) {
                sheet_close_all();
                if (plugins_drop_file(file))
                    plugins_manager_open();
            } else if (app.view == &READER_VIEW && doc_supported(file)) {
                sheet_close_all();
                library_import(file);
                if (!reader_open(file))
                    gfx_toast(_("Could not open the file"));
            } else if (doc_supported(file) || path_is_dir(file)) {
                sheet_close_all();
                if (e->drop.timestamp - drop_last > 1500)
                    drop_fresh = 1;
                drop_last = e->drop.timestamp;
                library_import_drop(file, drop_fresh);
                drop_fresh = 0;
            } else {
                gfx_toast(_("Unsupported file: %s"), path_base(file));
            }
            SDL_free(file);
        }
        app.dirty = 1;
        return;
    }
    case SDL_KEYDOWN: {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_q && (e->key.keysym.mod & KMOD_CTRL)) {
            app.running = 0;
            return;
        }
        if (k == SDLK_F11) {
            app.fullscreen = !app.fullscreen;
            SDL_SetWindowFullscreen(app.win, app.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
            return;
        }
        break;
    }
    }
    if (sheet_event(e))
        return;
    if (app.view && app.view->event)
        app.view->event(e);
}

static void push_key(SDL_Keycode k, Uint16 mod, const char *text)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_KEYDOWN;
    ev.key.state = SDL_PRESSED;
    ev.key.keysym.sym = k;
    ev.key.keysym.mod = mod;
    SDL_PushEvent(&ev);
    if (text) {
        SDL_Event tx;
        memset(&tx, 0, sizeof tx);
        tx.type = SDL_TEXTINPUT;
        snprintf(tx.text.text, sizeof tx.text.text, "%s", text);
        SDL_PushEvent(&tx);
    }
}

static void push_button(Uint32 type, int button, int x, int y)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.button.button = (Uint8)button;
    ev.button.x = x;
    ev.button.y = y;
    ev.button.clicks = 1;
    SDL_PushEvent(&ev);
}

static void push_motion(int x, int y)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_MOUSEMOTION;
    ev.motion.x = x;
    ev.motion.y = y;
    SDL_PushEvent(&ev);
}

static int automation_step(void)
{
    if (automation.waits > 0) {
        automation.waits--;
        SDL_Delay(30);
        return 1;
    }
    const char *k = automation.keys;
    if (!k || !*k)
        return 0;
    if (*k == '{') {
        const char *end = strchr(k, '}');
        if (!end) {
            automation.keys = NULL;
            return 0;
        }
        char tok[128];
        snprintf(tok, sizeof tok, "%.*s", (int)(end - k - 1), k + 1);
        automation.keys = end + 1;
        int a, b, c, d;
        if (sscanf(tok, "click:%d,%d", &a, &b) == 2) {
            push_button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_LEFT, a, b);
            push_button(SDL_MOUSEBUTTONUP, SDL_BUTTON_LEFT, a, b);
        } else if (sscanf(tok, "rclick:%d,%d", &a, &b) == 2) {
            push_button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_RIGHT, a, b);
            push_button(SDL_MOUSEBUTTONUP, SDL_BUTTON_RIGHT, a, b);
        } else if (sscanf(tok, "down:%d,%d", &a, &b) == 2) {
            push_button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_LEFT, a, b);
        } else if (sscanf(tok, "move:%d,%d", &a, &b) == 2) {
            push_motion(a, b);
        } else if (sscanf(tok, "up:%d,%d", &a, &b) == 2) {
            push_button(SDL_MOUSEBUTTONUP, SDL_BUTTON_LEFT, a, b);
        } else if (sscanf(tok, "dbl:%d,%d", &a, &b) == 2) {
            SDL_Event ev;
            memset(&ev, 0, sizeof ev);
            ev.type = SDL_MOUSEBUTTONDOWN;
            ev.button.button = SDL_BUTTON_LEFT;
            ev.button.x = a;
            ev.button.y = b;
            ev.button.clicks = 2;
            SDL_PushEvent(&ev);
            ev.type = SDL_MOUSEBUTTONUP;
            SDL_PushEvent(&ev);
        } else if (sscanf(tok, "drag:%d,%d,%d,%d", &a, &b, &c, &d) == 4) {
            push_button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_LEFT, a, b);
            push_motion((a + c) / 2, (b + d) / 2);
            push_motion(c, d);
            push_button(SDL_MOUSEBUTTONUP, SDL_BUTTON_LEFT, c, d);
        } else if (sscanf(tok, "wait:%d", &a) == 1) {
            automation.waits = a;
        } else if (!strncmp(tok, "drop:", 5)) {
            SDL_Event ev;
            memset(&ev, 0, sizeof ev);
            ev.type = SDL_DROPFILE;
            ev.drop.file = SDL_strdup(tok + 5);
            SDL_PushEvent(&ev);
        } else if (!strcmp(tok, "del")) {
            push_key(SDLK_DELETE, 0, NULL);
        } else if (!strcmp(tok, "down")) {
            push_key(SDLK_DOWN, 0, NULL);
        } else if (!strcmp(tok, "up")) {
            push_key(SDLK_UP, 0, NULL);
        } else if (!strcmp(tok, "tab")) {
            push_key(SDLK_TAB, 0, NULL);
        } else if (!strcmp(tok, "bs")) {
            push_key(SDLK_BACKSPACE, 0, NULL);
        } else if (!strcmp(tok, "pgdn")) {
            push_key(SDLK_PAGEDOWN, 0, NULL);
        } else if (!strcmp(tok, "end")) {
            push_key(SDLK_END, 0, NULL);
        } else if (!strcmp(tok, "home")) {
            push_key(SDLK_HOME, 0, NULL);
        } else if (tok[0] == 'S' && tok[1] == '-' && tok[2]) {
            push_key((SDL_Keycode)(tok[2] | 0x20), KMOD_SHIFT, NULL);
        } else if (tok[0] == 'C' && tok[1] == '-' && tok[2]) {
            push_key((SDL_Keycode)(tok[2] | 0x20), KMOD_CTRL, NULL);
        } else if (tok[0] == 'A' && tok[1] == '-' && !strcmp(tok + 2, "left")) {
            push_key(SDLK_LEFT, KMOD_ALT, NULL);
        }
        return 1;
    }
    int cp;
    int n = utf8_decode(k, &cp);
    automation.keys = k + (n > 0 ? n : 1);
    char txt[8] = { 0 };
    memcpy(txt, k, (size_t)(n > 0 ? n : 1));
    switch (cp) {
    case '>': push_key(SDLK_RIGHT, 0, NULL); break;
    case '<': push_key(SDLK_LEFT, 0, NULL); break;
    case '~': push_key(SDLK_ESCAPE, 0, NULL); break;
    case '\n': push_key(SDLK_RETURN, 0, NULL); break;
    default: {
        SDL_Keycode key = cp < 128 ? (SDL_Keycode)(cp >= 'A' && cp <= 'Z' ? cp | 0x20 : cp) : 0;
        Uint16 mod = cp >= 'A' && cp <= 'Z' ? KMOD_SHIFT : 0;
        push_key(key, mod, cp >= ' ' ? txt : NULL);
    }
    }
    return 1;
}

static void snapshot(const char *path)
{
    SDL_Surface *shot = SDL_CreateRGBSurfaceWithFormat(0, app.w, app.h, 24, SDL_PIXELFORMAT_RGB24);
    if (!shot)
        return;
    SDL_RenderReadPixels(app.ren, NULL, SDL_PIXELFORMAT_RGB24, shot->pixels, shot->pitch);
    SDL_SaveBMP(shot, path);
    SDL_FreeSurface(shot);
}

static void draw_frame(void)
{
    if (app.view && app.view->draw)
        app.view->draw();
    sheet_draw();
    gfx_draw_toast();
    gfx_screen_filter();
}

static int usage(const char *argv0)
{
    printf(_("usage: %1$s [folder | file]\n"
             "       %1$s --plugins | --install-plugin FILE | --remove-plugin ID\n"
             "       %1$s --enable-plugin ID | --disable-plugin ID | --new-plugin NAME [FOLDER]\n"
             "       %1$s --habits | --enable-reminders [HH:MM] | --disable-reminders | --test-notification\n"
             "       %1$s --languages | --language CODE\n"
             "\n"
             "Without arguments, opens the library in $KINDC_DIR, ~/Books, the Documents folder or ~/Documents.\n"
             "Formats: PDF, EPUB, MOBI, FB2, CBZ, XPS, TXT and HTML.\n"
             "Plugins live in %2$s (see PLUGINS.md).\n"
             "Language: menu ⋯ › Language, kindc --language CODE or KINDC_LANG=en kindc.\n"
             "Press ? in the library or the reader to see the shortcuts.\n"),
           argv0, plugins_dir());
    return 0;
}

static int plugin_cli(int argc, char **argv)
{
    const char *cmd = argv[1];
    if (!strcmp(cmd, "--new-plugin")) {
        if (argc < 3) {
            fprintf(stderr, "%s", _("usage: kindc --new-plugin NAME [FOLDER]\n"));
            return 2;
        }
        char out[PATH_MAX + 64];
        if (!plugins_scaffold(argv[2], argc > 3 ? argv[3] : ".", out, sizeof out)) {
            fprintf(stderr, "kindc: %s\n", out);
            return 1;
        }
        printf(_("Plugin created in %1$s\n\n  cd %2$s\n  make\n  make install\n\nThen open Kindc: menu ⋯ › Plugins.\n"), out,
               out);
        return 0;
    }
    store_load();
    i18n_set(db.set.language);
    plugins_init(0);
    int rc = 0;
    char err[512] = "";
    if (!strcmp(cmd, "--plugins")) {
        printf(_("Folder: %s\n"), plugins_dir());
        if (!plugins_count())
            printf("%s", _("No plugins installed.\n"));
        for (int i = 0; i < plugins_count(); i++) {
            Plugin *p = plugins_at(i);
            int on = p->state != PLUGIN_INVALID && store_plugin_enabled(p->id) != 0;
            printf("%-20s %-10s %-11s %s\n", p->id, p->version ? p->version : "",
                   p->state == PLUGIN_INVALID ? _("invalid") : on ? _("enabled") : _("disabled"),
                   p->state == PLUGIN_INVALID ? p->error : plugin_text(p, p->name));
        }
    } else if (!strcmp(cmd, "--install-plugin") && argc > 2) {
        Plugin *p = plugins_install(argv[2], err, sizeof err);
        if (p)
            printf(_("Installed: %s %s (%s)\n"), plugin_text(p, p->name), p->version ? p->version : "", p->root);
        else
            rc = 1;
    } else if ((!strcmp(cmd, "--remove-plugin") || !strcmp(cmd, "--enable-plugin") || !strcmp(cmd, "--disable-plugin")) &&
               argc > 2) {
        Plugin *p = plugins_find(argv[2]);
        for (int i = 0; !p && i < plugins_count(); i++)
            if (!strcmp(path_base(plugins_at(i)->root), argv[2]))
                p = plugins_at(i);
        if (!p) {
            snprintf(err, sizeof err, _("plugin \"%s\" not found (see kindc --plugins)"), argv[2]);
            rc = 1;
        } else if (!strcmp(cmd, "--remove-plugin")) {
            char name[256];
            snprintf(name, sizeof name, "%s", p->name);
            if (plugins_remove(p, err, sizeof err))
                printf(_("Removed: %s\n"), name);
            else
                rc = 1;
        } else if (p->state == PLUGIN_INVALID) {
            snprintf(err, sizeof err, "%s", p->error);
            rc = 1;
        } else {
            int on = !strcmp(cmd, "--enable-plugin");
            store_set_plugin_enabled(p->id, on);
            printf(on ? _("%s enabled\n") : _("%s disabled\n"), plugin_text(p, p->name));
        }
    } else {
        fprintf(stderr, _("kindc: missing argument for %s\n"), cmd);
        rc = 2;
    }
    if (rc == 1)
        fprintf(stderr, "kindc: %s\n", err);
    plugins_shutdown();
    store_save();
    store_free();
    return rc;
}

static void print_habits(void)
{
    HabitStats h;
    habits_compute(&h);
    char today[32], goal[32], week[32], total[32], a1[64], a2[64], a3[64];
    habits_short_duration(h.today_secs, today, sizeof today);
    habits_short_duration(h.goal_secs, goal, sizeof goal);
    habits_short_duration(h.week_secs, week, sizeof week);
    habits_short_duration(h.total_secs, total, sizeof total);
    if (h.goal_secs)
        printf(_("Today:           %s of %s%s\n"), today, goal, h.goal_met ? _(" (goal met)") : "");
    else
        printf(_("Today:           %s\n"), today);
    printf(_("Streak:          %s (best: %d)%s\n"), trnf(a1, sizeof a1, "%d day", "%d days", h.streak), h.best_streak,
           h.streak_at_risk ? _(" - read today to keep it") : "");
    printf(_("Last 7 days:     %s on %s, %s\n"), week, trnf(a1, sizeof a1, "%d day", "%d days", h.week_days),
           trnf(a2, sizeof a2, "%d page", "%d pages", h.week_pages));
    trnf(a1, sizeof a1, "%d book finished", "%d books finished", h.year_finished);
    if (h.year_goal)
        printf(_("This year:       %s of %d\n"), a1, h.year_goal);
    else
        printf(_("This year:       %s\n"), a1);
    printf(_("Total:           %s, %s, %s\n"), total, trnf(a2, sizeof a2, "%d book", "%d books", h.total_finished),
           trnf(a3, sizeof a3, "%d highlight", "%d highlights", h.highlights + h.notes));
    if (db.set.remind_on)
        printf(_("Reminder:        every day at %02d:%02d%s\n"), db.set.remind_hour, db.set.remind_minute,
               notify_scheduled() ? "" : _(" (only while Kindc is open)"));
    else
        printf("%s", _("Reminder:        off (kindc --enable-reminders 20:00)\n"));
    Achievement ach[32];
    int n = habits_achievements(ach, 32), got = 0;
    for (int i = 0; i < n; i++)
        got += ach[i].unlocked != 0;
    printf(_("Achievements:    %d of %d\n"), got, n);
    printf(_("Language:        %s\n"), i18n_current());
}

static void print_languages(void)
{
    for (int i = 0; i < i18n_count(); i++)
        printf("%-8s %s%s\n", i18n_code(i), i18n_name(i), strcmp(i18n_code(i), i18n_current()) ? "" : "  *");
    printf(_("\nMore languages: copy a .po file to %s\n"), i18n_user_dir());
}

static int habits_cli(int argc, char **argv)
{
    const char *cmd = argv[1];
    store_load();
    i18n_set(db.set.language);
    int rc = 0, save = 0;
    if (!strcmp(cmd, "--reminder")) {
        notify_run_due(-1);
    } else if (!strcmp(cmd, "--test-notification")) {
        if (!notify_run_due(REMIND_DAILY)) {
            fprintf(stderr, "%s", _("kindc: could not send the notification (gdbus, notify-send or dbus-send)\n"));
            rc = 1;
        }
    } else if (!strcmp(cmd, "--habits")) {
        print_habits();
    } else if (!strcmp(cmd, "--enable-reminders") || !strcmp(cmd, "--disable-reminders")) {
        int on = !strcmp(cmd, "--enable-reminders");
        if (on && argc > 2) {
            int hh, mm;
            if (sscanf(argv[2], "%d:%d", &hh, &mm) != 2 || hh < 0 || hh > 23 || mm < 0 || mm > 59) {
                fprintf(stderr, _("kindc: invalid time \"%s\" (use HH:MM)\n"), argv[2]);
                store_free();
                return 2;
            }
            db.set.remind_hour = hh;
            db.set.remind_minute = mm;
        }
        db.set.remind_on = on;
        store_touch();
        save = 1;
        char msg[512];
        if (!notify_schedule(on, msg, sizeof msg))
            rc = 1;
        printf("%s\n", msg);
    }
    if (save)
        store_save();
    store_free();
    return rc;
}

static int language_cli(int argc, char **argv)
{
    store_load();
    i18n_set(db.set.language);
    if (!strcmp(argv[1], "--languages")) {
        print_languages();
        store_free();
        return 0;
    }
    if (argc < 3) {
        fprintf(stderr, "%s", _("usage: kindc --language CODE (or auto)\n"));
        store_free();
        return 2;
    }
    const char *want = argv[2];
    int found = !strcmp(want, "auto");
    for (int i = 0; i < i18n_count() && !found; i++)
        found = !strcasecmp(i18n_code(i), want);
    if (!found) {
        fprintf(stderr, _("kindc: language \"%s\" not available (see kindc --languages)\n"), want);
        store_free();
        return 1;
    }
    snprintf(db.set.language, sizeof db.set.language, "%s", strcmp(want, "auto") ? want : "");
    store_touch();
    i18n_set(db.set.language);
    printf(_("Language: %s\n"), i18n_current());
    store_save();
    store_free();
    return 0;
}

int main(int argc, char **argv)
{
    i18n_init(NULL);
    char target[PATH_MAX] = "";
    char libdir[PATH_MAX];

    if (argc > 1 && (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")))
        return usage(argv[0]);
    if (argc > 1 && !strncmp(argv[1], "--", 2) && strstr(argv[1], "plugin"))
        return plugin_cli(argc, argv);
    if (argc > 1 && (!strcmp(argv[1], "--languages") || !strcmp(argv[1], "--language")))
        return language_cli(argc, argv);
    if (argc > 1 && (!strcmp(argv[1], "--reminder") || !strcmp(argv[1], "--test-notification") ||
                     !strcmp(argv[1], "--habits") || !strcmp(argv[1], "--enable-reminders") ||
                     !strcmp(argv[1], "--disable-reminders")))
        return habits_cli(argc, argv);
    if (argc > 1) {
        if (path_is_dir(argv[1])) {
            snprintf(libdir, sizeof libdir, "%s", argv[1]);
        } else if (access(argv[1], R_OK) == 0) {
            if (!realpath(argv[1], target)) {
                fprintf(stderr, _("kindc: %s: invalid path\n"), argv[1]);
                return 1;
            }
            snprintf(libdir, sizeof libdir, "%s", target);
            char *slash = strrchr(libdir, '/');
            if (slash && slash != libdir)
                *slash = 0;
        } else {
            fprintf(stderr, _("kindc: cannot read %s\n"), argv[1]);
            return 1;
        }
    } else {
        default_dir(libdir, sizeof libdir);
    }

    if (!doc_init()) {
        fprintf(stderr, "%s", _("kindc: failed to start MuPDF\n"));
        return 1;
    }
    store_load();
    i18n_set(db.set.language);

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
    if (SDL_Init(SDL_INIT_VIDEO) != 0 || TTF_Init() != 0) {
        fprintf(stderr, "kindc: SDL: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Rect usable = { 0, 0, 1280, 900 };
    SDL_GetDisplayUsableBounds(0, &usable);
    int wh = CLAMP(usable.h - 60, 500, 1100);
    int ww = wh * 4 / 5;
    const char *geo = getenv("KINDC_GEOMETRY");
    if (geo)
        sscanf(geo, "%dx%d", &ww, &wh);

    app.win = SDL_CreateWindow("Kindc", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh,
                               SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!app.win) {
        fprintf(stderr, "kindc: window: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetWindowMinimumSize(app.win, 360, 420);
    app.ren = SDL_CreateRenderer(app.win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!app.ren)
        app.ren = SDL_CreateRenderer(app.win, -1, SDL_RENDERER_SOFTWARE);
    if (!app.ren) {
        fprintf(stderr, "kindc: renderer: %s\n", SDL_GetError());
        return 1;
    }
    update_size();
    app.s = app.ms;
    const char *sc = getenv("KINDC_SCALE");
    if (sc && atof(sc) > 0.3)
        app.s *= (float)atof(sc);
    if (!load_fonts())
        return 1;
    SDL_StartTextInput();

    plugins_init(1);
    library_init(libdir);
    app_switch(&LIBRARY_VIEW);
    if (target[0] && !reader_open(target))
        gfx_toast(_("Could not open the file"));

    automation.keys = getenv("KINDC_KEYS");
    automation.snapshot = getenv("KINDC_SNAPSHOT");

    app.running = 1;
    app.dirty = 1;
    app.last_input = SDL_GetTicks();
    int pending = 1;
    while (app.running) {
        SDL_Event e;
        int got = (app.dirty || pending) ? SDL_PollEvent(&e) : SDL_WaitEventTimeout(&e, 250);
        if (got) {
            do
                handle_event(&e);
            while (app.running && SDL_PollEvent(&e));
        }
        if (!app.running)
            break;
        if (app.view && app.view->tick)
            app.view->tick();
        habits_ui_tick();
        if (picker_poll())
            app.dirty = 1;
        if (app.toast_until && SDL_GetTicks() > app.toast_until) {
            app.toast_until = 0;
            app.dirty = 1;
        }
        if (app.dirty) {
            app.dirty = 0;
            draw_frame();
            SDL_RenderPresent(app.ren);
            pending = 1;
            continue;
        }
        pending = sheet_idle();
        if (app.view && app.view->idle)
            pending |= app.view->idle();
        if (!pending)
            store_autosave();
        if (!pending && automation_step()) {
            pending = 1;
            continue;
        }
        if (automation.snapshot && !pending && !app.dirty) {
            app.toast_until = 0;
            draw_frame();
            snapshot(automation.snapshot);
            app.running = 0;
        }
    }

    if (app.view && app.view->leave)
        app.view->leave();
    sheet_close_all();
    reader_shutdown();
    picker_cancel();
    library_shutdown();
    plugins_shutdown();
    store_save();
    store_free();
    dict_unload();
    gfx_text_cache_clear();
    i18n_shutdown();
    close_fonts();
    SDL_DestroyRenderer(app.ren);
    SDL_DestroyWindow(app.win);
    TTF_Quit();
    SDL_Quit();
    doc_shutdown();
    return 0;
}
