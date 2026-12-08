<p align="center">
  <img src="docs/images/hero.png" alt="kindc: a calm, fast e-book reader for the Linux desktop" width="100%">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/language-C11-00599C.svg" alt="C11">
  <img src="https://img.shields.io/badge/platform-Linux-FCC624.svg?logo=linux&logoColor=black" alt="Linux">
  <img src="https://img.shields.io/badge/engine-MuPDF-C9302C.svg" alt="MuPDF">
  <img src="https://img.shields.io/badge/UI-SDL2-1E90FF.svg" alt="SDL2">
  <img src="https://img.shields.io/badge/i18n-en%20%7C%20pt__BR%20%7C%20es-6E56CF.svg" alt="Languages">
  <img src="https://img.shields.io/badge/plugins-C%20API-2EA44F.svg" alt="Plugins">
</p>

<p align="center">
  <b>Your books, your desk, no store.</b><br>
  Kindc brings the quiet focus of a dedicated e-reader to the Linux desktop:<br>
  a beautiful library, distraction-free reading, highlights that never get lost and a habit tracker that keeps you coming back.
</p>

<p align="center">
  <a href="#build-and-run">Get started</a> ·
  <a href="#features">Features</a> ·
  <a href="#shortcuts">Shortcuts</a> ·
  <a href="PLUGINS.md">Write a plugin</a>
</p>

---

## Why Kindc

- **Native and light.** A single C binary on top of MuPDF and SDL2. It starts instantly, stays smooth on old laptops and needs no account or store.
- **Every format on your disk.** PDF, EPUB, MOBI, FB2, CBZ, XPS/OXPS, TXT and HTML in one library, with covers, progress and collections.
- **Made for long reading.** Reflowable text with real typography, four themes, warm light and a layout that remembers your place even when you change the font.
- **Remember what you read.** Highlights in four colors, notes, an offline StarDict dictionary and a Vocabulary Builder, all exportable to Markdown or `My Clippings.txt`.
- **Build the habit.** Daily goals, streaks, a yearly challenge, a reading calendar, achievements and desktop reminders that work even while the app is closed.
- **Yours to extend.** A small, documented C plugin API, plus English, Portuguese and Spanish out of the box with drop-in `.po` translations.

## Screenshots

<table align="center">
  <tr>
    <td align="center" width="50%">
      <strong>A library that feels like a bookshelf</strong><br>
      <img src="docs/images/library.png" alt="Library with covers, progress and the Continue reading card">
    </td>
    <td align="center" width="50%">
      <strong>Select a word, get the meaning</strong><br>
      <img src="docs/images/reader.png" alt="Reader with a highlight, a note and the dictionary popup">
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <strong>Make the page yours</strong><br>
      <img src="docs/images/display.png" alt="Display settings: theme, font, size, spacing, margins and warm light">
    </td>
    <td align="center" width="50%">
      <strong>Every highlight in one place</strong><br>
      <img src="docs/images/notes.png" alt="Notes and highlights from every book">
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <strong>Streaks, goals and a reading calendar</strong><br>
      <img src="docs/images/habits.png" alt="Reading habits: daily goal, streak, yearly goal and calendar">
    </td>
    <td align="center" width="50%">
      <strong>White, Sepia, Green and Black</strong><br>
      <img src="docs/images/themes.png" alt="The four reading themes side by side">
    </td>
  </tr>
</table>

<p align="center"><em>All books and covers in the screenshots are generated demo content.</em></p>

## Dependencies (Debian/Ubuntu)

```sh
sudo apt install build-essential pkg-config libmupdf-dev libsdl2-dev libsdl2-ttf-dev zlib1g-dev fonts-dejavu-core
```

Optional: `zenity`, `yad` or `kdialog` for the native file chooser used by **Add books…**.

## Build and run

```sh
make
./kindc                 # library in $KINDC_DIR, ~/Books, the Documents folder or ~/Documents
./kindc ~/MyBooks       # library from a folder (subfolders are scanned)
./kindc book.epub       # opens the book straight in the reader
make install            # installs to ~/.local/bin (and kindc_plugin.h to ~/.local/include/kindc)
make install-plugins    # installs the example plugins
```

## Features

