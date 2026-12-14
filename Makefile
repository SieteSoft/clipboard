# SPDX-License-Identifier: GPL-2.0-only
# SieteSoft Clipboard - build rules
# Copyright (C) 2026 Pablo Rodríguez (Elyon)
# Contact: elyon@sietesoft.com

CC = gcc
CPPFLAGS += -Iinclude
CFLAGS = -Wall -Wextra -Wshadow -O2
DAEMON_OBJ = build/daemon/clipboardd.o build/daemon/clipboard_x11.o build/daemon/server.o build/core/history.o
CLI_OBJ = build/cli/clipboardctl.o
GUI_OBJ = build/gui/clipboard.o build/gui/settings.o build/gui/gui_entry.o build/gui/gui_client.o build/gui/gui_storage.o
COMMON_OBJ = build/common/language.o
CATALOGS = locale/es/LC_MESSAGES/sietesoft-clipboard.mo locale/en/LC_MESSAGES/sietesoft-clipboard.mo
.PHONY: all clean translations
all: clipboardd clipboardctl clipboard translations
translations: $(CATALOGS)
locale/%/LC_MESSAGES/sietesoft-clipboard.mo: po/%.po
	@mkdir -p $(@D)
	msgfmt --check -o $@ $<
clipboardd: $(DAEMON_OBJ) $(COMMON_OBJ)
	$(CC) $(LDFLAGS) $^ -o $@ -lX11 -lXfixes
clipboardctl: $(CLI_OBJ) $(COMMON_OBJ)
	$(CC) $(LDFLAGS) $^ -o $@
clipboard: $(GUI_OBJ) $(COMMON_OBJ)
	$(CC) $(LDFLAGS) $^ -o $@ $$(pkg-config --libs gtk4 sqlite3)
$(GUI_OBJ): CPPFLAGS += $(shell pkg-config --cflags gtk4 sqlite3)
build/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
-include $(DAEMON_OBJ:.o=.d) $(CLI_OBJ:.o=.d) $(GUI_OBJ:.o=.d) $(COMMON_OBJ:.o=.d)
clean:
	rm -rf build locale clipboardd clipboardctl clipboard
