#include "library_int.h"

#include "core/dict.h"
#include "core/export.h"
#include "core/picker.h"
#include "plugin/plugins.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>

#define MAX_ITEMS 6000
#define SCAN_DEPTH 4

enum {
    MENU_OPEN = BOOK_ACT_OPEN,
    MENU_COLLECTION = BOOK_ACT_COLLECTION,
    MENU_TOGGLE_READ = BOOK_ACT_TOGGLE_READ,
    MENU_NOTES = BOOK_ACT_NOTES,
    MENU_EXPORT = BOOK_ACT_EXPORT,
    MENU_INFO = BOOK_ACT_INFO,
    MENU_HIDE = BOOK_ACT_HIDE,
    MENU_RESET = BOOK_ACT_RESET,
};
enum {
    LM_NEW_COLL = 1,
    LM_HABITS,
    LM_INSIGHTS,
    LM_VOCAB,
    LM_EXPORT,
    LM_THEME,
    LM_RELOAD,
    LM_UNHIDE,
    LM_FOLDER,
    LM_HELP,
    LM_DICT,
    LM_PLUGINS,
    LM_REMINDERS,
    LM_LANGUAGE,
    LM_ADD,
};
enum { CM_OPEN = 1, CM_RENAME, CM_DELETE };

LibState L;

static const char *const SORT_NAMES[SORT_MODES] = { N_("Recent"), N_("Title"), N_("Author"), N_("Progress") };
static const char *const FILTER_NAMES[4] = { N_("All"), N_("Unread"), N_("Reading"), N_("Finished") };

int lib_top_h(void)
{
    return S(56);
}

int lib_side_docked(void)
{
    return app.w >= S(900);
}

int lib_side_w(void)
{
    return lib_side_docked() || L.side_open ? S(264) : 0;
}

SDL_Rect lib_content(void)
{
    int x = lib_side_docked() ? lib_side_w() : 0;
    return (SDL_Rect){ x, lib_top_h(), app.w - x, app.h - lib_top_h() };
}

const char *lib_sort_name(void)
{
    return _(SORT_NAMES[CLAMP(db.set.lib_sort, 0, SORT_MODES - 1)]);
}

int lib_count(void)
{
    return L.shown.n;
}

Item *lib_item_by_path(const char *path)
{
    for (int i = 0; i < L.items.n; i++)
        if (!strcmp(L.items.v[i].path, path))
            return &L.items.v[i];
    return NULL;
}

Item *lib_item_at(int i)
{
    if (i < 0 || i >= L.shown.n)
        return NULL;
    return &L.items.v[L.shown.v[i]];
}

const char *lib_item_title(const Item *it)
{
    return it->rec->title ? it->rec->title : path_base(it->path);
}

static int category_of(const char *path, const BookRec *r)
{
    const char *e = path_ext(path);
    static const char *const COMICS[] = { ".cbz", ".cbr", ".cb7", ".cbt" };
    static const char *const DOCS[] = { ".pdf", ".xps", ".oxps", ".txt", ".html", ".htm", ".xhtml" };
    for (size_t i = 0; i < COUNTOF(COMICS); i++)
        if (!strcasecmp(e, COMICS[i]))
            return CAT_COMICS;
    for (size_t i = 0; i < COUNTOF(DOCS); i++)
        if (!strcasecmp(e, DOCS[i]))
            return !strcasecmp(e, ".pdf") && r && r->author && *r->author ? CAT_BOOKS : CAT_DOCS;
    return CAT_BOOKS;
}

int lib_category_count(int category)
{
    int n = 0;
    for (int i = 0; i < L.items.n; i++)
        n += !L.items.v[i].rec->hidden && (category == CAT_ALL || L.items.v[i].category == category);
    return n;
}

static void item_free(Item *it)
{
    free(it->path);
    free(it->sort_title);
    free(it->sort_author);
    if (it->cover)
        SDL_DestroyTexture(it->cover);
}

static void items_clear(void)
{
    for (int i = 0; i < L.items.n; i++)
        item_free(&L.items.v[i]);
    vec_free(&L.items);
    vec_free(&L.shown);
}

static void item_keys(Item *it)
{
    free(it->sort_title);
    free(it->sort_author);
    it->sort_title = fold_text(lib_item_title(it), NULL);
    it->sort_author = it->rec->author ? fold_text(it->rec->author, NULL) : NULL;
    it->category = category_of(it->path, it->rec);
}

static struct {
    int active, added, known;
    char first[PATH_MAX];
} imp;

static void import_mark(BookRec *rec)
{
    if (!imp.active)
        return;
    if (rec->hidden || !rec->imported) {
        if (!imp.added)
            snprintf(imp.first, sizeof imp.first, "%s", rec->path);
        imp.added++;
    } else {
        imp.known++;
        if (!imp.first[0])
            snprintf(imp.first, sizeof imp.first, "%s", rec->path);
    }
    rec->hidden = 0;
    rec->imported = 1;
}

