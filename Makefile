CC      ?= cc
CFLAGS  ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -std=gnu11
PREFIX  ?= $(HOME)/.local
PLUGIN_DIR ?= $(or $(XDG_DATA_HOME),$(HOME)/.local/share)/kindc/plugins

SDL_CFLAGS   := $(shell pkg-config --cflags sdl2 SDL2_ttf)
SDL_LIBS     := $(shell pkg-config --libs sdl2 SDL2_ttf)
MUPDF_CFLAGS := $(shell pkg-config --cflags mupdf 2>/dev/null)
MUPDF_LIBS   := $(shell pkg-config --libs mupdf 2>/dev/null || echo -lmupdf)
ZLIB_LIBS    := $(shell pkg-config --libs zlib 2>/dev/null || echo -lz)

SRC  := $(wildcard src/*.c src/core/*.c src/ui/*.c src/views/*.c src/plugin/*.c)
OBJ  := $(SRC:src/%.c=build/%.o) build/sdk/plugin_header.o build/gen/catalogs.o
PO   := $(sort $(wildcard po/*.po))
DEPS := $(OBJ:.o=.d)

PLUGIN_SRC := $(wildcard plugins/*/plugin.c)
PLUGIN_SO  := $(PLUGIN_SRC:plugins/%/plugin.c=build/plugins/%.so)
PLUGIN_NAMES := $(PLUGIN_SRC:plugins/%/plugin.c=%)

all: kindc plugins

kindc: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(MUPDF_LIBS) $(SDL_LIBS) $(ZLIB_LIBS) -ldl -lm

build/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Isrc -MMD -MP $(MUPDF_CFLAGS) $(SDL_CFLAGS) -c -o $@ $<

build/sdk/plugin_header.c: src/plugin/kindc_plugin.h
	@mkdir -p $(dir $@)
	{ printf 'const char kindc_plugin_header[] =\n'; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' $<; \
	  printf ';\n'; } > $@

build/sdk/plugin_header.o: build/sdk/plugin_header.c
	$(CC) $(CFLAGS) -c -o $@ $<

build/gen/catalogs.c: $(PO) Makefile
	@mkdir -p $(dir $@)
	{ printf '#include <stddef.h>\n'; \
	  printf 'const char *const kindc_catalog_codes[] = {'; \
	  for f in $(PO); do printf ' "%s",' "$$(basename $$f .po)"; done; \
	  printf ' NULL };\nconst char *const kindc_catalog_data[] = {\n'; \
	  for f in $(PO); do sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' $$f; printf ',\n'; done; \
	  printf 'NULL };\n'; } > $@

build/gen/catalogs.o: build/gen/catalogs.c
	$(CC) $(CFLAGS) -c -o $@ $<

pot:
	python3 tools/i18n.py extract

po-update:
	python3 tools/i18n.py update

po-check:
	python3 tools/i18n.py check

plugins: $(PLUGIN_SO)

build/plugins/%.so: plugins/%/plugin.c src/plugin/kindc_plugin.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -fPIC -shared -Isrc/plugin -o $@ $<

-include $(DEPS)

install: kindc
	install -Dm755 kindc $(PREFIX)/bin/kindc
	install -Dm644 src/plugin/kindc_plugin.h $(PREFIX)/include/kindc/kindc_plugin.h

install-plugins: plugins
	@for p in $(PLUGIN_NAMES); do \
	  install -Dm755 build/plugins/$$p.so $(PLUGIN_DIR)/$$p/plugin.so; \
	  for po in plugins/$$p/locale/*.po; do \
	    if [ -f "$$po" ]; then install -Dm644 "$$po" $(PLUGIN_DIR)/$$p/locale/$$(basename "$$po"); fi; \
	  done; \
	  echo "installed $$p -> $(PLUGIN_DIR)/$$p"; \
	done

plugin-po:
	@for p in $(PLUGIN_NAMES); do python3 tools/i18n.py --src plugins/$$p --po plugins/$$p/locale --domain $$p update; done

clean:
	rm -rf build kindc

.PHONY: all plugins install install-plugins plugin-po clean pot po-update po-check
