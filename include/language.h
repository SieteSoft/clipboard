// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: language.h
 * Description: Public interface: language preferences and GNU MO catalog lookup.
 *
 * Website: https://sietesoft.com
 */

#ifndef CLIPBOARD_LANGUAGE_H
#define CLIPBOARD_LANGUAGE_H
#include <libintl.h>
#define _(text) translateText(text)
const char *translateText(const char *text);
void initializeLanguage(void);
const char *configuredLanguage(void);
int saveLanguage(const char *choice);
#endif