### Library
- Top bar with search, **Filter**, **Sort by**, **View**, **+** (add books) and the **⋯** menu; sidebar with **Library** (All books, Books, Comics, Documents), **Collections**, **Notes and highlights** and **Reading habits**.
- Cover grid or list with title, author and **percentage read** under each book (bar + `NN%`, `New` or `Finished`).
- **Continue reading** card with the current book and how much is left for today's goal.
- Filter by status (All / Unread / Reading / Finished) and sort by recent, title, author or progress.
- Type straight into the search bar (accent and case insensitive).
- **Add books** from anywhere on disk: the **+** button, **Ctrl+O** or ⋯ › **Add books…** open the system file chooser (several files at once); folders and files can also be dropped on the window. Added books stay in the library even when they live outside the library folder.
- **Change library folder…** picks the folder that is scanned on startup.
- **Notes and highlights**: every highlight and note from every book in one place, with search; click to jump to the passage.
- Narrow window: the sidebar becomes a drawer (☰).
- **Collections**: create, rename, delete, add and remove books.
- Book menu: mark as read/unread, start over, view notes, export notes, info, remove from library.
- Covers and metadata are cached (`~/.cache/kindc`).

### Reading
- **Reflowable layout** for EPUB/MOBI/FB2/TXT: typeface (publisher, serif, sans serif, mono), 12 sizes, line spacing, margins and alignment.
- PDF/CBZ: fit page or width, crop margins and zoom.
- Two pages side by side in wide windows (automatic, one or two).
- **White, Sepia, Green and Black** themes, brightness and **warm light**.
- Switchable footer progress: page, **location**, time left in the chapter or the book (learned from your pace), clock.
- Navigation bar with chapter ticks, **Back to p. X** after jumps, history (Alt+←).
- **Page overview** thumbnails, table of contents, go to page or %.
- The position is stored independently of the layout: changing the font never loses your place.
- **End of book** screen with a star rating; the book is marked as finished.

### Highlights, notes and dictionary
- Select text by pressing and holding, double clicking or Shift+dragging.
- Highlights in **4 colors**, notes, copy, search and dictionary from the selection.
- Highlights survive font and margin changes (they are relocated by their text).
- The book's **Notes and highlights** with filter, edit and delete.
- Export to **My Clippings.txt** and to Markdown (`~/.local/share/kindc/notes`).
- **StarDict dictionaries** (`.ifo/.idx/.dict` or `.dict.dz`) in `~/.local/share/kindc/dict`, `~/.stardict/dic`, `/usr/share/stardict/dic` or `$KINDC_DICT`.
- **Vocabulary Builder**: looked-up words with the sentence they came from; mark them as mastered.

### Reading habits
- **Daily goal** in minutes with a progress ring (sidebar and page) and a notice in the reader when it is met.
- **Streak** of consecutive days, best streak and the current week.
- **Yearly goal** in books, with an expected-pace marker.
- **Reading calendar** (heat map of the last months) and a chart of the last 7 days.
- **Achievements**: first day, 3/7/30/100-day streaks, 1/5/12/50 books, 10/100 hours, a 2-hour marathon, highlights, vocabulary…
- **Daily reminders** through desktop notifications (D-Bus `org.freedesktop.Notifications`, via `gdbus`, `notify-send` or `dbus-send`):
  - at the chosen time: "Time to read", with the current book and its percentage; skipped when today's goal is already met;
  - 2 hours later: a warning when the streak is at risk;
  - Sunday: a weekly summary.
- Reminders work while Kindc is closed: enabling them creates a systemd user timer (`~/.config/systemd/user/kindc-reminder.timer`) that runs `kindc --reminder`. Without systemd, reminders appear while Kindc is open.
- Command line:

```sh
kindc --habits                     # summary: today, streak, week, year
kindc --enable-reminders 20:30     # daily reminder at 20:30
kindc --disable-reminders
kindc --test-notification
```

### Statistics
- **Reading insights** (Shift+I): streak, best streak, time today and this week, pages, last 7 days chart, books finished this year.
- Reading time per book.

### Plugins
- Community plugins in C (`.so`) add commands to the library, the reader and the text selection, and react to events (page turned, highlight, book finished…).
- **Install:** drop the `.so` on the window, use the manager (⋯ › Plugins…) or `kindc --install-plugin file.so`.
- **Remove or disable:** in the manager (Enter/Del) or `kindc --remove-plugin ID`.
- **Create:** `kindc --new-plugin "My Plugin"` generates a project ready for `make && make install`.
- Examples in `plugins/`: word count, reading journal, daily goal, Wikipedia/translation (`make install-plugins`).
- Full guide and API in [PLUGINS.md](PLUGINS.md).

### Search
- Whole-book search in the background, with excerpts and the term highlighted; F3 for the next result.

## Languages

The interface is written in English and translated with gettext-style `.po` catalogs. Built-in languages: English, Português (Brasil) and Español.

- Choose the language in ⋯ › **Language**, with `kindc --language CODE` (`auto` follows the system) or with `KINDC_LANG=pt_BR kindc`. `kindc --languages` lists what is available.
- Without a choice, Kindc follows `LANGUAGE`, `LC_ALL`, `LC_MESSAGES` and `LANG`.
- Extra or updated catalogs can be dropped in `~/.local/share/kindc/locale/CODE.po` (or a folder in `KINDC_LOCALE_DIR`) without rebuilding.

