# Kindc plugins

Plugins add commands and react to what happens while you read. Each plugin is a shared library (`.so`) written in C (or in any language that exports C functions) and loaded by Kindc at startup.

> **Security:** a plugin is native code that runs with the same permissions as Kindc. Only install plugins from people you trust or whose code you have read.

## Using plugins

### Installing

Any of these works:

- **Drag and drop** the `.so` file (or a folder containing `plugin.so`) on the Kindc window.
- Open **⋯ › Plugins… › Manage plugins…**, press **I** and enter the path.
- From the terminal: `kindc --install-plugin path/plugin.so`.
- Copy the file to the plugins folder (`~/.local/share/kindc/plugins`) and reopen Kindc, or press **R** in the manager.

The plugin is copied to the plugins folder and enabled right away, without a restart. Installing a plugin with the same `id` again updates the previous version.

### Enabling, disabling and removing

In the manager (**P** in the library or **Ctrl+P** in the reader › **Manage plugins…**):

| Key | Action |
|---|---|
| Enter / Space | enable or disable |
| Del | remove (deletes the file from the plugins folder) |
| C | show the plugin's commands |
| I | install from a path |
| O | open the plugins folder |
| R | reload everything (useful after recompiling) |
| right click | plugin menu |

From the terminal:

```sh
kindc --plugins                 # lists plugins and their state
kindc --enable-plugin ID
kindc --disable-plugin ID
kindc --remove-plugin ID
```

Disabling keeps the plugin's settings. Removing deletes the file and the settings, but keeps the files the plugin wrote to `~/.local/share/kindc/plugin-data/ID`.

### Where commands appear

- **Library:** ⋯ › Plugins… (or **P**).
- **Reader:** ☰ › Plugins… (or **Ctrl+P**).
- **Text selection:** the **Plugins** button in the bar that appears when you select a passage.

Extra plugin folders can be listed in `KINDC_PLUGIN_PATH` (separated by `:`). Plugins from those folders can be enabled and disabled, but Kindc will not remove them.

## Writing a plugin

```sh
kindc --new-plugin "My Plugin"
cd my-plugin
make            # builds my-plugin.so
make install    # copies it to ~/.local/share/kindc/plugins
```

The new folder already contains `kindc_plugin.h`, a working `plugin.c` and a `Makefile`. Just edit `plugin.c`. After recompiling, press **R** in the manager.

### Minimal plugin

```c
#include "kindc_plugin.h"

static void hello(const KindcHost *h, void *user, const char *selection)
{
    h->toast(h, KINDC_TR(h, "Hello!"));
}

static int init(const KindcHost *h)
{
    h->add_command(h, KINDC_TR(h, "Say hello"), KINDC_SCOPE_READER, hello, NULL);
    return 1;
}

static const KindcPlugin plugin = {
    .api = KINDC_PLUGIN_API,
    .id = "hello",
    .name = KINDC_N("Hello"),
    .version = "1.0.0",
    .author = "Your name",
    .description = KINDC_N("Shows a greeting."),
    .init = init,
};

KINDC_PLUGIN(plugin)
```

Build it with `cc -O2 -fPIC -shared -o hello.so plugin.c`.

### Descriptor (`KindcPlugin`)

| Field | Description |
|---|---|
| `api` | always `KINDC_PLUGIN_API`; plugins built for another API version are rejected |
| `id` | unique identifier: lowercase letters, digits, `-`, `_`, `.` |
| `name`, `version`, `author`, `description` | shown in the manager (`name` and `description` are translated when the plugin ships catalogs) |
| `init(host)` | called when the plugin is enabled; register commands here; return 0 to report failure |
| `shutdown(host)` | called when the plugin is disabled or removed, or when Kindc quits |
| `on_event(host, event)` | receives reading events (optional) |

Keep the `host` pointer if you need it outside callbacks. It stays valid until `shutdown`.

### Events (`KindcEvent`)

| `type` | When | Useful fields |
|---|---|---|
| `KINDC_EVENT_BOOK_OPEN` | a book was opened | `book`, `page` |
| `KINDC_EVENT_BOOK_CLOSE` | the book was closed | `book`, `page` |
| `KINDC_EVENT_PAGE` | the page changed | `book`, `page` |
| `KINDC_EVENT_HIGHLIGHT` | a highlight was created | `book`, `page`, `text` |
| `KINDC_EVENT_NOTE` | a note was created or edited | `book`, `page`, `text`, `note` |
| `KINDC_EVENT_BOOK_FINISHED` | a book was finished | `book` |
| `KINDC_EVENT_LOOKUP` | a word was looked up in the dictionary | `book`, `text` (word), `note` (sentence) |