static void add_item(const char *path)
{
    char real[PATH_MAX];
    if (!realpath(path, real))
        return;
    for (int i = 0; i < L.items.n; i++)
        if (!strcmp(L.items.v[i].path, real)) {
            import_mark(L.items.v[i].rec);
            return;
        }
    if (L.items.n >= MAX_ITEMS)
        return;
    Item it;
    memset(&it, 0, sizeof it);
    it.path = xstrdup(real);
    it.rec = store_book(real, 1);
    if (!it.rec->added)
        it.rec->added = now_unix();
    if (!it.rec->title)
        it.rec->title = path_stem(real);
    import_mark(it.rec);
    item_keys(&it);
    vec_push(&L.items, it);
}

static void scan(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    StrVec names = { 0 };
    struct dirent *e;
    while ((e = readdir(d)))
        if (e->d_name[0] != '.' && strcmp(e->d_name, "node_modules") != 0)
            vec_push(&names, xstrdup(e->d_name));
    closedir(d);
    for (int i = 0; i < names.n; i++) {
        char *p = path_join(dir, names.v[i]);
        struct stat st;
        if (stat(p, &st) == 0) {
            if (S_ISDIR(st.st_mode) && depth > 0)
                scan(p, depth - 1);
            else if (S_ISREG(st.st_mode) && doc_supported(names.v[i]))
                add_item(p);
        }
        free(p);
        free(names.v[i]);
    }
    vec_free(&names);
}

static int cmp_str(const char *a, const char *b)
{
    if (!a && !b)
        return 0;
    if (!a)
        return 1;
    if (!b)
        return -1;
    return strcmp(a, b);
}

static int cmp_items(const void *x, const void *y)
{
    const Item *a = &L.items.v[*(const int *)x], *b = &L.items.v[*(const int *)y];
    int c = 0;
    switch (db.set.lib_sort) {
    case SORT_RECENT: {
        long la = a->rec->opened ? a->rec->opened : 0, lb = b->rec->opened ? b->rec->opened : 0;
        if (la != lb)
            return la < lb ? 1 : -1;
        if (a->rec->added != b->rec->added)
            return a->rec->added < b->rec->added ? 1 : -1;
        break;
    }
    case SORT_AUTHOR:
        c = cmp_str(a->sort_author, b->sort_author);
        break;
    case SORT_PROGRESS: {
        float pa = a->rec->finished ? 2.0f : a->rec->progress, pb = b->rec->finished ? 2.0f : b->rec->progress;
        if (pa != pb)
            return pa < pb ? 1 : -1;
        break;
    }
    }
    if (c)
        return c;
    return cmp_str(a->sort_title, b->sort_title);
}

static int matches(const Item *it, const char *q)
{
    BookRec *r = it->rec;
    if (r->hidden)
        return 0;
    if (L.coll && !collection_has(L.coll, it->path))
        return 0;
    if (!L.coll && db.set.lib_category != CAT_ALL && it->category != db.set.lib_category)
        return 0;
    switch (db.set.lib_filter) {
    case FILTER_UNREAD:
        if (r->opened || r->finished)
            return 0;
        break;
    case FILTER_READING:
        if (!r->opened || r->finished)
            return 0;
        break;
    case FILTER_FINISHED:
        if (!r->finished)
            return 0;
        break;
    }
    if (q && *q)
        return strstr(it->sort_title, q) || (it->sort_author && strstr(it->sort_author, q));
    return 1;
}

void lib_refilter(void)
{
    Item *cur = lib_item_at(L.sel);
    char *keep = cur ? xstrdup(cur->path) : NULL;
    char *q = L.query[0] ? fold_text(L.query, NULL) : NULL;
    L.shown.n = 0;
    for (int i = 0; i < L.items.n; i++)
        if (matches(&L.items.v[i], q))
            vec_push(&L.shown, i);
    free(q);
    if (L.shown.n > 1)
        qsort(L.shown.v, (size_t)L.shown.n, sizeof *L.shown.v, cmp_items);
    L.sel = 0;
    if (keep)
        for (int i = 0; i < L.shown.n; i++)
            if (!strcmp(L.items.v[L.shown.v[i]].path, keep))
                L.sel = i;
    free(keep);
    books_ensure_visible();
    app.dirty = 1;
}

static void open_dir(const char *dir)
{
    items_clear();
    if (!realpath(dir, L.dir))
        snprintf(L.dir, sizeof L.dir, "%s", dir);
    scan(L.dir, SCAN_DEPTH);
    for (int i = 0; i < db.books.n; i++) {
        BookRec *b = db.books.v[i];
        if ((b->opened || b->imported) && path_is_file(b->path) && strncmp(b->path, L.dir, strlen(L.dir)) != 0)
            add_item(b->path);
    }
    L.scroll = 0;
    L.sel = 0;
    lib_refilter();
}

void library_init(const char *dir)
{
    L.hover = -1;
    if (db.set.lib_filter > FILTER_FINISHED)
        db.set.lib_filter = FILTER_ALL;
    open_dir(dir);
}

void library_shutdown(void)
{
    items_clear();
    free(L.menu_path);
    L.menu_path = NULL;
}

const char *library_dir(void)
{
    return L.dir;
}

void library_focus(const char *path)
{
    if (!lib_item_by_path(path))
        add_item(path);
    if (L.coll && !collection_has(L.coll, path))
        L.coll = NULL;
    lib_refilter();
    for (int i = 0; i < L.shown.n; i++)
        if (!strcmp(L.items.v[L.shown.v[i]].path, path))
            L.sel = i;
    books_ensure_visible();
}

