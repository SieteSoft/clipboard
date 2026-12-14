# SieteSoft Clipboard

[Español](README.es.md)

A lightweight, open-source clipboard history manager for Linux (X11), written in C with GTK4.

**Version:** 1.0.0 · **License:** GPL-2.0-only

## Features

- Session clipboard history stored in memory: up to 100 entries and a 10 MiB text budget, with a 1 MiB limit per captured text.
- Restore previous text copies, search history, save selected entries and manage favorites.
- Persistent storage of explicitly saved copies using SQLite.
- Independent background daemon, graphical interface and command-line client.
- Pause and resume capture, GNOME keyboard shortcut and configurable session autostart.
- English and Spanish interface, with automatic language selection and English fallback.

## Requirements and build

Developed and built on Ubuntu 24.04 with X11. Native Wayland clipboard capture is not supported in this version. GNOME is required for the built-in global shortcut configuration.

On Ubuntu, install the build dependencies:

```sh
sudo apt update
sudo apt install build-essential pkg-config gettext libx11-dev libxfixes-dev libgtk-4-dev libsqlite3-dev
```

Clone and build:

```sh
git clone https://github.com/SieteSoft/clipboard.git
cd clipboard
make
```

## Usage

From the project directory, within your graphical X11 session, run:

```sh
./clipboardd &
./clipboard
```

Keep the daemon running to capture clipboard changes. Use Settings to configure the shortcut and autostart. Keep the executables and generated `locale/` directory together; this Makefile builds locally and does not install system-wide.

The command-line client supports:

```sh
./clipboardctl status
./clipboardctl list
./clipboardctl get 1
./clipboardctl pause
./clipboardctl resume
./clipboardctl clear
./clipboardctl exit
```

`clear` clears the temporary history; `exit` stops the daemon. To remove generated build files, run `make clean`.

## Privacy and limitations

Temporary history is held in memory and is lost when the daemon stops. Explicitly saved copies and favorites persist in the local SQLite database (normally `~/.local/share/sietesoft/clipboard/clipboard.db`). The database is not encrypted. Clipboard text may contain passwords or other sensitive information; pause capture when appropriate. Memory may be swapped to disk, and deleting entries does not guarantee secure erasure. This is not a password manager.

## Author and license

Copyright (C) 2026 Pablo Rodríguez (Elyon).

Contact: elyon@sietesoft.com · Website: https://sietesoft.com

Distributed under the GNU General Public License, version 2 only. See [LICENSE](LICENSE) for the full terms. This software is provided without warranty, to the extent permitted by applicable law.

Bug reports and contributions are welcome through the repository's Issues and Pull Requests. Please do not include sensitive clipboard contents in reports.
