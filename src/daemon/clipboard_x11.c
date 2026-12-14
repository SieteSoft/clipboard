// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: clipboard_x11.c
 * Description: X11 selection monitoring and incremental clipboard transfers.
 *
 * Website: https://sietesoft.com
 */

#include "language.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/extensions/Xfixes.h>
#include "clipboard_x11.h"

/* Match the existing socket protocol's per-entry limit. */
#define TEXT_LIMIT (1024U * 1024U)
#define CHUNK_LIMIT (64U * 1024U)
#define TRANSFER_TIMEOUT 5000
#define SEND_SLOTS 4

static Display *display;
static Window ownerWindow;
static Atom clipboard;
static Atom utf8;
static Atom targets;
static Atom property;
static Atom incr;
static int eventBase;
static int errorBase;
static int paused;
static size_t chunkSize;
static unsigned char *restored;
static size_t restoredLength;

/* A fresh request window isolates late events from previous conversions. */
static struct {
    Window window;
    unsigned char *data;
    size_t length;
    int incremental;
    int64_t deadline;
} receive;

/* Each outgoing transfer owns a snapshot, independent of clipboard changes. */
static struct {
    Window window;
    Atom property;
    unsigned char *data;
    size_t length;
    size_t offset;
    int64_t deadline;
} sends[SEND_SLOTS];

static int64_t nowMs(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int handleXError(Display *d, XErrorEvent *event)
{
    /* A paste target can disappear between two protocol events. */
    if (event->error_code != BadWindow) {
        char message[256];
        XGetErrorText(d, event->error_code, message, sizeof message);
        fprintf(stderr, "X11: %s\n", message);
    }
    return 0;
}

static void cancelReceive(void)
{

    if (receive.window) {
        XDestroyWindow(display, receive.window);
    }
    free(receive.data);
    memset(&receive, 0, sizeof receive);
}

static void cancelSend(size_t i)
{
    Window window = sends[i].window;
    free(sends[i].data);
    memset(&sends[i], 0, sizeof sends[i]);
    if (!window) {
        return;
    }
    for (size_t j = 0; j < SEND_SLOTS; ++j) {
        if (sends[j].window == window) {
            return;
        }
    }
    XSelectInput(display, window, NoEventMask);
}

void setCapturePaused(int value)
{
    paused = !!value;
    if (paused) {
        cancelReceive();
        XFlush(display);
    }
}

int isCapturePaused(void)
{
    return paused;
}

int clipboardFd(void)
{
    return ConnectionNumber(display);
}

int initializeClipboard(void)
{
    display = XOpenDisplay(NULL);
    if (!display) {
        return 0;
    }
    if (!XFixesQueryExtension(display, &eventBase, &errorBase)) {
        XCloseDisplay(display);
        display = NULL;
        return 0;
    }
    XSetErrorHandler(handleXError);
    clipboard = XInternAtom(display, "CLIPBOARD", False);
    utf8 = XInternAtom(display, "UTF8_STRING", False);
    targets = XInternAtom(display, "TARGETS", False);
    property = XInternAtom(display, "SIETESOFT_CLIPBOARD", False);
    incr = XInternAtom(display, "INCR", False);
    long words = XMaxRequestSize(display);
    if (words <= 32) {
        XCloseDisplay(display);
        display = NULL;
        return 0;
    }
    chunkSize = (size_t)(words - 32) * 4;
    if (chunkSize > CHUNK_LIMIT) {
        chunkSize = CHUNK_LIMIT;
    }
    ownerWindow = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 1, 1, 0, 0, 0);
    XFixesSelectSelectionInput(display, ownerWindow, clipboard,
                               XFixesSetSelectionOwnerNotifyMask |
                                   XFixesSelectionWindowDestroyNotifyMask |
                                   XFixesSelectionClientCloseNotifyMask);
    XFlush(display);
    return 1;
}

int restoreClipboard(const ClipboardEntry *entry)
{
    if (!entry || !entry->text || !entry->length || entry->length > TEXT_LIMIT) {
        return 0;
    }
    unsigned char *copy = malloc(entry->length);
    if (!copy) {
        return 0;
    }
    memcpy(copy, entry->text, entry->length);
    XSetSelectionOwner(display, clipboard, ownerWindow, CurrentTime);
    if (XGetSelectionOwner(display, clipboard) != ownerWindow) {
        free(copy);
        return 0;
    }
    cancelReceive();
    free(restored);
    restored = copy;
    restoredLength = entry->length;
    return 1;
}