static void expand_home(const char *text, char *out, size_t n)
{
    const char *home = getenv("HOME");
    if (text[0] == '~' && (text[1] == '/' || !text[1]))
        snprintf(out, n, "%s%s", home ? home : "", text + 1);
    else
        snprintf(out, n, "%s", text);
}

int library_import(const char *path)
{
    char buf[PATH_MAX];
    expand_home(path, buf, sizeof buf);
    int dir = path_is_dir(buf);
    if (!dir && !(path_is_file(buf) && doc_supported(buf)))
        return -1;
    memset(&imp, 0, sizeof imp);
    imp.active = 1;
    if (dir)
        scan(buf, SCAN_DEPTH);
    else
        add_item(buf);
    imp.active = 0;
    if (imp.added + imp.known == 0)
        return 0;
    store_touch();
    if (L.coll || db.set.lib_filter != FILTER_ALL || db.set.lib_category != CAT_ALL || L.query[0]) {
        L.coll = NULL;
        db.set.lib_filter = FILTER_ALL;
        db.set.lib_category = CAT_ALL;
        L.query[0] = 0;
    }
    if (L.page != PAGE_BOOKS)
        lib_set_page(PAGE_BOOKS);
    library_focus(imp.first);
    return imp.added;
}

static int import_total, import_bad, import_known;

static void import_begin(void)
{
    import_total = import_bad = import_known = 0;
}

static void import_one(const char *path)
{
    int n = library_import(path);
    if (n < 0)
        import_bad++;
    else if (n == 0)
        import_known++;
    else
        import_total += n;
}

static void import_report(const char *last)
{
    if (import_total)
        gfx_toast(trn("%d book added to the library", "%d books added to the library", import_total), import_total);
    else if (import_known)
        gfx_toast("%s", _("Already in the library"));
    else if (import_bad)
        gfx_toast(_("Unsupported file: %s"), last ? path_base(last) : "");
    else
        gfx_toast("%s", _("No books found"));
    app.dirty = 1;
}

void library_import_drop(const char *path, int fresh)
{
    if (fresh)
        import_begin();
    import_one(path);
    import_report(path);
}

static void add_typed(void *ctx, const char *text)
{
    if (str_empty(text))
        return;
    import_begin();
    import_one(text);
    import_report(text);
}

static void add_input(void)
{
    input_open(_("Add books"), _("Path to a file (PDF, EPUB, CBZ, MOBI…) or a folder"), "", INPUT_TEXT,
               add_typed, NULL);
}

static void add_picked(void *ctx, char **paths, int count)
{
    if (count < 0) {
        add_input();
        return;
    }
    if (!count)
        return;
    import_begin();
    for (int i = 0; i < count; i++)
        import_one(paths[i]);
    import_report(paths[count - 1]);
}

void library_add_books(void)
{
    if (picker_busy()) {
        gfx_toast("%s", _("The file chooser is already open"));
        return;
    }
    if (!picker_open(PICK_FILES, _("Add books to the library"), L.dir, add_picked, NULL))
        add_input();
}

void library_refresh_book(const char *path)
{
    Item *it = lib_item_by_path(path);
    if (it)
        item_keys(it);
}

void lib_open_item(int i)
{
    Item *it = lib_item_at(i);
    if (it && !reader_open(it->path))
        gfx_toast(_("Could not open \"%s\""), lib_item_title(it));
}

void lib_open_path(const char *path, int page)
{
    if (!reader_open(path)) {
        gfx_toast(_("Could not open the book"));
        return;
    }
    if (page >= 0)
        reader_jump(page);
}

void lib_set_page(LibPage p)
{
    L.page = p;
    L.side_open = 0;
    L.hover = -1;
    if (p == PAGE_NOTES)
        notebook_reset();
    app.dirty = 1;
}

void lib_set_category(int c)
{
    db.set.lib_category = CLAMP(c, 0, CAT_MODES - 1);
    L.coll = NULL;
    L.sel = 0;
    L.scroll = 0;
    store_touch();
    lib_set_page(PAGE_BOOKS);
    lib_refilter();
}

void lib_enter_collection(Collection *c)
{
    L.coll = c;
    L.sel = 0;
    L.scroll = 0;
    lib_set_page(PAGE_BOOKS);
    lib_refilter();
}

void lib_focus_search(int on)
{
    L.search_focus = on;
    if (on && L.page == PAGE_HABITS)
        lib_set_page(PAGE_BOOKS);
    app.dirty = 1;
}

void lib_set_query(const char *q)
{
    snprintf(L.query, sizeof L.query, "%s", q);
    L.scroll = 0;
    if (L.page == PAGE_NOTES)
        notebook_reset();
    else
        lib_refilter();
    app.dirty = 1;
}

static void filter_chosen(void *ctx, int id)
{
    db.set.lib_filter = CLAMP(id, 0, FILTER_FINISHED);
    store_touch();
    L.scroll = 0;
    lib_set_page(PAGE_BOOKS);
    lib_refilter();
}

void lib_filter_menu(int x, int y)
{
    MenuSheet *m = menu_new(_("Filter by status"), filter_chosen, NULL);
    for (int i = 0; i < 4; i++)
        menu_add_check(m, i, _(FILTER_NAMES[i]), db.set.lib_filter == i);
    if (x >= 0)
        menu_anchor(m, x, y);
    menu_show(m);
}

