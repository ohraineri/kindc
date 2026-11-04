#ifndef KINDC_CORE_EXPORT_H
#define KINDC_CORE_EXPORT_H

#include "store.h"

int export_clippings(char *out_path, size_t n);
int export_notebook(const BookRec *b, char *out_path, size_t n);

int cover_cache_load(const char *path, long size, long mtime, int max_w, int max_h, Bitmap *out);
void cover_cache_save(const char *path, long size, long mtime, int max_w, int max_h, const Bitmap *bm);

#endif