static void startReceive(const XFixesSelectionNotifyEvent *event)
{
    cancelReceive();
    if (paused || !event->owner || event->owner == ownerWindow) {
        return;
    }
    receive.window = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 1, 1, 0, 0, 0);
    XSelectInput(display, receive.window, PropertyChangeMask);
    receive.deadline = nowMs() + TRANSFER_TIMEOUT;
    XConvertSelection(display, clipboard, utf8, property, receive.window, event->timestamp);
}

static void store(const unsigned char *data, size_t length)
{
    if (!paused && length && addHistory(data, length) == 1) {
        puts(_("[Clipboard] New copy stored"));
        fflush(stdout);
    }
}

/* Read a bounded property. Xlib returns format-32 items as unsigned longs. */
static int readProperty(Atom *type, int *format, unsigned long *count, unsigned char **data)
{
    unsigned long remaining = 0;
    int result = XGetWindowProperty(display, receive.window, property, 0, (long)(TEXT_LIMIT / 4),
                                    True, AnyPropertyType, type, format, count, &remaining, data);

    return result == Success && remaining == 0;
}

static void selectionNotify(const XSelectionEvent *event)
{
    if (!receive.window || event->requestor != receive.window || event->selection != clipboard ||
        event->target != utf8) {
        return;
    }

    if (event->property != property || paused) {
        cancelReceive();
        return;
    }
    Atom type;
    int format;
    unsigned long count;
    unsigned char *data = NULL;
    if (readProperty(&type, &format, &count, &data)) {
        if (type == incr && format == 32 &&
            (count == 0 || (count == 1 && data && *(unsigned long *)data <= TEXT_LIMIT))) {
            receive.incremental = 1;
            receive.deadline = nowMs() + TRANSFER_TIMEOUT;
            if (data) {
                XFree(data);
            }
            return;
        }
        if (type == utf8 && format == 8 && count <= TEXT_LIMIT) {
            store(data, count);
        }
    }
    if (data) {
        XFree(data);
    }
    cancelReceive();
}

/* Append a nonempty chunk without exceeding the per-entry memory limit. */
static int appendReceiveChunk(const unsigned char *data, size_t count)
{
    unsigned char *next = realloc(receive.data, receive.length + count);
    if (!next) {
        return 0;
    }

    receive.data = next;
    memcpy(next + receive.length, data, count);
    receive.length += count;
    receive.deadline = nowMs() + TRANSFER_TIMEOUT;
    return 1;
}

/* Return true only when the incremental transfer should remain active. */
static int processReceiveChunk(Atom type, int format, unsigned long count,
                               const unsigned char *data)
{
    if (type != utf8 || format != 8 || paused || count > TEXT_LIMIT - receive.length) {
        return 0;
    }

    if (!count) {
        store(receive.data, receive.length);
        return 0;
    }

    return data && appendReceiveChunk(data, count);
}

/* Release the Xlib property on every path; cancel on completion or error. */
static void receiveChunk(void)
{
    Atom type;
    int format;
    unsigned long count;
    unsigned char *data = NULL;
    int active = 0;

    if (readProperty(&type, &format, &count, &data)) {
        active = processReceiveChunk(type, format, count, data);
    }

    if (data) {
        XFree(data);
    }
    if (!active) {
        cancelReceive();
    }
}

static int startSend(Window window, Atom dest)
{
    size_t slot = SEND_SLOTS;
    for (size_t i = 0; i < SEND_SLOTS; ++i) {
        if (sends[i].window == window && sends[i].property == dest) {
            return 0;
        }
        if (!sends[i].window && slot == SEND_SLOTS) {
            slot = i;
        }
    }
    if (slot == SEND_SLOTS) {
        return 0;
    }
    unsigned char *copy = malloc(restoredLength);
    if (!copy) {
        return 0;
    }
    memcpy(copy, restored, restoredLength);
    sends[slot].window = window;
    sends[slot].property = dest;
    sends[slot].data = copy;
    sends[slot].length = restoredLength;
    sends[slot].deadline = nowMs() + TRANSFER_TIMEOUT;
    XSelectInput(display, window, PropertyChangeMask | StructureNotifyMask);
    unsigned long size = restoredLength;
    XChangeProperty(display, window, dest, incr, 32, PropModeReplace, (unsigned char *)&size, 1);
    return 1;
}

