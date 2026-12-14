// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: history.h
 * Description: Public interface: bounded in-memory clipboard history.
 *
 * Website: https://sietesoft.com
 */

#ifndef HISTORY_H
#define HISTORY_H

#include <stddef.h>

#define MAX_HISTORY 100
#define MAX_HISTORY_BYTES (10 * 1024 * 1024)

typedef struct ClipboardEntry {

    char *text;
    size_t length;

    struct ClipboardEntry *prev;
    struct ClipboardEntry *next;

} ClipboardEntry;

int addHistory(const unsigned char *data, size_t length);

void freeHistory(void);

const ClipboardEntry *getHistory(size_t index);

#endif
