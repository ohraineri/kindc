#ifndef KINDC_CORE_STORE_H
#define KINDC_CORE_STORE_H

#include "document.h"
#include "util.h"

typedef enum {
    ANN_BOOKMARK,
    ANN_HIGHLIGHT,
    ANN_NOTE,
} AnnKind;

enum { HL_YELLOW, HL_BLUE, HL_PINK, HL_ORANGE, HL_COLORS };

typedef struct {
    AnnKind kind;
    int color;
    long created;
    long mark;
    int page;
    unsigned layout;
    DPoint a, b;
    char *text;
    char *note;
} Annot;

typedef struct {
    char *path;
    char *title;
    char *author;
    char *format;
    long mark;
    int page;
    int pages;
    float progress;
    long opened;
    long added;
    long finished_at;
    int finished;
    int rating;
    int hidden;
    int imported;
    long seconds;
    long size;
    long mtime;
    VEC(Annot) ann;
} BookRec;

typedef struct {
    char *name;
    long created;
    VEC(char *) members;
} Collection;

typedef struct {
    char *word;
    char *context;
    char *book;
    long when;
    int mastered;
    int lookups;
} VocabEntry;

typedef struct {
    int day;
    long seconds;
    int pages;
} DayStat;

typedef enum { PROG_PAGE, PROG_LOCATION, PROG_CHAPTER_TIME, PROG_BOOK_TIME, PROG_NONE, PROG_MODES } ProgressMode;
typedef enum { LIB_GRID, LIB_LIST } LibView;
typedef enum { SORT_RECENT, SORT_TITLE, SORT_AUTHOR, SORT_PROGRESS, SORT_MODES } LibSort;
typedef enum { FILTER_ALL, FILTER_UNREAD, FILTER_READING, FILTER_FINISHED, FILTER_COLLECTIONS, FILTER_MODES } LibFilter;
typedef enum { CAT_ALL, CAT_BOOKS, CAT_COMICS, CAT_DOCS, CAT_MODES } LibCategory;

typedef struct {
    int theme;
    int fit_width;
    int crop;
    int font_size;
    int font_face;
    int line_spacing;
    int margins;
    int align;
    int columns;
    int brightness;
    int warmth;
    int progress_mode;
    int show_clock;
    int lib_view;
    int lib_sort;
    int lib_filter;
    int lib_category;
    int goal_minutes;
    int year_goal;
    int remind_on;
    int remind_hour;
    int remind_minute;
    int remind_streak;
    int remind_weekly;
    int side_library;
    int side_collections;
    char language[32];
    double cps;
    double spp;
} Settings;

typedef struct {
    char *id;
    int enabled;
} PluginPref;

typedef struct {
    char *id;
    char *key;
    char *value;
} PluginKV;

typedef struct {
    char *id;
    long when;
} Badge;

typedef struct {
    Settings set;
    VEC(BookRec *) books;
    VEC(Collection *) colls;
    VEC(VocabEntry) vocab;
    VEC(DayStat) days;
    VEC(PluginPref) plugins;
    VEC(Badge) badges;
    VEC(PluginKV) plugin_kv;
    int dirty;
    double dirty_at;
} Store;

extern Store db;

void store_load(void);
void store_save(void);
void store_touch(void);
int store_autosave(void);
void store_free(void);
const char *store_file(void);

long store_badge(const char *id);
int store_award_badge(const char *id);

int store_plugin_enabled(const char *id);
void store_set_plugin_enabled(const char *id, int enabled);
const char *store_plugin_get(const char *id, const char *key);
void store_plugin_set(const char *id, const char *key, const char *value);
void store_plugin_forget(const char *id);

BookRec *store_book(const char *path, int create);
int store_book_index(const BookRec *b);

Annot *book_add_annot(BookRec *b, const Annot *a);
void book_remove_annot(BookRec *b, int i);
int book_bookmark_at(const BookRec *b, int page, long mark);
int book_count_kind(const BookRec *b, AnnKind kind);
void book_sort_annots(BookRec *b);
void book_reset_progress(BookRec *b);

Collection *store_collection(const char *name, int create);
void store_remove_collection(Collection *c);
int collection_has(const Collection *c, const char *path);
int collection_toggle(Collection *c, const char *path);
int collection_count_present(const Collection *c);

VocabEntry *store_add_vocab(const char *word, const char *context, const char *book);
void store_remove_vocab(int i);

void store_log_reading(long seconds, int pages);
DayStat *store_day(int day, int create);

#endif
