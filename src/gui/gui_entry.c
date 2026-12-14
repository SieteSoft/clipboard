// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: gui_entry.c
 * Description: Shared GUI entry ownership and comparison.
 *
 * Website: https://sietesoft.com
 */

#include "gui_entry.h"
#include <string.h>

/* Release an entry and its owned text. */
void freeEntry(gpointer p)
{
    Entry *e = p;
    if (!e) {
        return;
    }
    g_free(e->text);
    g_free(e);
}
/* Compare identity, metadata and exact payload bytes. */
gboolean sameEntry(const Entry *a, const Entry *b)
{
    if (!a || !b) {
        return a == b;
    }
    return a->id == b->id && a->index == b->index && a->favorite == b->favorite &&
           a->length == b->length && (!a->length || !memcmp(a->text, b->text, a->length));
}
