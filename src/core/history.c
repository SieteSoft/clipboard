// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: history.c
 * Description: Bounded in-memory clipboard history.
 *
 * Website: https://sietesoft.com
 */

#include <stdlib.h>
#include <string.h>

#include "history.h"

static ClipboardEntry *head = NULL;
static ClipboardEntry *tail = NULL;

static size_t historyCount = 0;
static size_t historyBytes = 0;

// Remove the oldest entry.
static void removeLast(void)
{
    if (tail == NULL) {
        return;
    }

    ClipboardEntry *entry = tail;

    tail = entry->prev;

    if (tail != NULL) {
        tail->next = NULL;
    } else {
        head = NULL;
    }

    historyCount--;
    historyBytes -= entry->length + 1;

    free(entry->text);
    free(entry);
}

// Check whether the newest entry has identical text.
static int isDuplicate(const unsigned char *data, size_t length)
{
    return head != NULL && head->length == length && memcmp(head->text, data, length) == 0;
}

// Allocate an independent entry without changing history on failure.
static ClipboardEntry *createEntry(const unsigned char *data, size_t length)
{
    ClipboardEntry *entry = malloc(sizeof(*entry));
    if (entry == NULL) {
        return NULL;
    }

    entry->text = malloc(length + 1);
    if (entry->text == NULL) {
        free(entry);
        return NULL;
    }

    memcpy(entry->text, data, length);
    entry->text[length] = '\0';
    entry->length = length;
    entry->prev = NULL;
    entry->next = NULL;
    return entry;
}

// Evict old entries until both limits are satisfied.
static void makeRoom(size_t bytes)
{
    while (historyCount >= MAX_HISTORY || bytes > MAX_HISTORY_BYTES - historyBytes) {
        removeLast();
    }
}

// Prepend the entry and update accounting.
static void prependEntry(ClipboardEntry *entry)
{
    entry->next = head;
    if (head != NULL) {
        head->prev = entry;
    } else {
        tail = entry;
    }
    head = entry;
    historyCount++;
    historyBytes += entry->length + 1;
}

// Return 1 on insertion, 0 for a duplicate and -1 on failure.
int addHistory(const unsigned char *data, size_t length)
{
    if (data == NULL || length == 0 || length >= MAX_HISTORY_BYTES) {
        return -1;
    }
    if (isDuplicate(data, length)) {
        return 0;
    }

    ClipboardEntry *entry = createEntry(data, length);
    if (entry == NULL) {
        return -1;
    }

    makeRoom(length + 1);
    prependEntry(entry);
    return 1;
}

// Release all history entries.
void freeHistory(void)
{
    while (tail != NULL) {
        removeLast();
    }
}

// Look up a history entry by its one-based index.
const ClipboardEntry *getHistory(size_t index)
{
    if (index == 0 || index > historyCount) {
        return NULL;
    }

    ClipboardEntry *entry = head;

    for (size_t i = 1; i < index; i++) {
        entry = entry->next;
    }

    return entry;
}
