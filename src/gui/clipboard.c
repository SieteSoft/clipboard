// SPDX-License-Identifier: GPL-2.0-only
/*
 * SieteSoft Clipboard
 *
 * Copyright (C) 2026 Pablo Rodríguez (Elyon)
 * Contact: elyon@sietesoft.com
 *
 * File: clipboard.c
 * Description: GTK4 clipboard history and saved entries interface.
 *
 * Website: https://sietesoft.com
 */

#include "language.h"
#include "settings.h"
#include "gui_client.h"
#include "gui_storage.h"

#include <gtk/gtk.h>
#include <string.h>
#include <signal.h>

/* Interface state */

static GtkListBox *list;
static GtkLabel *status;
static GtkNotebook *tabs;
static GtkSearchEntry *search;

static GtkWidget *saveButton;
static GtkWidget *favoriteButton;
static GtkWidget *deleteButton;
static GtkWidget *clearButton;

static int page;
static guint refreshTimer;

/* Forward declarations */

static void refresh(void);

/* Clipboard entries */

static void appendEntry(Entry *e)
{
    char *valid = g_utf8_make_valid(e->text, -1);

    char *preview = g_utf8_substring(valid, 0, MIN(g_utf8_strlen(valid, -1), 180));

    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *label = gtk_label_new(preview);

    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);

    gtk_widget_set_margin_top(label, 8);
    gtk_widget_set_margin_bottom(label, 8);

    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), label);

    g_object_set_data_full(G_OBJECT(row), "entry", e, freeEntry);

    gtk_list_box_append(list, row);

    g_free(preview);
    g_free(valid);
}

/* Search */

static gboolean filterRow(GtkListBoxRow *row, gpointer data)
{
    (void)data;

    Entry *e = g_object_get_data(G_OBJECT(row), "entry");

    const char *query = gtk_editable_get_text(GTK_EDITABLE(search));

    if (!*query) {
        return TRUE;
    }

    char *valid = g_utf8_make_valid(e->text, -1);
    char *hay = g_utf8_casefold(valid, -1);
    char *needle = g_utf8_casefold(query, -1);

    gboolean found = strstr(hay, needle) != NULL;

    g_free(valid);
    g_free(hay);
    g_free(needle);

    return found;
}

static void onSearch(GtkSearchEntry *entry, gpointer data)
{
    (void)entry;
    (void)data;

    gtk_list_box_invalidate_filter(list);
}

/* List management */

static void clearList(void)
{
    GtkWidget *child;

    while ((child = gtk_widget_get_first_child(GTK_WIDGET(list)))) {
        gtk_list_box_remove(list, child);
    }
}

static gboolean listChanged(GPtrArray *entries)
{
    GtkWidget *child = gtk_widget_get_first_child(GTK_WIDGET(list));

    guint i = 0;

    while (child && i < entries->len) {
        Entry *current = g_object_get_data(G_OBJECT(child), "entry");

        Entry *incoming = g_ptr_array_index(entries, i);

        if (!sameEntry(current, incoming)) {
            break;
        }

        child = gtk_widget_get_next_sibling(child);
        i++;
    }

    return child != NULL || i != entries->len;
}

static void rebuildList(GPtrArray *entries)
{
    GtkListBoxRow *selected = gtk_list_box_get_selected_row(list);

    Entry *old = selected ? g_object_get_data(G_OBJECT(selected), "entry") : NULL;

    char *text = old ? g_memdup2(old->text, old->length + 1) : NULL;

    size_t length = old ? old->length : 0;
    sqlite3_int64 id = old ? old->id : 0;

    clearList();

    for (guint i = 0; i < entries->len; i++) {
        Entry *e = g_ptr_array_index(entries, i);

        appendEntry(e);

        // Preserve the selected entry when possible.
        if (text && e->id == id && e->length == length && !memcmp(text, e->text, length)) {

            GtkListBoxRow *row = gtk_list_box_get_row_at_index(list, (int)i);

            if (gtk_widget_get_visible(GTK_WIDGET(row))) {
                gtk_list_box_select_row(list, row);
            }
        }
    }

    // Ownership of the entries has been transferred to the rows.
    g_ptr_array_set_free_func(entries, NULL);

    g_free(text);
}