static void sort_chosen(void *ctx, int id)
{
    db.set.lib_sort = CLAMP(id, 0, SORT_MODES - 1);
    store_touch();
    lib_refilter();
}

void lib_sort_menu(int x, int y)
{
    MenuSheet *m = menu_new(_("Sort by"), sort_chosen, NULL);
    static const char *const LABELS[SORT_MODES] = { N_("Recent"), N_("Title"), N_("Author"), N_("Reading progress") };
    for (int i = 0; i < SORT_MODES; i++)
        menu_add_check(m, i, _(LABELS[i]), db.set.lib_sort == i);
    if (x >= 0)
        menu_anchor(m, x, y);
    menu_show(m);
}

static void view_chosen(void *ctx, int id)
{
    db.set.lib_view = id ? LIB_LIST : LIB_GRID;
    store_touch();
    books_ensure_visible();
    app.dirty = 1;
}

void lib_view_menu(int x, int y)
{
    MenuSheet *m = menu_new(_("View"), view_chosen, NULL);
    menu_add_check(m, 0, _("Grid"), db.set.lib_view == LIB_GRID);
    menu_add_check(m, 1, _("List"), db.set.lib_view == LIB_LIST);
    if (x >= 0)
        menu_anchor(m, x, y);
    menu_show(m);
}

static void create_collection(void *ctx, const char *name)
{
    char buf[256];
    snprintf(buf, sizeof buf, "%s", name);
    squash_space(buf);
    if (!buf[0])
        return;
    if (store_collection(buf, 0)) {
        gfx_toast(_("The collection \"%s\" already exists"), buf);
        return;
    }
    Collection *c = store_collection(buf, 1);
    const char *path = ctx;
    if (path) {
        collection_toggle(c, path);
        gfx_toast(_("Added to \"%s\""), buf);
    } else {
        gfx_toast(_("Collection \"%s\" created"), buf);
    }
    db.set.side_collections = 1;
    lib_refilter();
}

void lib_new_collection(void)
{
    input_open(_("New collection"), _("Collection name"), "", INPUT_TEXT, create_collection, NULL);
}

static void collection_chosen(void *ctx, int id)
{
    if (!L.menu_path)
        return;
    if (id < 0) {
        input_open(_("New collection"), _("Collection name"), "", INPUT_TEXT, create_collection, L.menu_path);
        return;
    }
    if (id >= db.colls.n)
        return;
    Collection *c = db.colls.v[id];
    int added = collection_toggle(c, L.menu_path);
    gfx_toast(added ? _("Added to \"%s\"") : _("Removed from \"%s\""), c->name);
    lib_refilter();
}

static void open_collection_picker(const char *path)
{
    str_set(&L.menu_path, path);
    MenuSheet *m = menu_new(_("Add to collection"), collection_chosen, NULL);
    for (int i = 0; i < db.colls.n; i++)
        menu_add_check(m, i, db.colls.v[i]->name, collection_has(db.colls.v[i], path));
    menu_add_separator(m);
    menu_add(m, -1, _("New collection…"), "N");
    menu_show(m);
}

static void hide_confirmed(void *ctx)
{
    BookRec *b = L.menu_path ? store_book(L.menu_path, 0) : NULL;
    if (!b)
        return;
    b->hidden = 1;
    b->imported = 0;
    store_touch();
    lib_refilter();
    gfx_toast(_("Removed from library (the file was kept)"));
}

static void book_chosen(void *ctx, int id)
{
    BookRec *b = L.menu_path ? store_book(L.menu_path, 0) : NULL;
    if (!b)
        return;
    char out[PATH_MAX];
    switch (id) {
    case MENU_OPEN: lib_open_path(b->path, -1); break;
    case MENU_COLLECTION: open_collection_picker(b->path); break;
    case MENU_TOGGLE_READ:
        if (b->finished) {
            b->finished = 0;
            b->finished_at = 0;
            gfx_toast(_("Marked as unread"));
        } else {
            b->finished = 1;
            b->finished_at = now_unix();
            if (!b->opened)
                b->opened = now_unix();
            gfx_toast(_("Marked as read"));
            habits_after_reading();
        }
        store_touch();
        lib_refilter();
        break;
    case MENU_RESET:
        book_reset_progress(b);
        lib_refilter();
        gfx_toast(_("Progress cleared"));
        break;
    case MENU_NOTES:
        if (reader_open(b->path))
            reader_show_notes();
        break;
    case MENU_EXPORT:
        if (export_notebook(b, out, sizeof out) >= 0)
            gfx_toast(_("Notes exported to %s"), out);
        else
            gfx_toast(_("Failed to export notes"));
        break;
    case MENU_INFO: book_info_open(b); break;
    case MENU_HIDE: confirm_open(_("Remove this book from the library?"), _("Remove"), hide_confirmed, NULL); break;
    }
}

void lib_book_action(int i, int id)
{
    Item *it = lib_item_at(i);
    if (!it)
        return;
    str_set(&L.menu_path, it->path);
    book_chosen(NULL, id);
}

