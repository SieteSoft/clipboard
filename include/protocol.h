// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: protocol.h
 * Description: Bounded decimal parsing for the local socket protocol.
 *
 * Website: https://sietesoft.com
 */

#ifndef CLIPBOARD_PROTOCOL_H
#define CLIPBOARD_PROTOCOL_H
#include <stddef.h>

/* Parse one unsigned decimal field without arithmetic overflow. */
static inline int parseDecimal(const char **cursor, size_t limit, size_t *value)
{
    const char *p = *cursor;
    size_t result = 0;
    if (*p < '0' || *p > '9') {
        return 0;
    }
    while (*p >= '0' && *p <= '9') {
        size_t digit = (size_t)(*p - '0');
        if (digit > limit || result > (limit - digit) / 10) {
            return 0;
        }
        result = result * 10 + digit;
        p++;
    }
    *cursor = p;
    *value = result;
    return 1;
}
#endif
