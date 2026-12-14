// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: gui_entry.h
 * Description: Public interface: shared GUI entry ownership and comparison.
 *
 * Website: https://sietesoft.com
 */

#ifndef GUI_ENTRY_H
#define GUI_ENTRY_H
#include <glib.h>
#include <sqlite3.h>
/* Shared representation of a history or saved entry. */
typedef struct {
    size_t index;
    size_t length;
    char *text;
    sqlite3_int64 id;
    int favorite;
} Entry;
void freeEntry(gpointer entry);
gboolean sameEntry(const Entry *a, const Entry *b);
#endif
