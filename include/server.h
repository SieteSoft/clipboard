// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: server.h
 * Description: Public interface: private Unix socket server and request processing.
 *
 * Website: https://sietesoft.com
 */

#ifndef SERVER_H
#define SERVER_H
#include <poll.h>
#define SERVER_CLIENTS 8
int openServer(void);
void prepareClients(struct pollfd *fds);
int processClients(int server, short events, struct pollfd *fds);
void closeServer(int fd);
#endif
