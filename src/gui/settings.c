// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: settings.c
 * Description: GNOME shortcuts, autostart, capture and language settings.
 *
 * Website: https://sietesoft.com
 */

#include "version.h"
#include "language.h"
#include "settings.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

/* GNOME shortcut configuration */

#define ROOT "org.gnome.settings-daemon.plugins.media-keys"
#define CHILD ROOT ".custom-keybinding"
#define PATH "/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/sietesoft-clipboard/"
#define KEY "custom-keybindings"

/* GSettings management */

static GSettings *lookup(const char *id, const char *path)
{
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();

    if (!source) {
        return NULL;
    }

    GSettingsSchema *schema = g_settings_schema_source_lookup(source, id, TRUE);

    if (!schema) {
        return NULL;
    }

    GSettings *settings = g_settings_new_full(schema, NULL, path);

    g_settings_schema_unref(schema);

    return settings;
}

/* Global shortcut management */

static gboolean shortcutConflict(const char *path, guint key, GdkModifierType mods)
{
    GSettings *other = lookup(CHILD, path);

    if (!other) {
        return FALSE;
    }

    char *value = g_settings_get_string(other, "binding");

    guint k = 0;
    GdkModifierType m = 0;

    gboolean conflict = gtk_accelerator_parse(value, &k, &m) && k == key && m == mods;

    g_free(value);
    g_object_unref(other);

    return conflict;
}

static const char *registerShortcut(GSettings *child, guint key, GdkModifierType mods)
{
    char *exe = g_file_read_link("/proc/self/exe", NULL);

    if (!exe) {
        return _("Executable not found");
    }

    char *command = g_shell_quote(exe);
    char *canonical = gtk_accelerator_name(key, mods);

    gboolean ok = g_settings_set_string(child, "name", "SieteSoft Portapapeles") &&
                  g_settings_set_string(child, "command", command) &&
                  g_settings_set_string(child, "binding", canonical);

    g_free(exe);
    g_free(command);
    g_free(canonical);

    return ok ? NULL : _("Could not change shortcut");
}

/* Update custom shortcuts without modifying unrelated entries. */

static const char *updateShortcut(GSettings *root, GSettings *child, gboolean enable,
                                  const char *binding)
{
    if (!root || !child) {
        return _("GNOME schemas unavailable");
    }

    guint key = 0;
    GdkModifierType mods = 0;

    if (enable && (!gtk_accelerator_parse(binding, &key, &mods) ||
                   !gtk_accelerator_valid(key, mods) || !mods)) {

        return _("Invalid combination. Example: <Control><Alt>v");
    }

    char **paths = g_settings_get_strv(root, KEY);

    GPtrArray *updated = g_ptr_array_new();

    const char *error = NULL;

    for (guint i = 0; paths[i]; i++) {

        // Exclude our own shortcut from the existing list.
        if (!g_strcmp0(paths[i], PATH)) {
            continue;
        }

        g_ptr_array_add(updated, paths[i]);

        if (enable && shortcutConflict(paths[i], key, mods)) {
            error = _("Shortcut already used by another custom shortcut");

            break;
        }
    }

    if (!error && enable) {
        error = registerShortcut(child, key, mods);

        if (!error) {
            g_ptr_array_add(updated, (gpointer)PATH);
        }
    }

    if (!error) {
        g_ptr_array_add(updated, NULL);

        if (g_settings_set_strv(root, KEY, (const gchar *const *)updated->pdata)) {

            g_settings_sync();

        } else {
            error = _("Could not change shortcut");
        }
    }

    g_ptr_array_unref(updated);
    g_strfreev(paths);

    if (error) {
        return error;
    }

    return enable ? _("Shortcut registered") : _("Shortcut disabled");
}

static void apply(GtkButton *button, gpointer data)
{
    GtkWidget *window = data;

    GtkEntry *entry = g_object_get_data(G_OBJECT(window), "entry");

    GtkLabel *status = g_object_get_data(G_OBJECT(window), "status");

    gboolean enable = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "enable"));

    GSettings *root = lookup(ROOT, NULL);
    GSettings *child = lookup(CHILD, PATH);

    const char *binding = gtk_editable_get_text(GTK_EDITABLE(entry));

    const char *message = updateShortcut(root, child, enable, binding);

    g_clear_object(&root);
    g_clear_object(&child);

    gtk_label_set_text(status, message);
}