static void refresh(void)
{
    GPtrArray *entries = g_ptr_array_new_with_free_func(freeEntry);

    char *message = page ? loadSaved(entries, page == 2) : loadHistory(entries);

    gtk_label_set_text(status, message);

    g_free(message);

    if (listChanged(entries)) {
        rebuildList(entries);
    }

    g_ptr_array_unref(entries);
}

/* Automatic refresh */

static gboolean onTimer(gpointer data)
{
    (void)data;

    if (!page) {
        refresh();
    }

    return G_SOURCE_CONTINUE;
}

static gboolean onClose(GtkWindow *win, gpointer data)
{
    (void)win;
    (void)data;

    if (refreshTimer) {
        g_source_remove(refreshTimer);
        refreshTimer = 0;
    }

    return FALSE;
}

/* Clipboard restoration */

static gboolean restore(GtkListBoxRow *row)
{
    if (!row) {
        gtk_label_set_text(status, _("Select a copy"));

        return FALSE;
    }

    Entry *e = g_object_get_data(G_OBJECT(row), "entry");

    ClientResult result = restoreEntry(e, page != 0);

    if (result == CLIENT_UNAVAILABLE) {
        gtk_label_set_text(status, _("Daemon unavailable"));

        return FALSE;
    }

    gboolean ok = result == CLIENT_OK;

    if (ok) {
        gtk_label_set_text(status, _("Copy restored"));
    } else {
        refresh();

        gtk_label_set_text(status,
                           _("Not restored: history changed or an error occurred. Select again."));
    }

    return ok;
}

/* Interface callbacks */

static void onRefresh(GtkButton *button, gpointer data)
{
    (void)button;
    (void)data;

    refresh();
}

static void onRestore(GtkButton *button, gpointer data)
{
    (void)button;
    (void)data;

    restore(gtk_list_box_get_selected_row(list));
}

static void onActivateRow(GtkListBox *box, GtkListBoxRow *row, gpointer data)
{
    (void)data;

    if (restore(row)) {
        GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(box));

        gtk_window_close(GTK_WINDOW(root));
    }
}

static void onClear(GtkButton *button, gpointer data)
{
    (void)button;
    (void)data;

    ClientResult result = clearHistory();

    if (result == CLIENT_OK) {
        refresh();
    } else {
        gtk_label_set_text(status, result == CLIENT_UNAVAILABLE ? _("Daemon unavailable")
                                                                : _("Could not clear history"));
    }
}

static void onStorage(GtkButton *button, gpointer data)
{
    (void)data;

    GtkListBoxRow *row = gtk_list_box_get_selected_row(list);

    if (!row || !storageAvailable()) {
        gtk_label_set_text(status, _("Select a copy (SQLite must be available)"));

        return;
    }

    Entry *entry = g_object_get_data(G_OBJECT(row), "entry");

    StorageAction action;

    if (GTK_WIDGET(button) == saveButton) {
        action = STORAGE_SAVE;
    } else if (GTK_WIDGET(button) == favoriteButton) {
        action = STORAGE_FAVORITE;
    } else {
        action = STORAGE_DELETE;
    }

    if (changeStorage(entry, action, page != 0)) {
        if (page) {
            refresh();
        }

        gtk_label_set_text(status, _("Operation completed"));
    } else {
        gtk_label_set_text(status, _("Could not save changes"));
    }
}

static void onTab(GtkNotebook *notebook, GtkWidget *child, guint index, gpointer data)
{
    (void)notebook;
    (void)child;
    (void)data;

    page = (int)index;

    gtk_widget_set_visible(saveButton, !page);
    gtk_widget_set_visible(clearButton, !page);
    gtk_widget_set_visible(deleteButton, page != 0);

    gtk_button_set_label(GTK_BUTTON(favoriteButton),
                         page ? _("Toggle favorite") : _("Save favorite"));

    refresh();
}

static void onSettings(GtkButton *button, gpointer data)
{
    (void)button;

    openSettings(GTK_WINDOW(data));
}

/* Interface construction */

static GtkWidget *createContainer(GtkWidget *window)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);

    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);
    gtk_widget_set_margin_start(box, 12);
    gtk_widget_set_margin_end(box, 12);

    gtk_window_set_child(GTK_WINDOW(window), box);

    return box;
}