static void selectionRequest(const XSelectionRequestEvent *request)
{
    XEvent response = {0};
    response.xselection.type = SelectionNotify;
    response.xselection.display = display;
    response.xselection.requestor = request->requestor;
    response.xselection.selection = request->selection;
    response.xselection.target = request->target;
    response.xselection.time = request->time;
    Atom dest = request->property ? request->property : request->target;
    if (request->selection == clipboard && restored) {
        if (request->target == targets) {
            Atom list[] = {targets, utf8};
            XChangeProperty(display, request->requestor, dest, XA_ATOM, 32, PropModeReplace,
                            (unsigned char *)list, 2);
            response.xselection.property = dest;
        } else if (request->target == utf8) {
            if (restoredLength <= chunkSize) {
                XChangeProperty(display, request->requestor, dest, utf8, 8, PropModeReplace,
                                restored, (int)restoredLength);
                response.xselection.property = dest;
            } else if (startSend(request->requestor, dest)) {
                response.xselection.property = dest;
            }
        }
    }
    XSendEvent(display, request->requestor, False, 0, &response);
}

static void propertyNotify(const XPropertyEvent *event)
{
    if (receive.incremental && event->window == receive.window && event->atom == property &&
        event->state == PropertyNewValue) {
        receiveChunk();
    }
    if (event->state != PropertyDelete) {
        return;
    }
    for (size_t i = 0; i < SEND_SLOTS; ++i) {
        if (sends[i].window != event->window || sends[i].property != event->atom) {
            continue;
        }
        size_t length = sends[i].length - sends[i].offset;
        if (length > chunkSize) {
            length = chunkSize;
        }
        XChangeProperty(display, sends[i].window, sends[i].property, utf8, 8, PropModeReplace,
                        sends[i].data + sends[i].offset, (int)length);
        sends[i].offset += length;
        sends[i].deadline = nowMs() + TRANSFER_TIMEOUT;
        if (!length) {
            cancelSend(i);
        }
        break;
    }
}

void processX11Events(void)
{
    int64_t now = nowMs();
    if (receive.window && now >= receive.deadline) {
        cancelReceive();
    }
    for (size_t i = 0; i < SEND_SLOTS; ++i) {
        if (sends[i].window && now >= sends[i].deadline) {
            cancelSend(i);
        }
    }
    /* Bound work per iteration so socket clients get a chance to run. */
    for (int i = 0; i < 128 && XPending(display); ++i) {
        XEvent event;
        XNextEvent(display, &event);
        if (event.type == eventBase + XFixesSelectionNotify) {
            startReceive((XFixesSelectionNotifyEvent *)&event);
            continue;
        }
        switch (event.type) {
        case SelectionNotify:
            selectionNotify(&event.xselection);
            break;
        case SelectionRequest:
            selectionRequest(&event.xselectionrequest);
            break;
        case PropertyNotify:
            propertyNotify(&event.xproperty);
            break;
        case SelectionClear:
            if (event.xselectionclear.selection == clipboard &&
                XGetSelectionOwner(display, clipboard) != ownerWindow) {
                free(restored);
                restored = NULL;
                restoredLength = 0;
            }
            break;
        case DestroyNotify:
            for (size_t j = 0; j < SEND_SLOTS; ++j) {
                if (sends[j].window == event.xdestroywindow.window) {
                    cancelSend(j);
                }
            }
            break;
        }
    }
    XFlush(display);
}

void cleanupClipboard(void)
{
    cancelReceive();
    for (size_t i = 0; i < SEND_SLOTS; ++i) {
        cancelSend(i);
    }
    free(restored);
    restored = NULL;
    restoredLength = 0;
    XDestroyWindow(display, ownerWindow);
    XCloseDisplay(display);
    display = NULL;
}
