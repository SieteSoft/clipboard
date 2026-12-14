// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: gui_client.c
 * Description: GUI communication with the clipboard daemon.
 *
 * Website: https://sietesoft.com
 */

#include "language.h"
#include "gui_client.h"
#include "protocol.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>

/* Client configuration */

#define SOCKET_NAME "sietesoft-clipboard.sock"
#define SOCKET_TIMEOUT 2

#define MAX_HISTORY_ENTRIES 100
#define MAX_ENTRY_SIZE (1024 * 1024)

/* Socket management */

static gboolean configureSocket(int fd)
{
    struct timeval timeout = {.tv_sec = SOCKET_TIMEOUT, .tv_usec = 0};

    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {

        return FALSE;
    }

    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) < 0) {

        return FALSE;
    }

    return TRUE;
}

static gboolean buildSocketAddress(struct sockaddr_un *address)
{
    const char *dir = g_getenv("XDG_RUNTIME_DIR");

    if (!dir || !*dir) {
        return FALSE;
    }

    memset(address, 0, sizeof(*address));

    address->sun_family = AF_UNIX;

    int length = snprintf(address->sun_path, sizeof(address->sun_path), "%s/%s", dir, SOCKET_NAME);

    if (length < 0 || (size_t)length >= sizeof(address->sun_path)) {

        return FALSE;
    }

    return TRUE;
}

static FILE *connectServer(void)
{
    struct sockaddr_un address;

    if (!buildSocketAddress(&address)) {
        return NULL;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);

    if (fd < 0) {
        return NULL;
    }

    if (!configureSocket(fd)) {
        close(fd);

        return NULL;
    }

    if (connect(fd, (struct sockaddr *)&address, sizeof(address)) < 0) {

        close(fd);

        return NULL;
    }

    FILE *io = fdopen(fd, "r+");

    if (!io) {
        close(fd);

        return NULL;
    }

    // Disable buffering for socket communications.
    if (setvbuf(io, NULL, _IONBF, 0) != 0) {
        fclose(io);

        return NULL;
    }

    return io;
}

/* Request and response management */

static gboolean finishRequest(FILE *io)
{
    if (fflush(io) != 0) {
        return FALSE;
    }

    // Notify the server that the request is complete.
    return shutdown(fileno(io), SHUT_WR) == 0;
}

static gboolean sendCommand(FILE *io, const char *command)
{
    if (fputs(command, io) == EOF) {
        return FALSE;
    }

    return finishRequest(io);
}

static ClientResult readResult(FILE *io)
{
    char reply[32];

    if (!fgets(reply, sizeof(reply), io)) {
        return CLIENT_ERROR;
    }

    if (strcmp(reply, "OK\n") != 0) {
        return CLIENT_ERROR;
    }

    return CLIENT_OK;
}

/* History entry management */

static gboolean parseEntryHeader(const char *line, size_t *index, size_t *length)
{
    const char *p = line;
    if (!parseDecimal(&p, MAX_HISTORY_ENTRIES, index) || !*index || *p != ' ') {
        return FALSE;
    }
    p++;
    return parseDecimal(&p, MAX_ENTRY_SIZE, length) && *length && p[0] == '\n' && p[1] == '\0';
}

static Entry *readEntry(FILE *io, size_t index, size_t length)
{
    Entry *entry = g_new0(Entry, 1);

    entry->index = index;
    entry->length = length;
    entry->text = g_malloc(length + 1);

    if (fread(entry->text, 1, length, io) != length) {
        freeEntry(entry);

        return NULL;
    }

    // Each entry must end with a newline.
    if (fgetc(io) != '\n') {
        freeEntry(entry);

        return NULL;
    }

    entry->text[length] = '\0';

    return entry;
}

static gboolean receiveHistory(FILE *io, GPtrArray *entries, unsigned *count)
{
    char line[128];

    *count = 0;

    while (fgets(line, sizeof(line), io)) {

        // The END marker confirms a complete response.
        if (strcmp(line, "END\n") == 0) {
            return TRUE;
        }

        if (*count >= MAX_HISTORY_ENTRIES) {
            return FALSE;
        }

        size_t index;
        size_t length;

        if (!parseEntryHeader(line, &index, &length)) {
            return FALSE;
        }

        Entry *entry = readEntry(io, index, length);

        if (!entry) {
            return FALSE;
        }

        g_ptr_array_add(entries, entry);

        (*count)++;
    }

    return FALSE;
}

/* Public history interface */

char *loadHistory(GPtrArray *entries)
{
    FILE *io = connectServer();

    if (!io) {
        return g_strdup(_("Daemon unavailable"));
    }

    if (!sendCommand(io, "list\n")) {
        fclose(io);

        return g_strdup(_("Daemon unavailable"));
    }

    unsigned count = 0;

    gboolean complete = receiveHistory(io, entries, &count);

    fclose(io);

    if (complete) {
        return g_strdup_printf(_("%u copies"), count);
    }

    return g_strdup_printf(_("Incomplete response (%u copies)"), count);
}

/* Clipboard restoration */

static gboolean sendRestoreHeader(FILE *io, const Entry *entry, gboolean saved)
{
    int result;

    if (saved) {
        result = fprintf(io, "restore %zu\n", entry->length);
    } else {
        result = fprintf(io, "match %zu %zu\n", entry->index, entry->length);
    }

    return result >= 0;
}

static gboolean sendRestoreRequest(FILE *io, const Entry *entry, gboolean saved)
{
    if (!sendRestoreHeader(io, entry, saved)) {
        return FALSE;
    }

    size_t written = fwrite(entry->text, 1, entry->length, io);

    if (written != entry->length) {
        return FALSE;
    }

    return finishRequest(io);
}

ClientResult restoreEntry(const Entry *entry, gboolean saved)
{
    if (!entry || !entry->text) {
        return CLIENT_ERROR;
    }

    if (entry->length > MAX_ENTRY_SIZE) {
        return CLIENT_ERROR;
    }

    FILE *io = connectServer();

    if (!io) {
        return CLIENT_UNAVAILABLE;
    }

    ClientResult result = CLIENT_ERROR;

    if (sendRestoreRequest(io, entry, saved)) {
        result = readResult(io);
    }

    fclose(io);

    return result;
}

/* History management */

ClientResult clearHistory(void)
{
    FILE *io = connectServer();

    if (!io) {
        return CLIENT_UNAVAILABLE;
    }

    ClientResult result = CLIENT_ERROR;

    if (sendCommand(io, "clear\n")) {
        result = readResult(io);
    }

    fclose(io);

    return result;
}