Event strings are only valid during the call; copy them if you need to keep them. Pages are always numbered from **1**.

### Host functions (`KindcHost`)

Every function takes the `host` itself as its first argument.

| Function | Description |
|---|---|
| `toast(h, msg)` | short message at the bottom |
| `show_text(h, title, text)` | panel with scrollable text |
| `prompt(h, title, hint, initial, fn, user)` | asks the user for text and calls `fn(h, user, text)` on confirm |
| `add_command(h, label, scopes, fn, user)` | registers a command in `KINDC_SCOPE_LIBRARY`, `KINDC_SCOPE_READER` and/or `KINDC_SCOPE_SELECTION` (combine with `\|`); `fn(h, user, selection)` gets the selected text in the selection scope, `NULL` otherwise |
| `current_book(h, &book)` | book open in the reader (returns 0 in the library) |
| `book_count(h)`, `book_at(h, i, &book)` | walk the library |
| `annotation_count(h, path)`, `annotation_at(h, path, i, &annot)` | highlights, notes and bookmarks of a book |
| `page_text(h, page)` | text of a page of the open book; release it with `free_text` |
| `go_to_page(h, page)` | navigate in the open book |
| `open_url(h, url)` | open in the browser |
| `config_get(h, key)`, `config_set(h, key, value)` | persistent plugin settings (a `NULL` value deletes the key) |
| `data_dir(h)` | the plugin's own folder for files |
| `log(h, msg)` | write to the terminal (stderr) |
| `tr(h, msgid)`, `trn(h, singular, plural, n)`, `language(h)` | translations (API 1.1+; use the macros below) |

Pointers returned by `config_get` and the strings in `KindcBook` and `KindcAnnotation` are valid until the next change; copy them if you keep them.

### Translating a plugin

Write the plugin's strings in English and wrap them:

| Macro | Use |
|---|---|
| `KINDC_TR(h, "text")` | translated text |
| `KINDC_TRN(h, "%d page", "%d pages", n)` | translated plural |
| `KINDC_N("text")` | marks static text (such as `.name` and `.description`) for extraction |
| `KINDC_LANGUAGE(h)` | current interface language code, such as `en` or `pt_BR` |

The macros fall back to the original text on hosts without translation support.

Ship catalogs as `locale/CODE.po` next to `plugin.so`:

```
my-plugin/
  plugin.so
  locale/
    pt_BR.po
    es.po
```

Create and update them with the same tool Kindc uses:

```sh
python3 tools/i18n.py --src my-plugin --po my-plugin/locale --domain my-plugin init pt_BR "Português (Brasil)"
python3 tools/i18n.py --src my-plugin --po my-plugin/locale --domain my-plugin update
python3 tools/i18n.py --po my-plugin/locale check
```

Install the plugin as a folder (drop the folder on the window or use `kindc --install-plugin my-plugin`) so the catalogs travel with it.

### Good practices

- Do not block: callbacks run on the UI thread.
- A crashing plugin brings Kindc down. Test with `-fsanitize=address`.
- Use `config_set` instead of your own files for small preferences.
- Keep the `id` stable across versions to preserve settings and allow updates.

## Example plugins

The repository ships four plugins in `plugins/`. Install them all with `make install-plugins` (each one goes to its own folder, with its translations).

| Plugin | What it does | Shows how to use |
|---|---|---|
| `word-count` | counts words in the selection and on the page and estimates the time to the end | selection scope, `page_text`, plurals |
| `journal` | records sessions, highlights, notes and finished books in `journal.md` | events, `data_dir`, `annotation_at`, `shutdown` |
| `daily-goal` | a daily page goal with a notice when it is met | `config_get`/`config_set`, `prompt`, page events |
| `wikipedia` | looks up the selection on Wikipedia or opens its translation | `open_url`, `KINDC_LANGUAGE`, language setting |

To publish a plugin, distribute `plugin.c` with a `Makefile` (like the one generated by `--new-plugin`) or the compiled `.so` for Linux x86-64.
