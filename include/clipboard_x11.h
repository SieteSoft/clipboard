// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: clipboard_x11.h
 * Description: Public interface: x11 selection monitoring and incremental clipboard transfers.
 *
 * Website: https://sietesoft.com
 */

#ifndef CLIPBOARD_X11_H
#define CLIPBOARD_X11_H
#include "history.h"
int initializeClipboard(void);
int restoreClipboard(const ClipboardEntry *entry);
void processX11Events(void);
void cleanupClipboard(void);
int clipboardFd(void);
void setCapturePaused(int paused);
int isCapturePaused(void);
#endif
