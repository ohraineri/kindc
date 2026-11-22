#include "kindc_plugin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *url_encode(const char *s)
{
    static const char HEX[] = "0123456789ABCDEF";
    size_t n = strlen(s);
    char *out = malloc(n * 3 + 1), *o = out;
    if (!out)
        return NULL;
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) {
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr("-_.~", *c)) {
            *o++ = (char)*c;
        } else if (*c == ' ' || *c == '\n' || *c == '\t') {
            if (o > out && o[-1] != '+')
                *o++ = '+';
        } else {
            *o++ = '%';
            *o++ = HEX[*c >> 4];
            *o++ = HEX[*c & 15];
        }
    }
    *o = 0;
    return out;
}

static const char *language(const KindcHost *h)
{
    static char ui[8];
    const char *l = h->config_get(h, "language");
    if (l && *l)
        return l;
    const char *code = KINDC_LANGUAGE(h);
    size_t k = 0;
    while (code && code[k] && code[k] != '_' && code[k] != '-' && k < sizeof ui - 1) {
        ui[k] = code[k];
        k++;
    }
    ui[k] = 0;
    return k ? ui : "en";
}

static void open_with(const KindcHost *h, const char *fmt, const char *selection)
{
    if (!selection || !*selection) {
        h->toast(h, KINDC_TR(h, "Select some text first"));
        return;
    }
    char trimmed[400];
    snprintf(trimmed, sizeof trimmed, "%s", selection);
    char *q = url_encode(trimmed);
    if (!q)
        return;
    char url[2048];
    snprintf(url, sizeof url, fmt, language(h), q);
    free(q);
    if (!h->open_url(h, url))
        h->toast(h, KINDC_TR(h, "Could not open the browser"));
}

static void wikipedia(const KindcHost *h, void *user, const char *selection)
{
    open_with(h, "https://%s.wikipedia.org/w/index.php?search=%s", selection);
}

static void translate(const KindcHost *h, void *user, const char *selection)
{
    open_with(h, "https://translate.google.com/?sl=auto&tl=%s&op=translate&text=%s", selection);
}

static void language_set(const KindcHost *h, void *user, const char *text)
{
    char code[8];
    int k = 0;
    for (const char *c = text; *c && k < 7; c++)
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z'))
            code[k++] = (char)(*c | 0x20);
    code[k] = 0;
    if (k < 2) {
        h->toast(h, KINDC_TR(h, "Use a language code such as en, pt or es"));
        return;
    }
    h->config_set(h, "language", code);
    char msg[64];
    snprintf(msg, sizeof msg, KINDC_TR(h, "Wikipedia language: %s"), code);
    h->toast(h, msg);
}

static void language_prompt(const KindcHost *h, void *user, const char *selection)
{
    h->prompt(h, KINDC_TR(h, "Wikipedia language"), KINDC_TR(h, "Language code (en, pt, es, fr…)"), language(h), language_set, NULL);
}

static int init(const KindcHost *h)
{
    h->add_command(h, KINDC_TR(h, "Wikipedia"), KINDC_SCOPE_SELECTION, wikipedia, NULL);
    h->add_command(h, KINDC_TR(h, "Translate"), KINDC_SCOPE_SELECTION, translate, NULL);
    h->add_command(h, KINDC_TR(h, "Wikipedia language…"), KINDC_SCOPE_LIBRARY | KINDC_SCOPE_READER, language_prompt, NULL);
    return 1;
}

static const KindcPlugin plugin = {
    .api = KINDC_PLUGIN_API,
    .id = "wikipedia",
    .name = KINDC_N("Wikipedia and translation"),
    .version = "1.1.0",
    .author = "Kindc",
    .description = KINDC_N("Looks up the selected text on Wikipedia or opens its translation in the browser."),
    .init = init,
};

KINDC_PLUGIN(plugin)
