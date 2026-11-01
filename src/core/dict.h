#ifndef KINDC_CORE_DICT_H
#define KINDC_CORE_DICT_H

typedef struct {
    char *dictionary;
    char *headword;
    char *definition;
} DictEntry;

int dict_load(void);
void dict_unload(void);
int dict_count(void);
const char *dict_name(int i);
const char *dict_user_dir(void);
int dict_lookup(const char *word, DictEntry *out);
void dict_entry_free(DictEntry *e);

#endif
