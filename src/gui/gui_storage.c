// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: gui_storage.c
 * Description: SQLite storage and saved clipboard management.
 *
 * Website: https://sietesoft.com
 */

#include "language.h"
#include "gui_storage.h"

#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <limits.h>

/* Storage configuration */

#define DATABASE_NAME "clipboard.db"
#define DATABASE_TIMEOUT 1000

/* Database connection */

static sqlite3 *db = NULL;

/* Database schema */

static const char *createTableSQL = "CREATE TABLE IF NOT EXISTS copies ("
                                    "    id INTEGER PRIMARY KEY,"
                                    "    text BLOB NOT NULL UNIQUE,"
                                    "    favorite INTEGER NOT NULL DEFAULT 0 "
                                    "        CHECK(favorite IN (0,1))"
                                    ")";

/* Storage directory management */

static char *createStorageDirectory(void)
{
    char *dir = g_build_filename(g_get_user_data_dir(), "sietesoft", "clipboard", NULL);

    if (g_mkdir_with_parents(dir, 0700) != 0) {
        g_free(dir);

        return NULL;
    }

    if (chmod(dir, 0700) != 0) {
        g_free(dir);

        return NULL;
    }

    return dir;
}

static char *getDatabasePath(void)
{
    char *dir = createStorageDirectory();

    if (!dir) {
        return NULL;
    }

    char *path = g_build_filename(dir, DATABASE_NAME, NULL);

    g_free(dir);

    return path;
}

/* Database file management */

static gboolean prepareDatabaseFile(const char *path)
{
    int fd = open(path, O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);

    if (fd < 0) {
        return FALSE;
    }

    struct stat info;

    gboolean ok = fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && fchmod(fd, 0600) == 0;

    if (close(fd) != 0) {
        ok = FALSE;
    }

    return ok;
}

/* Database initialization */

static gboolean initializeDatabase(void)
{
    if (sqlite3_busy_timeout(db, DATABASE_TIMEOUT) != SQLITE_OK) {
        return FALSE;
    }

    int result = sqlite3_exec(db, createTableSQL, NULL, NULL, NULL);

    return result == SQLITE_OK;
}

static gboolean connectDatabase(const char *path)
{
    int result = sqlite3_open_v2(
        path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOFOLLOW, NULL);

    if (result != SQLITE_OK) {
        return FALSE;
    }

    return initializeDatabase();
}

/* Public storage lifecycle */

gboolean storageAvailable(void)
{
    return db != NULL;
}

void closeStorage(void)
{
    if (db) {
        sqlite3_close_v2(db);

        db = NULL;
    }
}

gboolean openStorage(void)
{
    if (storageAvailable()) {
        return TRUE;
    }

    char *path = getDatabasePath();

    if (!path) {
        return FALSE;
    }

    gboolean ok = prepareDatabaseFile(path);

    if (ok) {
        ok = connectDatabase(path);
    }

    g_free(path);

    if (!ok) {
        closeStorage();
    }

    return ok;
}

/* Saved entries queries */

static const char *getSelectSQL(gboolean favorites)
{
    if (favorites) {
        return "SELECT id, text, favorite "
               "FROM copies "
               "WHERE favorite = 1 "
               "ORDER BY id DESC";
    }

    return "SELECT id, text, favorite "
           "FROM copies "
           "ORDER BY id DESC";
}

/* Saved entry management */

static Entry *readSavedEntry(sqlite3_stmt *statement)
{
    const void *blob = sqlite3_column_blob(statement, 1);

    int length = sqlite3_column_bytes(statement, 1);

    if (length < 0) {
        return NULL;
    }

    if (length > 0 && !blob) {
        return NULL;
    }

    if (sqlite3_errcode(db) == SQLITE_NOMEM) {
        return NULL;
    }

    Entry *entry = g_new0(Entry, 1);

    entry->id = sqlite3_column_int64(statement, 0);
    entry->length = (size_t)length;
    entry->favorite = sqlite3_column_int(statement, 2);

    entry->text = g_malloc(entry->length + 1);

    if (entry->length > 0) {
        memcpy(entry->text, blob, entry->length);
    }

    entry->text[entry->length] = '\0';

    return entry;
}