static void createTabs(GtkWidget *box)
{
    tabs = GTK_NOTEBOOK(gtk_notebook_new());

    gtk_box_append(GTK_BOX(box), GTK_WIDGET(tabs));

    const char *names[] = {_("History"), _("Saved"), _("Favorites")};

    for (int i = 0; i < 3; i++) {
        GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

        GtkWidget *label = gtk_label_new(names[i]);

        gtk_notebook_append_page(tabs, content, label);
    }
}

static void createSearch(GtkWidget *box)
{
    search = GTK_SEARCH_ENTRY(gtk_search_entry_new());

    gtk_box_append(GTK_BOX(box), GTK_WIDGET(search));
}

static void createList(GtkWidget *box)
{
    GtkWidget *scroll = gtk_scrolled_window_new();

    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(box), scroll);

    list = GTK_LIST_BOX(gtk_list_box_new());

    gtk_list_box_set_activate_on_single_click(list, FALSE);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), GTK_WIDGET(list));

    gtk_list_box_set_filter_func(list, filterRow, NULL, NULL);

    g_signal_connect(list, "row-activated", G_CALLBACK(onActivateRow), NULL);

    g_signal_connect(search, "search-changed", G_CALLBACK(onSearch), NULL);
}

static GtkWidget *createButton(GtkWidget *container, const char *label, GCallback callback,
                               gpointer data)
{
    GtkWidget *button = gtk_button_new_with_label(label);

    gtk_box_append(GTK_BOX(container), button);

    g_signal_connect(button, "clicked", callback, data);

    return button;
}

static void createToolbar(GtkWidget *box)
{
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);

    gtk_box_append(GTK_BOX(box), bar);

    createButton(bar, _("Refresh"), G_CALLBACK(onRefresh), NULL);

    createButton(bar, _("Restore"), G_CALLBACK(onRestore), NULL);

    clearButton = createButton(bar, _("Clear history"), G_CALLBACK(onClear), NULL);

    saveButton = createButton(bar, _("Save"), G_CALLBACK(onStorage), NULL);

    favoriteButton = createButton(bar, _("Save favorite"), G_CALLBACK(onStorage), NULL);

    deleteButton = createButton(bar, _("Delete saved copy"), G_CALLBACK(onStorage), NULL);

    gtk_widget_set_visible(deleteButton, FALSE);
}

static void createStatus(GtkWidget *box)
{
    status = GTK_LABEL(gtk_label_new(""));

    gtk_label_set_wrap(status, TRUE);

    gtk_box_append(GTK_BOX(box), GTK_WIDGET(status));
}

/* Application lifecycle */

static void activate(GtkApplication *app, gpointer data)
{
    (void)data;

    GtkWindow *existing = gtk_application_get_active_window(app);

    if (existing) {
        gtk_window_present(existing);

        refresh();

        return;
    }

    GtkWidget *window = gtk_application_window_new(app);

    gtk_window_set_title(GTK_WINDOW(window), _("SieteSoft - Clipboard"));

    gtk_window_set_default_size(GTK_WINDOW(window), 620, 420);

    GtkWidget *box = createContainer(window);

    createTabs(box);
    createSearch(box);
    createList(box);
    createToolbar(box);

    createButton(box, _("Settings"), G_CALLBACK(onSettings), window);

    createStatus(box);

    page = 0;

    g_signal_connect(tabs, "switch-page", G_CALLBACK(onTab), NULL);

    refresh();

    refreshTimer = g_timeout_add_seconds(2, onTimer, NULL);

    g_signal_connect(window, "close-request", G_CALLBACK(onClose), NULL);

    gtk_window_present(GTK_WINDOW(window));
}

/* Application entry point */

int main(int argc, char **argv)
{
    initializeLanguage();

    // Prevent termination when the daemon closes a socket unexpectedly.
    signal(SIGPIPE, SIG_IGN);

    openStorage();

    GtkApplication *app =
        gtk_application_new("com.sietesoft.clipboard", G_APPLICATION_DEFAULT_FLAGS);

    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);

    int result = g_application_run(G_APPLICATION(app), argc, argv);

    g_object_unref(app);

    closeStorage();

    return result;
}