void lib_book_menu(int i, int x, int y)
{
    Item *it = lib_item_at(i);
    if (!it)
        return;
    str_set(&L.menu_path, it->path);
    BookRec *b = it->rec;
    MenuSheet *m = menu_new(lib_item_title(it), book_chosen, NULL);
    menu_add(m, MENU_OPEN, _("Open"), _("Enter"));
    menu_add(m, MENU_COLLECTION, _("Add to collection…"), "K");
    menu_add(m, MENU_TOGGLE_READ, b->finished ? _("Mark as unread") : _("Mark as read"), "L");
    if (b->opened)
        menu_add(m, MENU_RESET, _("Start over"), NULL);
    menu_add_separator(m);
    char notes[64];
    snprintf(notes, sizeof notes, _("Notes and highlights (%d)"), b->ann.n);
    menu_add(m, MENU_NOTES, notes, NULL);
    if (!b->ann.n)
        menu_disable_last(m);
    menu_add(m, MENU_EXPORT, _("Export notes (Markdown)"), NULL);
    if (!b->ann.n)
        menu_disable_last(m);
    menu_add(m, MENU_INFO, _("Book information"), "I");
    menu_add_separator(m);
    menu_add(m, MENU_HIDE, _("Remove from library"), _("Del"));
    if (x >= 0)
        menu_anchor(m, x, y);
    menu_show(m);
}

static void rename_collection(void *ctx, const char *name)
{
    Collection *c = ctx;
    char buf[256];
    snprintf(buf, sizeof buf, "%s", name);
    squash_space(buf);
    if (!buf[0] || !c)
        return;
    if (store_collection(buf, 0)) {
        gfx_toast(_("The collection \"%s\" already exists"), buf);
        return;
    }
    str_set(&c->name, buf);
    store_touch();
    app.dirty = 1;
}

static void delete_collection(void *ctx)
{
    Collection *c = ctx;
    if (L.coll == c)
        L.coll = NULL;
    store_remove_collection(c);
    lib_refilter();
    gfx_toast(_("Collection deleted (the books were kept)"));
}

static void coll_chosen(void *ctx, int id)
{
    Collection *c = L.menu_coll;
    if (!c)
        return;
    if (id == CM_OPEN)
        lib_enter_collection(c);
    else if (id == CM_RENAME)
        input_open(_("Rename collection"), _("New name"), c->name, INPUT_TEXT, rename_collection, c);
    else if (id == CM_DELETE)
        confirm_open(_("Delete this collection?"), _("Delete"), delete_collection, c);
}

void lib_collection_menu(Collection *c, int x, int y)
{
    if (!c)
        return;
    L.menu_coll = c;
    MenuSheet *m = menu_new(c->name, coll_chosen, NULL);
    menu_add(m, CM_OPEN, _("Open"), _("Enter"));
    menu_add(m, CM_RENAME, _("Rename…"), NULL);
    menu_add(m, CM_DELETE, _("Delete collection"), NULL);
    if (x >= 0)
        menu_anchor(m, x, y);
    menu_show(m);
}

static void change_folder(void *ctx, const char *text)
{
    char buf[PATH_MAX];
    expand_home(text, buf, sizeof buf);
    if (!path_is_dir(buf)) {
        gfx_toast(_("Folder not found"));
        return;
    }
    open_dir(buf);
    gfx_toast(trn("%d book in %s", "%d books in %s", L.shown.n), L.shown.n, L.dir);
}

static void folder_input(void)
{
    input_open(_("Library folder"), _("Path to the folder with books"), L.dir, INPUT_TEXT, change_folder, NULL);
}

static void folder_picked(void *ctx, char **paths, int count)
{
    if (count < 0)
        folder_input();
    else if (count > 0)
        change_folder(NULL, paths[0]);
}

static void choose_folder(void)
{
    if (picker_busy()) {
        gfx_toast("%s", _("The file chooser is already open"));
        return;
    }
    if (!picker_open(PICK_FOLDER, _("Choose the library folder"), L.dir, folder_picked, NULL))
        folder_input();
}

static void export_all(void)
{
    char out[PATH_MAX];
    int n = export_clippings(out, sizeof out);
    if (n < 0)
        gfx_toast(_("Export failed"));
    else
        gfx_toast(trn("%d clipping exported to My Clippings.txt", "%d clippings exported to My Clippings.txt", n), n);
}

static void main_menu_chosen(void *ctx, int id)
{
    switch (id) {
    case LM_NEW_COLL: lib_new_collection(); break;
    case LM_HABITS: lib_set_page(PAGE_HABITS); break;
    case LM_REMINDERS: habits_settings_open(); break;
    case LM_INSIGHTS: insights_open(); break;
    case LM_VOCAB: vocab_open(); break;
    case LM_PLUGINS: plugins_menu_open(KINDC_SCOPE_LIBRARY, NULL, -1, -1); break;
    case LM_EXPORT: export_all(); break;
    case LM_THEME: gfx_cycle_theme(); break;
    case LM_RELOAD: {
        char dir[PATH_MAX];
        snprintf(dir, sizeof dir, "%s", L.dir);
        open_dir(dir);
        gfx_toast(trn("%d book found", "%d books found", L.shown.n), L.shown.n);
        break;
    }
    case LM_UNHIDE: {
        int n = 0;
        for (int i = 0; i < db.books.n; i++)
            if (db.books.v[i]->hidden) {
                db.books.v[i]->hidden = 0;
                n++;
            }
        store_touch();
        lib_refilter();
        gfx_toast(trn("%d book restored", "%d books restored", n), n);
        break;
    }
    case LM_FOLDER: choose_folder(); break;
    case LM_ADD: library_add_books(); break;
    case LM_HELP: help_open(0); break;
    case LM_LANGUAGE: lib_language_menu(app.w - S(330), lib_top_h()); break;
    case LM_DICT: {
        char msg[PATH_MAX + 512];
        snprintf(msg, sizeof msg,
                 _("Kindc uses dictionaries in StarDict format (.ifo, .idx, .dict or .dict.dz).\n"
                 "\n"
                 "Copy the dictionary folders to:\n"
                 "%s\n"
                 "\n"
                 "~/.stardict/dic and /usr/share/stardict/dic are also read.\n"
                 "\n"
                 "When you double-click a word, or select it, the definition appears at the bottom of the screen and the word is added to the Vocabulary Builder."),
                 dict_user_dir());
        text_open(_("Dictionaries"), NULL, msg);
        break;
    }
    }
}