static void loadShortcutSettings(GtkWidget *entry, GtkWidget *status)
{
    GSettings *root = lookup(ROOT, NULL);
    GSettings *child = lookup(CHILD, PATH);

    if (root && child) {
        char **paths = g_settings_get_strv(root, KEY);

        if (g_strv_contains((const gchar *const *)paths, PATH)) {

            char *binding = g_settings_get_string(child, "binding");

            gtk_editable_set_text(GTK_EDITABLE(entry), binding);

            gtk_label_set_text(GTK_LABEL(status), _("Shortcut registered"));

            g_free(binding);
        }

        g_strfreev(paths);

    } else {
        gtk_label_set_text(GTK_LABEL(status), _("GNOME schemas unavailable"));
    }

    g_clear_object(&root);
    g_clear_object(&child);
}

/* Autostart management */

static char *autostartPath(void)
{
    return g_build_filename(g_get_user_config_dir(), "autostart", "sietesoft-clipboard.desktop",
                            NULL);
}

/* Escape the executable path for a desktop entry. */

static GString *quoteDesktopCommand(const char *command)
{
    GString *quoted = g_string_new("\"");

    for (const char *c = command; *c; c++) {

        if (*c == '%') {
            g_string_append_c(quoted, '%');
        }

        if (*c == '\\' || *c == '"' || *c == '$' || *c == '`') {

            g_string_append_c(quoted, '\\');
        }

        g_string_append_c(quoted, *c);
    }

    g_string_append_c(quoted, '"');

    return quoted;
}

static gboolean writeAutostartFile(const char *path, const char *daemon)
{
    GString *quoted = quoteDesktopCommand(daemon);

    GKeyFile *file = g_key_file_new();

    g_key_file_set_string(file, "Desktop Entry", "Type", "Application");

    g_key_file_set_string(file, "Desktop Entry", "Name", "SieteSoft Portapapeles");

    g_key_file_set_string(file, "Desktop Entry", "Exec", quoted->str);

    g_key_file_set_boolean(file, "Desktop Entry", "Terminal", FALSE);

    g_key_file_set_boolean(file, "Desktop Entry", "X-GNOME-Autostart-enabled", TRUE);

    gboolean ok = g_key_file_save_to_file(file, path, NULL);

    g_key_file_unref(file);
    g_string_free(quoted, TRUE);

    return ok;
}

static gboolean enableAutostart(const char *path)
{
    char *exe = g_file_read_link("/proc/self/exe", NULL);

    if (!exe) {
        return FALSE;
    }

    char *dir = g_path_get_dirname(exe);

    char *daemon = g_build_filename(dir, "clipboardd", NULL);

    char *parent = g_path_get_dirname(path);

    gboolean ok = FALSE;

    if (g_file_test(daemon, G_FILE_TEST_IS_EXECUTABLE) && g_mkdir_with_parents(parent, 0700) == 0) {

        ok = writeAutostartFile(path, daemon);
    }

    g_free(parent);
    g_free(daemon);
    g_free(dir);
    g_free(exe);

    return ok;
}

static gboolean disableAutostart(const char *path)
{
    return g_unlink(path) == 0 || errno == ENOENT;
}

static void changeAutostart(GtkButton *button, gpointer data)
{
    GtkLabel *status = data;

    gboolean enable = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "enable"));

    char *path = autostartPath();

    gboolean ok;

    if (enable) {
        ok = enableAutostart(path);
    } else {
        ok = disableAutostart(path);
    }

    const char *message;

    if (!ok) {
        message = _("Could not change autostart");
    } else if (enable) {
        message = _("Autostart enabled");
    } else {
        message = _("Autostart disabled");
    }

    gtk_label_set_text(status, message);

    g_free(path);
}

/* Daemon capture management */

static const char *captureMessage(const char *output, const char *command)
{
    if (!g_strcmp0(output, "PAUSED\n") ||
        (!g_strcmp0(output, "OK\n") && !strcmp(command, "pause"))) {

        return _("Capture paused");
    }

    if (!g_strcmp0(output, "ACTIVE\n") ||
        (!g_strcmp0(output, "OK\n") && !strcmp(command, "resume"))) {

        return _("Capture active");
    }

    return _("Daemon unavailable");
}

