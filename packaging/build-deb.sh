#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
version=$(sed -n 's/^#define CLIPBOARD_VERSION "\([^"]*\)"$/\1/p' include/version.h)
[[ -n "$version" ]]
dpkg --validate-version "$version"
arch=$(dpkg --print-architecture)
name=sietesoft-clipboard
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
make clean
make
mkdir -p "$root/debian"
cat > "$root/debian/control" <<CONTROL
Source: $name
Section: utils
Priority: optional
Maintainer: Pablo Rodríguez (Elyon) <elyon@sietesoft.com>

Package: $name
Architecture: any
Description: Clipboard manager for Linux X11
CONTROL
deps=$(cd "$root"; dpkg-shlibdeps -O -e"$OLDPWD/clipboard" -e"$OLDPWD/clipboardd" -e"$OLDPWD/clipboardctl")
deps=${deps#shlibs:Depends=}
[[ -n "$deps" ]]
pkg="$root/package"
install -d "$pkg/DEBIAN" "$pkg/usr/bin" "$pkg/usr/share/doc/$name" "$pkg/usr/share/applications"
install -m 755 clipboard clipboardd clipboardctl "$pkg/usr/bin/"
for lang in es en; do
    install -Dm644 "locale/$lang/LC_MESSAGES/$name.mo" "$pkg/usr/share/locale/$lang/LC_MESSAGES/$name.mo"
done
install -m 644 packaging/sietesoft-clipboard.desktop "$pkg/usr/share/applications/"
install -m 644 packaging/copyright LICENSE README.md README.es.md "$pkg/usr/share/doc/$name/"
size=$(du -sk "$pkg" | cut -f1)
cat > "$pkg/DEBIAN/control" <<CONTROL
Package: $name
Version: $version
Architecture: $arch
Section: utils
Priority: optional
Maintainer: Pablo Rodríguez (Elyon) <elyon@sietesoft.com>
Installed-Size: $size
Depends: $deps
Homepage: https://sietesoft.com
Description: Lightweight clipboard manager for Linux X11
 Text clipboard history with a native GTK4 interface, optional saved
 entries and favorites, and a separate background daemon.
CONTROL
output="${name}_${version}_${arch}.deb"
dpkg-deb --root-owner-group --build "$pkg" "$output"
printf '\nPackage created: %s\n' "$output"