static void language_chosen(void *ctx, int id)
{
    const char *code = id > 0 ? i18n_code(id - 1) : "";
    snprintf(db.set.language, sizeof db.set.language, "%s", code ? code : "");
    store_touch();
    i18n_set(db.set.language);
    sheet_relayout();
    lib_refilter();
    app.dirty = 1;
    gfx_toast(_("Language: %s"), i18n_name_of(i18n_current()));
}

void lib_language_menu(int x, int y)
{
    MenuSheet *m = menu_new(_("Language"), language_chosen, NULL);
    char autoname[160];
    snprintf(autoname, sizeof autoname, _("Automatic (%s)"), i18n_name_of(i18n_resolve("")));
    menu_add_check(m, 0, autoname, !db.set.language[0]);
    for (int i = 0; i < i18n_count(); i++)
        menu_add_check(m, i + 1, i18n_name(i), db.set.language[0] && !strcmp(db.set.language, i18n_code(i)));
    if (x >= 0)
        menu_anchor(m, x, y);
    menu_show(m);
}

void lib_main_menu(int x, int y)
{
    MenuSheet *m = menu_new(NULL, main_menu_chosen, NULL);
    menu_add(m, LM_ADD, _("Add books…"), "Ctrl+O");
    menu_add(m, LM_FOLDER, _("Change library folder…"), NULL);
    menu_add_separator(m);
    menu_add(m, LM_HABITS, _("Reading habits"), "G");
    menu_add(m, LM_REMINDERS, _("Goals and reminders…"), NULL);
    menu_add(m, LM_INSIGHTS, _("Reading insights"), _("Shift+I"));
    menu_add(m, LM_VOCAB, _("Vocabulary Builder"), "W");
    menu_add_separator(m);
    menu_add(m, LM_NEW_COLL, _("New collection…"), "N");
    menu_add(m, LM_EXPORT, _("Export highlights (My Clippings)"), "E");
    menu_add(m, LM_DICT, _("Dictionaries…"), NULL);
    menu_add(m, LM_PLUGINS, _("Plugins…"), "P");
    menu_add_separator(m);
    menu_add(m, LM_THEME, _("Change theme"), "M");
    menu_add(m, LM_LANGUAGE, _("Language…"), NULL);
    menu_add(m, LM_RELOAD, _("Reload"), "R");
    menu_add(m, LM_UNHIDE, _("Restore removed books"), NULL);
    menu_add(m, LM_HELP, _("Shortcuts"), "?");
    if (x >= 0)
        menu_anchor(m, x, y);
    menu_show(m);
}

void lib_cover_size(int *w, int *h)
{
    *w = S(152);
    *h = S(218);
}

int lib_progress(const BookRec *r, char *out, size_t n)
{
    if (r->finished) {
        snprintf(out, n, "%s", _("Completed"));
        return 100;
    }
    if (r->opened) {
        int pct = CLAMP((int)lroundf(r->progress * 100), 0, 100);
        snprintf(out, n, "%d%%", pct);
        return pct;
    }
    snprintf(out, n, "%s", _("New"));
    return -1;
}

