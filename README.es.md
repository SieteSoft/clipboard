# SieteSoft Clipboard

[English](README.md)

Gestor ligero de historial del portapapeles, de código abierto para Linux (X11), desarrollado en C con GTK4.

**Versión:** 1.0.0 · **Licencia:** GPL-2.0-only

## Características

- Historial de sesión en memoria: hasta 100 entradas y 10 MiB de texto, con un límite de 1 MiB por texto capturado.
- Restauración de copias anteriores, búsqueda en el historial, guardado de copias seleccionadas y gestión de favoritos.
- Almacenamiento persistente de las copias guardadas expresamente mediante SQLite.
- Daemon en segundo plano, interfaz gráfica y cliente de consola independientes.
- Pausa y reanudación de la captura, atajo de teclado en GNOME e inicio automático configurable.
- Interfaz en español e inglés, con selección automática de idioma e inglés como alternativa.

## Requisitos y compilación

Desarrollado y compilado en Ubuntu 24.04 con X11. Esta versión no admite la captura nativa del portapapeles en Wayland. La configuración integrada del atajo global requiere GNOME.

En Ubuntu, instala las dependencias de compilación:

```sh
sudo apt update
sudo apt install build-essential pkg-config gettext libx11-dev libxfixes-dev libgtk-4-dev libsqlite3-dev
```

Clona y compila:

```sh
git clone https://github.com/SieteSoft/clipboard.git
cd clipboard
make
```

## Uso

Desde el directorio del proyecto, dentro de tu sesión gráfica X11, ejecuta:

```sh
./clipboardd &
./clipboard
```

Mantén el daemon en ejecución para capturar los cambios del portapapeles. Utiliza Configuración para establecer el atajo y el inicio automático. Conserva los ejecutables junto al directorio generado `locale/`; este Makefile compila localmente y no instala el programa en el sistema.

El cliente de consola admite:

```sh
./clipboardctl status
./clipboardctl list
./clipboardctl get 1
./clipboardctl pause
./clipboardctl resume
./clipboardctl clear
./clipboardctl exit
```

`clear` limpia el historial temporal; `exit` detiene el daemon. Para eliminar los archivos generados durante la compilación, ejecuta `make clean`.

## Privacidad y limitaciones

El historial temporal se mantiene en memoria y se pierde al detener el daemon. Las copias guardadas expresamente y los favoritos permanecen en la base de datos SQLite local (normalmente `~/.local/share/sietesoft/clipboard/clipboard.db`). La base de datos no está cifrada. El portapapeles puede contener contraseñas u otra información sensible; pausa la captura cuando corresponda. La memoria puede pasar al espacio de intercambio y eliminar entradas no garantiza su borrado seguro. Esta aplicación no es un gestor de contraseñas.

## Autor y licencia

Copyright (C) 2026 Pablo Rodríguez (Elyon).

Contacto: elyon@sietesoft.com · Web: https://sietesoft.com

Distribuido bajo la Licencia Pública General de GNU, exclusivamente en su versión 2. Consulta [LICENSE](LICENSE) para conocer los términos completos. Este software se proporciona sin garantía, en la medida permitida por la legislación aplicable.

Se agradecen los informes de errores y las contribuciones mediante Issues y Pull Requests del repositorio. No incluyas contenido sensible del portapapeles en los informes.