static void captureCommand(GtkButton *button, gpointer data)
{
    GtkLabel *status = data;

    const char *command = g_object_get_data(G_OBJECT(button), "command");

    char *exe = g_file_read_link("/proc/self/exe", NULL);

    if (!exe) {
        gtk_label_set_text(status, _("Executable not found"));

        return;
    }

    char *dir = g_path_get_dirname(exe);

    char *ctl = g_build_filename(dir, "clipboardctl", NULL);

    char *args[] = {ctl, (char *)command, NULL};

    char *output = NULL;
    int code = 0;

    gboolean ok = g_spawn_sync(NULL, args, NULL, 0, NULL, NULL, &output, NULL, &code, NULL);

    const char *message = _("Daemon unavailable");

    if (ok && g_spawn_check_wait_status(code, NULL)) {
        message = captureMessage(output, command);
    }

    gtk_label_set_text(status, message);

    g_free(output);
    g_free(ctl);
    g_free(dir);
    g_free(exe);
}

/* Language management */

static void applyLanguage(GtkButton *button, gpointer data)
{
    GtkDropDown *dropdown = data;

    GtkLabel *status = g_object_get_data(G_OBJECT(button), "language-status");

    const char *choices[] = {"auto", "es", "en"};

    guint selected = gtk_drop_down_get_selected(dropdown);

    if (selected >= G_N_ELEMENTS(choices)) {
        return;
    }

    // The next application process loads the selected catalog.
    gboolean ok = saveLanguage(choices[selected]);

    gtk_label_set_text(status, ok ? _("Reopen the application to apply the language.")
                                  : _("Could not save language."));
}

static guint getLanguageIndex(void)
{
    const char *choice = configuredLanguage();

    if (!strcmp(choice, "es")) {
        return 1;
    }

    if (!strcmp(choice, "en")) {
        return 2;
    }

    return 0;
}

/* Interface construction helpers */

static GtkWidget *createSettingsContainer(GtkWidget *window)
{
    GtkWidget *scroll = gtk_scrolled_window_new();

    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);

    gtk_window_set_child(GTK_WINDOW(window), scroll);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);

    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);
    gtk_widget_set_margin_start(box, 12);
    gtk_widget_set_margin_end(box, 12);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);

    return box;
}

static GtkWidget *createSettingsBar(GtkBox *box)
{
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);

    gtk_box_append(box, bar);

    return bar;
}

static GtkWidget *createSettingsButton(GtkWidget *container, const char *label, GCallback callback,
                                       gpointer data)
{
    GtkWidget *button = gtk_button_new_with_label(label);

    gtk_box_append(GTK_BOX(container), button);

    g_signal_connect(button, "clicked", callback, data);

    return button;
}

static GtkWidget *createStatusLabel(const char *message)
{
    GtkWidget *label = gtk_label_new(message);

    gtk_label_set_wrap(GTK_LABEL(label), TRUE);

    return label;
}

static void appendSeparator(GtkBox *box)
{
    GtkWidget *separator = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);

    gtk_box_append(box, separator);
}

/* Global shortcut section */

static void appendShortcutSettings(GtkBox *box, GtkWidget *window)
{
    gtk_box_append(box, gtk_label_new(_("Global shortcut (GNOME)")));

    GtkWidget *entry = gtk_entry_new();

    gtk_editable_set_text(GTK_EDITABLE(entry), "<Control><Alt>v");

    gtk_widget_set_hexpand(entry, TRUE);

    GtkWidget *status = createStatusLabel(_("Shortcut disabled"));

    g_object_set_data(G_OBJECT(window), "entry", entry);

    g_object_set_data(G_OBJECT(window), "status", status);

    loadShortcutSettings(entry, status);

    GtkWidget *bar = createSettingsBar(box);

    gtk_box_append(GTK_BOX(bar), entry);

    GtkWidget *button = createSettingsButton(bar, _("Enable / change"), G_CALLBACK(apply), window);

    g_object_set_data(G_OBJECT(button), "enable", GINT_TO_POINTER(1));

    createSettingsButton(bar, _("Disable"), G_CALLBACK(apply), window);

    gtk_box_append(box, status);
}

/* Autostart section */

static void appendAutostartSettings(GtkBox *box)
{
    appendSeparator(box);

    char *path = autostartPath();

    gboolean enabled = g_file_test(path, G_FILE_TEST_EXISTS);

    g_free(path);

    GtkWidget *status =
        createStatusLabel(enabled ? _("Autostart enabled") : _("Autostart disabled"));

    GtkWidget *bar = createSettingsBar(box);

    GtkWidget *button =
        createSettingsButton(bar, _("Enable autostart"), G_CALLBACK(changeAutostart), status);

    g_object_set_data(G_OBJECT(button), "enable", GINT_TO_POINTER(1));

    createSettingsButton(bar, _("Disable"), G_CALLBACK(changeAutostart), status);

    gtk_box_append(box, status);
}

