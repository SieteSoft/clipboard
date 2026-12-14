// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: clipboardctl.c
 * Description: Command-line client for the clipboard daemon.
 *
 * Website: https://sietesoft.com
 */

#include "language.h"
#include <stdio.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>

#define SOCKET_TIMEOUT_SECONDS 2
#define RESPONSE_BUFFER_SIZE 4096

/* Resolve the daemon socket in the current user's runtime directory. */
static int buildAddress(struct sockaddr_un *address)
{
    const char *dir = getenv("XDG_RUNTIME_DIR");
    if (!dir) {
        return 0;
    }

    address->sun_family = AF_UNIX;
    int length =
        snprintf(address->sun_path, sizeof address->sun_path, "%s/sietesoft-clipboard.sock", dir);
    return length >= 0 && (size_t)length < sizeof address->sun_path;
}

/* Connect with the same send and receive timeouts as the original client. */
static int connectDaemon(void)
{
    struct sockaddr_un address = {0};
    if (!buildAddress(&address)) {
        return -1;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }

    struct timeval timeout = {SOCKET_TIMEOUT_SECONDS, 0};
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) < 0 ||
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) < 0) {
        close(fd);
        return -1;
    }
    if (connect(fd, (struct sockaddr *)&address, sizeof address) < 0) {
        perror("connect");
        close(fd);
        return -1;
    }
    return fd;
}

/* Send one command and stream the daemon response to standard output. */
static int exchangeCommand(FILE *io, int fd, int argc, char **argv)
{
    if (fprintf(io, "%s%s%s\n", argv[1], argc == 3 ? " " : "", argc == 3 ? argv[2] : "") < 0 ||
        fflush(io) != 0 || shutdown(fd, SHUT_WR) != 0) {
        return 0;
    }

    char buffer[RESPONSE_BUFFER_SIZE];
    size_t count;
    while ((count = fread(buffer, 1, sizeof buffer, io)) > 0) {
        if (fwrite(buffer, 1, count, stdout) != count) {
            return 0;
        }
    }
    return !ferror(io) && fflush(stdout) == 0;
}

int main(int argc, char **argv)
{
    initializeLanguage();
    signal(SIGPIPE, SIG_IGN);
    if (argc < 2 || argc > 3) {
        fputs(_("Usage: clipboardctl list|get N|clear|exit|pause|resume|status\n"), stderr);
        return EXIT_FAILURE;
    }

    int fd = connectDaemon();
    if (fd < 0) {
        return EXIT_FAILURE;
    }

    FILE *io = fdopen(fd, "r+");
    if (!io) {
        close(fd);
        return EXIT_FAILURE;
    }

    int ok = exchangeCommand(io, fd, argc, argv);
    if (fclose(io) != 0) {
        ok = 0;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
