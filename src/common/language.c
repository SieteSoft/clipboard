// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: language.c
 * Description: Language preferences and GNU MO catalog lookup.
 *
 * Website: https://sietesoft.com
 */

#include "language.h"
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>

#define DOMAIN "sietesoft-clipboard"
static unsigned char *catalog;
static size_t catalogSize;
static int bigEndian;

/* Resolve the per-user preference without requiring GTK in the daemon. */
static int configPath(char *path, size_t size)
{
    const char *base = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    int n;
    if (base && *base) {
        n = snprintf(path, size, "%s/sietesoft-clipboard-language", base);
    } else if (home && *home) {
        n = snprintf(path, size, "%s/.config/sietesoft-clipboard-language", home);
    } else {
        return 0;
    }
    return n >= 0 && (size_t)n < size;
}

const char *configuredLanguage(void)
{
    char path[PATH_MAX];
    char value[16];
    if (!configPath(path, sizeof path)) {
        return "auto";
    }
    FILE *file = fopen(path, "r");
    if (!file) {
        return "auto";
    }
    int ok = fscanf(file, "%15s", value) == 1;
    fclose(file);
    if (ok && !strcmp(value, "es")) {
        return "es";
    }
    if (ok && !strcmp(value, "en")) {
        return "en";
    }
    return "auto";
}

int saveLanguage(const char *choice)
{
    char path[PATH_MAX];
    char temporary[PATH_MAX];
    if (!choice || (strcmp(choice, "auto") && strcmp(choice, "es") && strcmp(choice, "en"))) {
        return 0;
    }
    if (!configPath(path, sizeof path)) {
        return 0;
    }
    char *slash = strrchr(path, '/');
    if (!slash) {
        return 0;
    }
    *slash = 0;
    int ok = mkdir(path, 0700) == 0 || errno == EEXIST;
    *slash = '/';
    if (!ok) {
        return 0;
    }
    int n = snprintf(temporary, sizeof temporary, "%s.XXXXXX", path);
    if (n < 0 || (size_t)n >= sizeof temporary) {
        return 0;
    }
    int fd = mkstemp(temporary);
    if (fd < 0) {
        return 0;
    }
    FILE *file = fdopen(fd, "w");
    if (!file) {
        close(fd);
        unlink(temporary);
        return 0;
    }
    ok = fprintf(file, "%s\n", choice) > 0;
    if (fclose(file) != 0) {
        ok = 0;
    }
    if (ok) {
        ok = rename(temporary, path) == 0;
    }
    if (!ok) {
        unlink(temporary);
    }
    return ok;
}

/* Read GNU MO catalogs even on systems with only the C locale installed. */
static uint32_t wordAt(size_t offset)
{
    const unsigned char *b = catalog + offset;
    if (bigEndian) {
        return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
    }
    return ((uint32_t)b[3] << 24) | ((uint32_t)b[2] << 16) | ((uint32_t)b[1] << 8) | b[0];
}

static void loadCatalog(const char *directory, const char *language)
{
    char path[PATH_MAX];
    int n = snprintf(path, sizeof path, "%s/%s/LC_MESSAGES/%s.mo", directory, language, DOMAIN);
    if (n < 0 || (size_t)n >= sizeof path) {
        return;
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        return;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return;
    }
    long length = ftell(file);
    if (length < 28 || length > 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return;
    }
    catalog = malloc((size_t)length);
    if (catalog && fread(catalog, 1, (size_t)length, file) == (size_t)length) {
        catalogSize = (size_t)length;
        bigEndian = catalog[0] == 0x95;
        if (wordAt(0) != 0x950412de) {
            catalogSize = 0;
        }
    }
    fclose(file);
    if (!catalogSize) {
        free(catalog);
        catalog = NULL;
    }
}

const char *translateText(const char *text)
{
    if (!catalogSize) {
        return text;
    }
    uint32_t count = wordAt(8);
    uint32_t originals = wordAt(12);
    uint32_t translations = wordAt(16);
    if (originals > catalogSize || translations > catalogSize ||
        count > (catalogSize - originals) / 8 || count > (catalogSize - translations) / 8) {
        return text;
    }
    for (uint32_t i = 0; i < count; i++) {
        size_t a = originals + 8 * (size_t)i;
        size_t b = translations + 8 * (size_t)i;
        uint32_t len = wordAt(a);
        uint32_t off = wordAt(a + 4);
        uint32_t tlen = wordAt(b);
        uint32_t toff = wordAt(b + 4);
        if (off >= catalogSize || len >= catalogSize - off || toff >= catalogSize ||
            tlen >= catalogSize - toff) {
            continue;
        }
        if (catalog[off + len] || catalog[toff + tlen] || !tlen) {
            continue;
        }
        if (strlen(text) == len && !memcmp(text, catalog + off, len)) {
            return (const char *)catalog + toff;
        }
    }
    return text;
}

static const char *systemLanguage(void)
{
    const char *value = getenv("LANGUAGE");
    if (!value || !*value) {
        value = setlocale(LC_MESSAGES, NULL);
    }
    if (value && !strncmp(value, "es", 2) && (!value[2] || strchr("_.@:-", value[2]))) {
        return "es";
    }
    return "en";
}

/* Prefer catalogs beside development binaries; installed packages use /usr/share. */
void initializeLanguage(void)
{
    free(catalog);
    catalog = NULL;
    catalogSize = 0;
    setlocale(LC_ALL, "");
    const char *choice = configuredLanguage();
    if (!strcmp(choice, "auto")) {
        choice = systemLanguage();
    }
    char path[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    const char *directory = "/usr/share/locale";
    if (n > 0) {
        path[n] = 0;
        char *slash = strrchr(path, '/');
        if (slash && (size_t)(slash - path) + 8 < sizeof path) {
            strcpy(slash, "/locale");
            struct stat info;

            if (stat(path, &info) == 0 && S_ISDIR(info.st_mode)) {
                directory = path;
            }
        }
    }
    bindtextdomain(DOMAIN, directory);
    bind_textdomain_codeset(DOMAIN, "UTF-8");
    textdomain(DOMAIN);
    loadCatalog(directory, choice);
}
