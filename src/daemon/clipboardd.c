// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: clipboardd.c
 * Description: Daemon initialization, event loop and shutdown.
 *
 * Website: https://sietesoft.com
 */

#include "language.h"
#include <stdio.h>
#include <stdlib.h>
#include <poll.h>
#include <errno.h>
#include <signal.h>
#include "clipboard_x11.h"
#include "server.h"

#define POLL_INTERVAL_MS 500

static volatile sig_atomic_t running = 1;

/* Request shutdown without performing cleanup in the signal handler. */
static void stop(int sig)
{
    (void)sig;
    running = 0;
}

static void configureSignals(void)
{
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
}

/* Check the two permanent descriptors, not individual client sockets. */
static int hasPollError(const struct pollfd *fds)
{
    return (fds[0].revents | fds[1].revents) & (POLLERR | POLLHUP | POLLNVAL);
}

/* Multiplex X11 events and local socket clients in a single thread. */
static int runEventLoop(int server)
{
    struct pollfd fds[2 + SERVER_CLIENTS] = {{clipboardFd(), POLLIN, 0}, {server, POLLIN, 0}};

    while (running) {
        processX11Events();
        prepareClients(fds + 2);
        int result = poll(fds, 2 + SERVER_CLIENTS, POLL_INTERVAL_MS);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("poll");
            return EXIT_FAILURE;
        }
        if (hasPollError(fds)) {
            return EXIT_FAILURE;
        }
        if (fds[0].revents & POLLIN) {
            processX11Events();
        }
        if (!processClients(server, fds[1].revents, fds + 2)) {
            break;
        }
    }
    return EXIT_SUCCESS;
}

int main(void)
{
    initializeLanguage();
    configureSignals();
    if (!initializeClipboard()) {
        return EXIT_FAILURE;
    }

    int server = openServer();
    if (server < 0) {
        cleanupClipboard();
        return EXIT_FAILURE;
    }

    puts(_("Clipboard monitor started"));
    int result = runEventLoop(server);
    closeServer(server);
    freeHistory();
    cleanupClipboard();
    return result;
}
