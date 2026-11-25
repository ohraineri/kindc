#ifndef KINDC_CORE_I18N_H
#define KINDC_CORE_I18N_H

#include <stddef.h>

#define _(s) tr(s)
#define N_(s) (s)

typedef struct Catalog Catalog;

const char *tr(const char *msgid) __attribute__((format_arg(1)));
const char *trn(const char *singular, const char *plural, long n) __attribute__((format_arg(1), format_arg(2)));
const char *trc(const char *context, const char *msgid) __attribute__((format_arg(2)));
char *trnf(char *buf, size_t size, const char *singular, const char *plural, long n);

Catalog *catalog_parse(const char *text, size_t len, const char *origin);
Catalog *catalog_load(const char *path);
void catalog_free(Catalog *c);
const char *catalog_tr(const Catalog *c, const char *context, const char *msgid);
const char *catalog_trn(const Catalog *c, const char *singular, const char *plural, long n);
const char *catalog_language(const Catalog *c);
const char *catalog_name(const Catalog *c);
int catalog_size(const Catalog *c);
int catalog_rejected(const Catalog *c);

void i18n_init(const char *preferred);
void i18n_shutdown(void);
void i18n_retire(Catalog *c);
int i18n_set(const char *code);
const char *i18n_current(void);
const char *i18n_resolve(const char *preferred);
int i18n_count(void);
const char *i18n_code(int i);
const char *i18n_name(int i);
const char *i18n_name_of(const char *code);
const char *i18n_user_dir(void);
const char *i18n_lookup_dirs(const char *root, const char *code, char *out, size_t n);
int i18n_format_compatible(const char *source, const char *translation);

#endif