void lib_draw_cover(const Item *it, int bx, int by, int bw, int bh, int bottom_align, int lifted)
{
    const Theme *t = theme();
    int dx = bx, dy = by, dw = bw, dh = bh;
    if (it->cover) {
        float sc = fminf((float)bw / it->cw, (float)bh / it->ch);
        dw = (int)(it->cw * sc);
        dh = (int)(it->ch * sc);
        dx = bx + (bw - dw) / 2;
        dy = bottom_align ? by + bh - dh : by + (bh - dh) / 2;
    } else {
        dw = MIN(bw, bh * 2 / 3);
        dx = bx + (bw - dw) / 2;
    }
    if (lifted)
        dy -= S(4);
    int rad = MAX(S(4), MIN(dw, dh) / 40);
    gfx_soft_shadow(dx, dy, dw, dh, rad, lifted ? S(18) : S(12), lifted ? S(8) : S(4), (Uint8)(gfx_is_dark() ? 150 : lifted ? 70 : 52));
    if (it->cover) {
        gfx_round_image(it->cover, dx, dy, dw, dh, rad);
    } else {
        gfx_round(dx, dy, dw, dh, rad, gfx_mix(t->accent, t->paper, 0.82f));
        gfx_round(dx, dy, S(10), dh, rad, gfx_mix(t->accent, t->paper, 0.55f));
        gfx_fill(dx + S(6), dy, S(4), dh, gfx_mix(t->accent, t->paper, 0.82f));
        gfx_text_box(app.f_bold, lib_item_title(it), dx + S(16), dy + S(20), dw - S(26), 5, t->text);
        if (it->rec->author)
            gfx_text_box(app.f_small, it->rec->author, dx + S(16), dy + dh - S(44), dw - S(26), 2, t->dim);
    }
    gfx_round_frame(dx, dy, dw, dh, rad, 1, (SDL_Color){ 0, 0, 0, 26 });
    if (it->rec->finished) {
        int r = S(11);
        gfx_disc((float)(dx + dw - r - S(6)), (float)(dy + r + S(6)), (float)r + S(2), (SDL_Color){ 255, 255, 255, 255 });
        gfx_disc((float)(dx + dw - r - S(6)), (float)(dy + r + S(6)), (float)r, (SDL_Color){ 52, 199, 89, 255 });
        gfx_icon(ICON_CHECK, dx + dw - r - S(6), dy + r + S(6), S(13), (SDL_Color){ 255, 255, 255, 255 });
    }
}

static void load_cover(Item *it)
{
    int cw, ch;
    lib_cover_size(&cw, &ch);
    long size = 0, mtime = 0;
    path_stat(it->path, &size, &mtime);
    BookRec *r = it->rec;
    int meta_ok = r->format && r->size == size && r->mtime == mtime;
    Bitmap bm;
    memset(&bm, 0, sizeof bm);
    int ok = meta_ok && cover_cache_load(it->path, size, mtime, cw, ch, &bm);
    if (!ok) {
        DocInfo info;
        memset(&info, 0, sizeof info);
        ok = doc_peek(it->path, cw, ch, &bm, &info);
        if (info.title) {
            str_set(&r->title, info.title);
            str_set(&r->author, info.author);
            str_set(&r->format, info.format);
            if (!r->opened || r->pages <= 0)
                r->pages = info.pages;
            r->size = size;
            r->mtime = mtime;
            store_touch();
            item_keys(it);
        }
        doc_info_free(&info);
        if (ok)
            cover_cache_save(it->path, size, mtime, cw, ch, &bm);
    }
    if (ok) {
        it->cover = gfx_texture(&bm);
        it->cw = bm.w;
        it->ch = bm.h;
        bitmap_free(&bm);
    }
    it->status = it->cover ? 1 : 2;
}

static int lib_idle(void)
{
    int idx = books_next_cover();
    for (int i = 0; i < L.items.n && idx < 0; i++)
        if (!L.items.v[i].status && !L.items.v[i].rec->hidden)
            idx = i;
    if (idx < 0)
        return 0;
    load_cover(&L.items.v[idx]);
    lib_refilter();
    app.dirty = 1;
    return 1;
}

static void search_type(const char *text)
{
    char buf[sizeof L.query];
    snprintf(buf, sizeof buf, "%s%s", L.query, text);
    lib_set_query(buf);
}

static void search_backspace(void)
{
    size_t n = strlen(L.query);
    if (!n)
        return;
    while (n > 0 && ((unsigned char)L.query[n - 1] & 0xC0) == 0x80)
        n--;
    if (n > 0)
        n--;
    char buf[sizeof L.query];
    snprintf(buf, sizeof buf, "%.*s", (int)n, L.query);
    lib_set_query(buf);
}

static int search_key(SDL_Keycode k, Uint16 mod)
{
    switch (k) {
    case SDLK_BACKSPACE: search_backspace(); return 1;
    case SDLK_ESCAPE:
        lib_focus_search(0);
        lib_set_query("");
        return 1;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_DOWN:
    case SDLK_TAB:
        lib_focus_search(0);
        return 1;
    case SDLK_u:
        if (mod & KMOD_CTRL) {
            lib_set_query("");
            return 1;
        }
        return 1;
    case SDLK_v:
        if (mod & KMOD_CTRL) {
            char *clip = SDL_GetClipboardText();
            if (clip) {
                squash_space(clip);
                search_type(clip);
                SDL_free(clip);
            }
        }
        return 1;
    }
    return k != SDLK_F1 && k != SDLK_F10;
}

static void page_scroll(int dy)
{
    if (L.page == PAGE_NOTES)
        notebook_scroll(dy);
    else if (L.page == PAGE_HABITS)
        habits_page_scroll(dy);
    else
        books_scroll(dy);
}

static int page_key(SDL_Keycode k, Uint16 mod)
{
    if (L.page == PAGE_NOTES)
        return notebook_key(k, mod);
    if (L.page == PAGE_HABITS)
        return habits_page_key(k, mod);
    return books_key(k, mod);
}