/* Capture control section */

static void appendCaptureSettings(GtkBox *box)
{
    appendSeparator(box);

    GtkWidget *status = createStatusLabel(_("Capture status"));

    GtkWidget *bar = createSettingsBar(box);

    const char *labels[] = {_("Pause capture"), _("Resume"), _("Check status")};

    const char *commands[] = {"pause", "resume", "status"};

    for (guint i = 0; i < G_N_ELEMENTS(commands); i++) {

        GtkWidget *button =
            createSettingsButton(bar, labels[i], G_CALLBACK(captureCommand), status);

        g_object_set_data(G_OBJECT(button), "command", (gpointer)commands[i]);
    }

    gtk_box_append(box, status);
}

/* Language selection section */

static void appendLanguageSettings(GtkBox *box)
{
    appendSeparator(box);

    gtk_box_append(box, gtk_label_new(_("Language")));

    const char *labels[] = {_("Automatic (system)"), "Español", "English", NULL};

    GtkWidget *dropdown = gtk_drop_down_new_from_strings(labels);

    gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), getLanguageIndex());

    gtk_widget_set_hexpand(dropdown, TRUE);

    GtkWidget *bar = createSettingsBar(box);

    gtk_box_append(GTK_BOX(bar), dropdown);

    GtkWidget *status = createStatusLabel("");

    GtkWidget *button =
        createSettingsButton(bar, _("Apply language"), G_CALLBACK(applyLanguage), dropdown);

    g_object_set_data(G_OBJECT(button), "language-status", status);

    gtk_box_append(box, status);
}

/* Application information and license notice */

static void showAbout(GtkButton *button, gpointer data)
{
    (void)button;

    GtkWindow *parent = GTK_WINDOW(data);
    const char *authors[] = {
        "Pablo Rodríguez (Elyon) <elyon@sietesoft.com>",
        NULL
    };

    gtk_show_about_dialog(
        parent,
        "program-name", "SieteSoft Clipboard",
        "version", CLIPBOARD_VERSION,
        "copyright", "© 2026 Pablo Rodríguez (Elyon)",
        "authors", authors,
        "website", "https://sietesoft.com",
        "website-label", "SieteSoft",
        "license-type", GTK_LICENSE_GPL_2_0_ONLY,
        "comments", _("Free software distributed without any warranty. "
                      "To the extent permitted by applicable law, the author "
                      "is not liable for damages arising from use, misuse or "
                      "inability to use this software. See sections 11 and 12 "
                      "of the GNU GPL version 2."),
        "modal", TRUE,
        NULL
    );
}

static void appendVersion(GtkBox *box, GtkWindow *window)
{
    char *version = g_strdup_printf(_("Version %s"), CLIPBOARD_VERSION);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *label = gtk_label_new(version);
    GtkWidget *button = gtk_button_new_with_label(_("About"));

    gtk_widget_set_hexpand(label, TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    g_signal_connect(button, "clicked", G_CALLBACK(showAbout), window);

    gtk_box_append(GTK_BOX(row), label);
    gtk_box_append(GTK_BOX(row), button);
    gtk_box_append(box, row);

    g_free(version);
}

/* Settings window */

void openSettings(GtkWindow *parent)
{
    GtkApplication *app = gtk_window_get_application(parent);

    GtkWidget *window = gtk_application_window_new(app);

    gtk_window_set_title(GTK_WINDOW(window), _("Settings - SieteSoft"));

    gtk_window_set_default_size(GTK_WINDOW(window), 620, 420);

    gtk_window_set_transient_for(GTK_WINDOW(window), parent);

    gtk_window_set_modal(GTK_WINDOW(window), TRUE);

    gtk_window_set_destroy_with_parent(GTK_WINDOW(window), TRUE);

    GtkWidget *box = createSettingsContainer(window);

    appendShortcutSettings(GTK_BOX(box), window);
    appendAutostartSettings(GTK_BOX(box));
    appendCaptureSettings(GTK_BOX(box));
    appendLanguageSettings(GTK_BOX(box));
    appendVersion(GTK_BOX(box), GTK_WINDOW(window));

    gtk_window_present(GTK_WINDOW(window));
}
