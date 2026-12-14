// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: gui_client.h
 * Description: Public interface: gUI communication with the clipboard daemon.
 *
 * Website: https://sietesoft.com
 */

#ifndef GUI_CLIENT_H
#define GUI_CLIENT_H
#include "gui_entry.h"
typedef enum { CLIENT_OK, CLIENT_UNAVAILABLE, CLIENT_ERROR } ClientResult;
/* Appends owned entries; caller frees the returned status string. */
char *loadHistory(GPtrArray *entries);
ClientResult restoreEntry(const Entry *entry, gboolean saved);
ClientResult clearHistory(void);
#endif