static gboolean readSavedEntries(sqlite3_stmt *statement, GPtrArray *entries, unsigned *count)
{
    int result;

    *count = 0;

    while ((result = sqlite3_step(statement)) == SQLITE_ROW) {

        Entry *entry = readSavedEntry(statement);

        if (!entry) {
            return FALSE;
        }

        g_ptr_array_add(entries, entry);

        (*count)++;
    }

    return result == SQLITE_DONE;
}

/* Public saved entries interface */

char *loadSaved(GPtrArray *entries, gboolean favorites)
{
    if (!storageAvailable()) {
        return g_strdup(_("Database unavailable"));
    }

    sqlite3_stmt *statement = NULL;

    const char *sql = getSelectSQL(favorites);

    int result = sqlite3_prepare_v2(db, sql, -1, &statement, NULL);

    if (result != SQLITE_OK) {
        sqlite3_finalize(statement);

        return g_strdup(_("SQLite error"));
    }

    unsigned count = 0;

    gboolean complete = readSavedEntries(statement, entries, &count);

    if (sqlite3_finalize(statement) != SQLITE_OK) {
        complete = FALSE;
    }

    if (complete) {
        return g_strdup_printf(_("%u copies"), count);
    }

    return g_strdup_printf(_("Read error (%u copies)"), count);
}

/* Storage modification queries */

static const char *getActionSQL(StorageAction action, gboolean saved)
{
    switch (action) {

    case STORAGE_SAVE:

        if (saved) {
            return NULL;
        }

        return "INSERT INTO copies(text) "
               "VALUES(?) "
               "ON CONFLICT(text) DO NOTHING";

    case STORAGE_FAVORITE:

        if (saved) {
            return "UPDATE copies "
                   "SET favorite = 1 - favorite "
                   "WHERE id = ?";
        }

        return "INSERT INTO copies(text, favorite) "
               "VALUES(?, 1) "
               "ON CONFLICT(text) "
               "DO UPDATE SET favorite = 1";

    case STORAGE_DELETE:

        if (!saved) {
            return NULL;
        }

        return "DELETE FROM copies "
               "WHERE id = ?";

    default:

        return NULL;
    }
}

/* Statement parameter management */

static int bindEntryId(sqlite3_stmt *statement, const Entry *entry)
{
    if (entry->id <= 0) {
        return SQLITE_MISUSE;
    }

    return sqlite3_bind_int64(statement, 1, entry->id);
}

static int bindEntryText(sqlite3_stmt *statement, const Entry *entry)
{
    if (!entry->text) {
        return SQLITE_MISUSE;
    }

    if (entry->length > INT_MAX) {
        return SQLITE_TOOBIG;
    }

    return sqlite3_bind_blob(statement, 1, entry->text, (int)entry->length, SQLITE_TRANSIENT);
}

static int bindActionParameters(sqlite3_stmt *statement, const Entry *entry, StorageAction action,
                                gboolean saved)
{
    switch (action) {

    case STORAGE_SAVE:

        return bindEntryText(statement, entry);

    case STORAGE_FAVORITE:

        if (saved) {
            return bindEntryId(statement, entry);
        }

        return bindEntryText(statement, entry);

    case STORAGE_DELETE:

        return bindEntryId(statement, entry);

    default:

        return SQLITE_MISUSE;
    }
}

/* Statement execution */

static gboolean executeStorageAction(const char *sql, const Entry *entry, StorageAction action,
                                     gboolean saved)
{
    sqlite3_stmt *statement = NULL;

    int result = sqlite3_prepare_v2(db, sql, -1, &statement, NULL);

    if (result == SQLITE_OK) {
        result = bindActionParameters(statement, entry, action, saved);
    }

    if (result == SQLITE_OK) {
        result = sqlite3_step(statement);
    }

    int finalResult = sqlite3_finalize(statement);

    return result == SQLITE_DONE && finalResult == SQLITE_OK;
}

/* Public storage modification interface */

gboolean changeStorage(const Entry *entry, StorageAction action, gboolean saved)
{
    if (!storageAvailable() || !entry) {
        return FALSE;
    }

    const char *sql = getActionSQL(action, saved);

    if (!sql) {
        return FALSE;
    }

    return executeStorageAction(sql, entry, action, saved);
}
