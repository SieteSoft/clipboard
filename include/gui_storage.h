// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: gui_storage.h
 * Description: Public interface: sQLite storage and saved clipboard management.
 *
 * Website: https://sietesoft.com
 */

#ifndef GUI_STORAGE_H
#define GUI_STORAGE_H
#include "gui_entry.h"
typedef enum { STORAGE_SAVE, STORAGE_FAVORITE, STORAGE_DELETE } StorageAction;
gboolean openStorage(void);
void closeStorage(void);
gboolean storageAvailable(void);
/* Appends owned entries; caller frees the returned status string. */
char *loadSaved(GPtrArray *entries, gboolean favorites);
gboolean changeStorage(const Entry *entry, StorageAction action, gboolean saved);
#endif