Adding a language:

```sh
python3 tools/i18n.py init fr "Français"   # creates po/fr.po from the sources
# translate the msgstr entries
make po-check                              # checks coverage and printf formats
make                                       # embeds every po/*.po in the binary
```

After changing strings in the code, run `make po-update` to refresh `po/kindc.pot` and every catalog. `make plugin-po` does the same for the example plugins.

## Shortcuts

Press **?** or **F1** on any screen to see them all.

| Reader | Action |
|---|---|
| → / click right / swipe | next page |
| ← / click left / Backspace | previous page |
| Space PgDn ↑ ↓ wheel | scroll |
| Tab / click center | show menus |
| A | Aa (font, theme, brightness…) |
| T · N · O | contents · notes · overview |
| / Ctrl+F · F3 | search · next result |
| G | go to page or % |
| B | bookmark |
| + − 0 | font size (reflow) or zoom |
| W · C | fit width · crop margins |
| D · Ctrl+C | dictionary · copy selection |
| Ctrl+P | plugins |
| F / F11 | full screen |
| Esc / Q | back to the library |

| Library | Action |
|---|---|
| Arrows Enter | move and open |
| Ctrl+O | add books |
| C | continue the current book |
| . / right click | book menu |
| / Ctrl+F | search |
| 1–4 | All · Books · Comics · Documents |
| F · S · V | filter · sort · grid/list |
| O · G | notes and highlights · reading habits |
| K · N | add to collection · new collection |
| L · Del | read/unread · remove |
| I · Shift+I | book info · reading insights |
| W · E | vocabulary · export clippings |
| M · R | theme · reload |
| P | plugins |

Ctrl+Q quits.

## Data

- `~/.local/share/kindc/library.db`: library, positions, highlights, notes, collections, vocabulary, statistics and settings.
- `~/.local/share/kindc/My Clippings.txt`: exported highlights.
- `~/.local/share/kindc/notes`: per-book Markdown exports.
- `~/.local/share/kindc/plugins`: installed plugins; `plugin-data/` keeps each plugin's files.
- `~/.local/share/kindc/locale`: user translation catalogs.
- `~/.local/share/kindc/reminders.state`: last reminders sent (avoids repeats on the same day).
- `~/.config/systemd/user/kindc-reminder.{service,timer}`: reminder schedule (only when enabled).
- `~/.cache/kindc/covers`: covers.

## Environment

| Variable | Purpose |
|---|---|
| `KINDC_DIR` | default library folder |
| `KINDC_LANG` | interface language, overrides the setting |
| `KINDC_LOCALE_DIR` | extra folder with `.po` catalogs |
| `KINDC_FONT`, `KINDC_FONT_BOLD` | interface fonts |
| `KINDC_DICT` | extra dictionary folder |
| `KINDC_PLUGIN_PATH` | extra plugin folders, separated by `:` |
| `KINDC_PICKER` | file chooser to use (`zenity`, `yad`, `kdialog`, a path, or `none` to type paths) |

## Layout

```
src/
  main.c              window, event loop, fonts, command line
  core/               logic without UI
    document.*        MuPDF: open, lay out, render, text, selection, links
    store.*           library database and settings
    search.*          incremental search and location index
    dict.*            StarDict/dictzip dictionaries
    export.*          My Clippings, Markdown, cover cache
    habits.*          goals, streaks, achievements, reminder texts
    notify.*          D-Bus notifications and the systemd timer
    picker.*          native file chooser (zenity, yad, kdialog)
    i18n.*            catalogs, plural forms, language selection
    util.*            strings, UTF-8, paths, dates
  ui/                 UI toolkit
    gfx.*             themes, anti-aliased drawing, icons, cached text
    sheet.*           stack of modal panels
    widgets.*         lists, menus, text input, options, dialogs
  plugin/             plugin system
    kindc_plugin.h    public API for plugin authors
    plugins.*         discovery, loading (dlopen), install, removal, commands, events
    host.c            functions Kindc offers to plugins
  views/              screens
    library.c         library: data, import, filters, menus, events
    library_shell.c   top bar, sidebar and the "Today" card
    library_books.c   grid/list with progress and "Continue reading"
    notebook.c        notes and highlights from every book
    habits_view.c     reading habits, goals and reminders
    reader.c          reader
    reader_text.c     selection, highlights, notes, dictionary, links
    reader_panels.c   contents, notes, search, Aa, overview, end of book
    companions.c      insights, vocabulary, info, shortcuts
    plugins_view.c    plugin manager and menus
plugins/              example plugins
po/                   translation catalogs (kindc.pot, pt_BR.po, es.po)
tools/i18n.py         extract, update, check and create catalogs
```