static void global_key(SDL_Keycode k, Uint16 mod)
{
    int shift = (mod & KMOD_SHIFT) != 0;
    switch (k) {
    case SDLK_SLASH:
        if (!shift) {
            L.swallow_text = 1;
            lib_focus_search(1);
        }
        break;
    case SDLK_F10:
    case SDLK_MENU:
    case SDLK_APPLICATION: lib_main_menu(app.w - S(320), lib_top_h()); break;
    case SDLK_1: case SDLK_2: case SDLK_3: case SDLK_4: lib_set_category(k - SDLK_1); break;
    case SDLK_v: view_chosen(NULL, db.set.lib_view == LIB_GRID); break;
    case SDLK_s: lib_sort_menu(-1, -1); break;
    case SDLK_f: lib_filter_menu(-1, -1); break;
    case SDLK_n: lib_new_collection(); break;
    case SDLK_o: lib_set_page(L.page == PAGE_NOTES ? PAGE_BOOKS : PAGE_NOTES); break;
    case SDLK_g: lib_set_page(L.page == PAGE_HABITS ? PAGE_BOOKS : PAGE_HABITS); break;
    case SDLK_i:
        if (shift || L.page != PAGE_BOOKS || !lib_item_at(L.sel))
            insights_open();
        else
            book_info_open(lib_item_at(L.sel)->rec);
        break;
    case SDLK_w: vocab_open(); break;
    case SDLK_p: plugins_menu_open(KINDC_SCOPE_LIBRARY, NULL, -1, -1); break;
    case SDLK_e: export_all(); break;
    case SDLK_m: gfx_cycle_theme(); break;
    case SDLK_r: main_menu_chosen(NULL, LM_RELOAD); break;
    case SDLK_h:
    case SDLK_F1: help_open(0); break;
    case SDLK_BACKSPACE:
    case SDLK_ESCAPE:
        if (L.side_open) {
            L.side_open = 0;
        } else if (L.query[0]) {
            lib_set_query("");
        } else if (L.page != PAGE_BOOKS) {
            lib_set_page(PAGE_BOOKS);
        } else if (L.coll) {
            L.coll = NULL;
            lib_refilter();
        } else if (db.set.lib_filter != FILTER_ALL) {
            filter_chosen(NULL, FILTER_ALL);
        } else if (k == SDLK_ESCAPE) {
            app.running = 0;
        }
        app.dirty = 1;
        break;
    case SDLK_q: app.running = 0; break;
    }
}

static void lib_event(const SDL_Event *e)
{
    int mx, my;
    switch (e->type) {
    case SDL_KEYDOWN: {
        SDL_Keycode k = e->key.keysym.sym;
        Uint16 mod = e->key.keysym.mod;
        if (k == SDLK_o && (mod & KMOD_CTRL)) {
            library_add_books();
            return;
        }
        if (L.search_focus && search_key(k, mod)) {
            app.dirty = 1;
            return;
        }
        if (k == SDLK_f && (mod & KMOD_CTRL)) {
            lib_focus_search(1);
            return;
        }
        if (page_key(k, mod))
            return;
        global_key(k, mod);
        break;
    }
    case SDL_TEXTINPUT:
        if (L.swallow_text) {
            L.swallow_text = 0;
            if (!strcmp(e->text.text, "/"))
                break;
        }
        if (L.search_focus)
            search_type(e->text.text);
        else if (!strcmp(e->text.text, "?"))
            help_open(0);
        break;
    case SDL_MOUSEWHEEL:
        gfx_mouse(e, &mx, &my);
        if (shell_hit_side(mx, my))
            shell_scroll(-e->wheel.y * S(60));
        else
            page_scroll(-e->wheel.y * S(90));
        break;
    case SDL_MOUSEMOTION:
        gfx_mouse(e, &mx, &my);
        L.mouse_x = mx;
        L.mouse_y = my;
        if (L.page == PAGE_BOOKS && books_hover(mx, my))
            app.dirty = 1;
        break;
    case SDL_MOUSEBUTTONUP: {
        gfx_mouse(e, &mx, &my);
        int was_focus = L.search_focus;
        if (shell_click(mx, my, e->button.button))
            break;
        if (was_focus)
            lib_focus_search(0);
        if (L.side_open) {
            L.side_open = 0;
            app.dirty = 1;
            break;
        }
        SDL_Rect area = lib_content();
        if (L.page == PAGE_NOTES)
            notebook_click(area, mx, my, e->button.button);
        else if (L.page == PAGE_HABITS)
            habits_page_click(area, mx, my, e->button.button);
        else
            books_click(area, mx, my, e->button.button);
        break;
    }
    }
}

static void lib_draw(void)
{
    const Theme *t = theme();
    SDL_SetRenderDrawColor(app.ren, t->canvas.r, t->canvas.g, t->canvas.b, 255);
    SDL_RenderClear(app.ren);
    SDL_Rect area = lib_content();
    SDL_RenderSetClipRect(app.ren, &area);
    if (L.page == PAGE_NOTES)
        notebook_draw(area);
    else if (L.page == PAGE_HABITS)
        habits_page_draw(area);
    else
        books_draw(area);
    SDL_RenderSetClipRect(app.ren, NULL);
    shell_draw();
}

static void lib_enter(void)
{
    SDL_SetWindowTitle(app.win, "Kindc");
    lib_refilter();
}

static void lib_resize(void)
{
    if (lib_side_docked())
        L.side_open = 0;
    books_ensure_visible();
}

const View LIBRARY_VIEW = {
    .name = "library",
    .enter = lib_enter,
    .event = lib_event,
    .draw = lib_draw,
    .idle = lib_idle,
    .resize = lib_resize,
};
