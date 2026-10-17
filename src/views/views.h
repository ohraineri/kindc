#ifndef KINDC_VIEWS_H
#define KINDC_VIEWS_H

#include "ui/widgets.h"

void library_init(const char *dir);
void library_shutdown(void);
void library_focus(const char *path);
void library_refresh_book(const char *path);
const char *library_dir(void);
int library_import(const char *path);
void library_import_drop(const char *path, int fresh);
void library_add_books(void);

int reader_open(const char *path);
int reader_attach(Doc *d, const char *path);
void reader_show_notes(void);
void reader_shutdown(void);
const char *reader_path(void);
const BookRec *reader_book(void);
int reader_current_page(void);
char *reader_page_text(int page);
int reader_jump(int page);
int reader_jump_annot(int index);

void plugins_manager_open(void);
void plugins_menu_open(int scope, const char *selection, int x, int y);
int plugins_drop_file(const char *path);

void habits_ui_tick(void);
void habits_after_reading(void);

void insights_open(void);
void vocab_open(void);
void help_open(int in_reader);
void book_info_open(const BookRec *b);

#endif
