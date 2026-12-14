// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: server.c
 * Description: Private Unix socket server and request processing.
 *
 * Website: https://sietesoft.com
 */

#define _GNU_SOURCE
#include "language.h"
#include <stdio.h>
#include <poll.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/file.h>
#include <fcntl.h>
#include "server.h"
#include "protocol.h"
#include "clipboard_x11.h"
static struct sockaddr_un address;
static int lockFd = -1;

static void releaseLock(void)
{
    if (lockFd >= 0) {
        close(lockFd);
        lockFd = -1;
    }
}

/* Remove only a stale socket owned by the current user. */
static int prepareSocketPath(void)
{
    struct stat st;
    if (lstat(address.sun_path, &st) < 0) {
        return errno == ENOENT;
    }
    if (!S_ISSOCK(st.st_mode) || st.st_uid != getuid()) {
        return 0;
    }

    int probe = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (probe < 0) {
        return 0;
    }
    int result = connect(probe, (struct sockaddr *)&address, sizeof address);
    int saved = errno;
    close(probe);
    if (result == 0 || saved != ECONNREFUSED) {
        fputs(_("Existing socket active or cannot be verified\n"), stderr);
        return 0;
    }
    return unlink(address.sun_path) == 0;
}

/* Acquire the exclusive daemon lock before touching the socket. */
static int acquireLock(const char *path)
{
    struct stat st;
    lockFd = open(path, O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (lockFd < 0) {
        perror("open lock");
        return 0;
    }
    if (fstat(lockFd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_uid != getuid()) {
        releaseLock();
        return 0;
    }
    if (flock(lockFd, LOCK_EX | LOCK_NB) < 0) {
        fprintf(stderr, _("Could not acquire daemon lock: %s\n"), strerror(errno));
        releaseLock();
        return 0;
    }
    return 1;
}

/* Bind with private permissions, restoring the original process umask. */
static int bindPrivateSocket(int fd)
{
    mode_t old = umask(0077);
    int result = bind(fd, (struct sockaddr *)&address, sizeof address);
    umask(old);
    if (result < 0) {
        perror("bind");
    }
    return result == 0;
}

int openServer(void)
{
    const char *dir = getenv("XDG_RUNTIME_DIR");
    struct stat st;
    char lockPath[sizeof address.sun_path + 8];
    if (!dir || stat(dir, &st) < 0 || !S_ISDIR(st.st_mode) || st.st_uid != getuid() ||
        (st.st_mode & 0077)) {
        fputs(_("XDG_RUNTIME_DIR is not private or unavailable\n"), stderr);
        return -1;
    }
    address.sun_family = AF_UNIX;
    int n = snprintf(address.sun_path, sizeof address.sun_path, "%s/sietesoft-clipboard.sock", dir);
    if (n < 0 || (size_t)n >= sizeof address.sun_path) {
        return -1;
    }
    n = snprintf(lockPath, sizeof lockPath, "%s.lock", address.sun_path);
    if (n < 0 || (size_t)n >= sizeof lockPath || !acquireLock(lockPath)) {
        return -1;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) {
        releaseLock();
        return -1;
    }
    if (!prepareSocketPath() || !bindPrivateSocket(fd)) {
        close(fd);
        releaseLock();
        return -1;
    }
    if (listen(fd, 8) < 0) {
        closeServer(fd);
        return -1;
    }
    return fd;
}
#define MAX_PAYLOAD (1024U * 1024U)
#define TIMEOUT_MS 3000

typedef struct {
    int fd;
    char line[256];
    size_t used;
    size_t expected;
    size_t received;
    size_t sent;
    size_t outLength;
    size_t index;
    unsigned char *body;
    char *out;
    int exitAfter;
    long long deadline;
} Client;
static Client clients[SERVER_CLIENTS];
static int initialized;
static long long nowMs(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
/* Release all resources owned by a client. */
static void drop(Client *c)
{
    if (c->fd >= 0) {
        close(c->fd);
    }
    free(c->body);
    free(c->out);
    *c = (Client){.fd = -1};
}
/* Queue a short protocol response. */
static void reply(Client *c, const char *text)
{
    c->out = strdup(text);
    if (!c->out) {
        drop(c);
        return;
    }
    c->outLength = strlen(text);
}
/* Serialize a bounded snapshot for this client. */
static void replyHistory(Client *c)
{
    size_t length = 0;
    FILE *io = open_memstream(&c->out, &length);
    if (!io) {
        reply(c, "ERROR\n");
        return;
    }
    int ok = 1;
    for (size_t i = 1;; i++) {
        const ClipboardEntry *e = getHistory(i);
        if (!e) {
            break;
        }
        if (fprintf(io, "%zu %zu\n", i, e->length) < 0 ||
            fwrite(e->text, 1, e->length, io) != e->length || fputc('\n', io) == EOF) {
            ok = 0;
            break;
        }
    }
    if (fputs("END\n", io) == EOF) {
        ok = 0;
    }
    if (fclose(io) == EOF) {
        ok = 0;
    }
    if (!ok) {
        free(c->out);
        c->out = NULL;
        reply(c, "ERROR\n");
    } else {
        c->outLength = length;
    }
}

/* Dispatch a complete request. */
static void execute(Client *c)
{
    char *line = c->line;
    if (!strcmp(line, "pause")) {
        setCapturePaused(1);
        reply(c, "OK\n");
    } else if (!strcmp(line, "resume")) {
        setCapturePaused(0);
        reply(c, "OK\n");
    } else if (!strcmp(line, "status")) {
        reply(c, isCapturePaused() ? "PAUSED\n" : "ACTIVE\n");
    } else if (!strcmp(line, "clear")) {
        freeHistory();
        reply(c, "OK\n");
    } else if (!strcmp(line, "exit")) {
        reply(c, "OK\n");
        if (c->fd >= 0) {
            c->exitAfter = 1;
        }
    } else if (!strcmp(line, "list")) {
        replyHistory(c);
    } else if (!strncmp(line, "restore ", 8)) {
        ClipboardEntry e = {.text = (char *)c->body, .length = c->expected};
        reply(c, restoreClipboard(&e) ? "OK\n" : "ERROR\n");
    } else if (!strncmp(line, "match ", 6)) {
        const ClipboardEntry *e = getHistory(c->index);
        reply(c, e && e->length == c->expected && !memcmp(e->text, c->body, c->expected) &&
                         restoreClipboard(e)
                     ? "OK\n"
                     : "ERROR\n");
    } else if (!strncmp(line, "get ", 4)) {
        char *end;
        errno = 0;
        unsigned long n = strtoul(line + 4, &end, 10);
        const ClipboardEntry *e = NULL;
        if (line[4] >= '0' && line[4] <= '9' && !errno && !*end && n) {
            e = getHistory(n);
        }
        reply(c, e && restoreClipboard(e) ? "OK\n" : "ERROR\n");
    } else {
        reply(c, "ERROR\n");
    }
}
/* Validate the request header before allocating a payload. */
static void header(Client *c)
{
    size_t length = 0;
    const char *p;
    if (!strncmp(c->line, "restore ", 8)) {
        p = c->line + 8;
    } else if (!strncmp(c->line, "match ", 6)) {
        p = c->line + 6;
        if (!parseDecimal(&p, MAX_HISTORY, &c->index) || !c->index || *p != ' ') {
            reply(c, "ERROR\n");
            return;
        }
        p++;
    } else {
        execute(c);
        return;
    }
    if (!parseDecimal(&p, MAX_PAYLOAD, &length) || !length || *p) {
        reply(c, "ERROR\n");
        return;
    }
    c->body = malloc(length + 1);
    if (!c->body) {
        reply(c, "ERROR\n");
        return;
    }
    c->expected = length;
}
/* Consume available bytes without blocking other clients. */
static void receive(Client *c)
{
    unsigned char buf[16384];
    ssize_t n = recv(c->fd, buf, sizeof buf, 0);
    if (n <= 0) {
        if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            drop(c);
        }
        return;
    }
    for (size_t i = 0; i < (size_t)n && c->fd >= 0 && !c->out; i++) {
        if (c->expected) {
            c->body[c->received++] = buf[i];
            if (c->received == c->expected) {
                c->body[c->received] = 0;
                execute(c);
            }
        } else if (buf[i] == '\n') {
            if (c->used && c->line[c->used - 1] == '\r') {
                c->used--;
            }
            c->line[c->used] = 0;
            header(c);
        } else if (!buf[i] || c->used >= sizeof c->line - 1) {
            reply(c, "ERROR\n");
        } else {
            c->line[c->used++] = (char)buf[i];
        }
    }
}

void prepareClients(struct pollfd *fds)
{
    if (!initialized) {
        for (int i = 0; i < SERVER_CLIENTS; i++) {
            clients[i].fd = -1;
        }
        initialized = 1;
    }
    for (int i = 0; i < SERVER_CLIENTS; i++) {
        fds[i] = (struct pollfd){clients[i].fd, clients[i].out ? POLLOUT : POLLIN, 0};
    }
}

int processClients(int server, short events, struct pollfd *fds)
{
    long long now = nowMs();
    for (int i = 0; i < SERVER_CLIENTS; i++) {
        Client *c = &clients[i];
        if (c->fd < 0) {
            continue;
        }
        short ev = fds[i].revents;
        if (now >= c->deadline || ev & (POLLERR | POLLNVAL)) {
            drop(c);
            continue;
        }
        if (c->out && ev & (POLLOUT | POLLHUP)) {
            size_t left = c->outLength - c->sent;
            if (left > 65536) {
                left = 65536;
            }
            ssize_t n = send(c->fd, c->out + c->sent, left, MSG_NOSIGNAL);
            if (n > 0) {
                c->sent += (size_t)n;
            } else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                drop(c);
                continue;
            }
            if (c->sent == c->outLength) {
                int stop = c->exitAfter;
                drop(c);
                if (stop) {
                    return 0;
                }
            }
        } else if (!c->out && ev & (POLLIN | POLLHUP)) {
            receive(c);
        }
    }
    if (events & POLLIN) {
        for (int j = 0; j < SERVER_CLIENTS; j++) {
            int fd = accept4(server, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
            if (fd < 0) {
                break;
            }
            int i;
            for (i = 0; i < SERVER_CLIENTS; i++) {
                if (clients[i].fd < 0) {
                    break;
                }
            }
            if (i == SERVER_CLIENTS) {
                close(fd);
                break;
            }
            clients[i] = (Client){.fd = fd, .deadline = now + TIMEOUT_MS};
        }
    }
    return 1;
}

void closeServer(int fd)
{
    if (initialized) {
        for (int i = 0; i < SERVER_CLIENTS; i++) {
            drop(&clients[i]);
        }
    }
    close(fd);
    unlink(address.sun_path);
    releaseLock();
}
