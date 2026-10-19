/* Public GTK2 lifecycle contract for the DicUT-only preload bridge.
 * Synthetic application plus explicitly mocked worker acknowledgements;
 * genuine product acceptance is a separate test. */
#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include "dicut_close_mock.h"

static GtkWidget *main_window;
static GtkWidget *dialog_window;
static const char *mode;
static int destroyed;
static int delete_seen;
static int result;
static int timer_finished;
static int nested_finished;
static int button_mode;
static int button_async;
static int unnotified;
static int use_mock;
static int destroy_in_hide;
static GtkWidget *exit_button;

static int expects_close(void)
{ return !unnotified && !mock_reject_close && !mock_wrong_close && !mock_create_only &&
         !mock_wrong_token && !mock_with_string &&
         !destroy_in_hide &&
         (!strcmp(mode, "main") || !strcmp(mode, "late-main")); }

static int reenters(void)
{ return !strcmp(mode, "reenter") || !strcmp(mode, "nested-then-reenter"); }

static gboolean hide_on_delete(GtkWidget *widget, GdkEvent *event, gpointer data)
{
    (void)event;
    if (data) delete_seen = 1;
    if (strcmp(mode, "refuse-close") && strcmp(mode, "refuse-then-hide"))
        gtk_widget_hide(widget);
    if (!strcmp(mode, "nested-unwind") && gtk_main_level() == 2) {
        nested_finished = 1;
        gtk_main_quit(); /* Product itself returns from its nested modal loop. */
    }
    if (reenters()) gtk_main_quit();
    return TRUE; /* Resident-tool behaviour: the normal GTK default never runs. */
}

static void main_destroyed(GtkWidget *widget, gpointer data)
{
    (void)widget; (void)data;
    destroyed = 1;
    if (destroy_in_hide) return;
    /* The application's post-main cleanup owns destruction. A bridge must not
     * destroy its widget tree first and leave application pointers dangling. */
    result = 8;
    if (gtk_main_level()) gtk_main_quit();
}

static void destroy_on_hide(GtkWidget *widget, gpointer data)
{
    (void)data;
    gtk_widget_destroy(widget);
}

static gboolean emit_delete(gpointer data)
{
    GtkWidget *widget = data;
    if (button_mode) {
        g_object_set_data(G_OBJECT(exit_button), "close-target", widget);
        g_signal_emit_by_name(exit_button, "clicked");
        return FALSE;
    }
    GdkEvent event;
    memset(&event, 0, sizeof(event));
    event.type = GDK_DELETE;
    event.any.window = gtk_widget_get_window(widget);
    gboolean handled = FALSE;
    g_signal_emit_by_name(widget, "delete-event", &event, &handled);
    return FALSE;
}

/* The product's own Exit action hides its window without delete-event. */
static gboolean direct_hide(gpointer data)
{
    GtkWidget *target = data;
    gtk_widget_hide(target);
    if (use_mock && !unnotified) {
        int rc = mock_close_notify();
        if (rc) mock_error = rc;
    }
    if (!strcmp(mode, "nested-unwind") && gtk_main_level() == 2) {
        nested_finished = 1;
        gtk_main_quit();
    }
    if (reenters()) gtk_main_quit();
    return FALSE;
}

static void exit_clicked(GtkButton *button, gpointer data)
{
    (void)data;
    GtkWidget *target = g_object_get_data(G_OBJECT(button), "close-target");
    if (button_async) g_timeout_add(30, direct_hide, target);
    else direct_hide(target);
}

static gboolean notify_without_hide(gpointer data)
{
    (void)data;
    int rc = mock_close_notify();
    if (rc) mock_error = rc;
    return FALSE;
}

static gboolean hide_startup(gpointer data)
{ (void)data; gtk_widget_hide(main_window); return FALSE; }
static gboolean show_startup(gpointer data)
{ (void)data; gtk_widget_show(main_window); return FALSE; }

static gboolean finish_nested(gpointer data)
{ (void)data; nested_finished = 1; gtk_main_quit(); return FALSE; }

static gboolean start_nested(gpointer data)
{
    (void)data;
    if (strcmp(mode, "nested-then-reenter")) g_timeout_add(50, emit_delete, main_window);
    guint fallback = g_timeout_add(200, finish_nested, NULL);
    gtk_main();
    if (!strcmp(mode, "nested-unwind")) g_source_remove(fallback);
    if (!nested_finished) result = 13;
    return FALSE;
}

static gboolean finish(gpointer data)
{
    (void)data;
    timer_finished = 1;
    if (expects_close()) result = 7;
    if ((!strcmp(mode, "modal") || !strcmp(mode, "late-modal") || !strcmp(mode, "startup")) &&
        (!gtk_widget_get_visible(main_window) || destroyed)) result = 8;
    gtk_main_quit();
    return FALSE;
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    mode = argv[1];
    if (!strncmp(mode, "button-", 7)) {
        button_mode = 1;
        mode += 7;
        if (!strncmp(mode, "destroy-in-hide-", 16)) {
            destroy_in_hide = 1;
            mode += 16;
        }
        if (!strncmp(mode, "rejected-", 9)) {
            mock_reject_close = 1;
            mode += 9;
        } else if (!strncmp(mode, "wrong-close-", 12)) {
            mock_wrong_close = 1;
            mode += 12;
        } else if (!strncmp(mode, "create-only-", 12)) {
            mock_create_only = 1;
            mode += 12;
        } else if (!strncmp(mode, "wrong-token-", 12)) {
            mock_wrong_token = 1;
            mode += 12;
        } else if (!strncmp(mode, "with-string-", 12)) {
            mock_with_string = 1;
            mode += 12;
        }
        if (!strncmp(mode, "unnotified-", 11)) {
            unnotified = 1;
            mode += 11;
        }
        if (!strncmp(mode, "async-", 6)) {
            button_async = 1;
            mode += 6;
        }
    }
    if (strcmp(mode, "main") && strcmp(mode, "late-main") &&
        strcmp(mode, "late-modal") && strcmp(mode, "other-visible") && strcmp(mode, "modal") &&
        strcmp(mode, "nested") && strcmp(mode, "refuse-close") && strcmp(mode, "popup") &&
        strcmp(mode, "nested-unwind") &&
        strcmp(mode, "reenter") &&
        strcmp(mode, "nested-then-reenter") &&
        strcmp(mode, "refuse-then-hide") &&
        strcmp(mode, "other-visible-then-hide") &&
        strcmp(mode, "startup") && strcmp(mode, "propertyaux") && strcmp(mode, "optout")) return 2;
    if (!gtk_init_check(&argc, &argv)) return 3;
    use_mock = button_mode && strcmp(mode, "propertyaux");
    if (use_mock) {
        mock_expect_sets = !mock_create_only && (!unnotified || reenters());
        int rc = mock_setup();
        if (rc) return rc;
    }
    main_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    exit_button = gtk_button_new_with_label("Exit");
    gtk_container_add(GTK_CONTAINER(main_window), exit_button);
    gtk_widget_show(exit_button);
    g_signal_connect(exit_button, "clicked", G_CALLBACK(exit_clicked), NULL);
    gtk_window_set_title(GTK_WINDOW(main_window), "DicUT close lifecycle fixture");
    gtk_widget_set_size_request(main_window, 300, 100);
    g_signal_connect(main_window, "delete-event", G_CALLBACK(hide_on_delete), &delete_seen);
    g_signal_connect(main_window, "destroy", G_CALLBACK(main_destroyed), NULL);
    if (destroy_in_hide) {
        g_object_ref(main_window); /* Keep the fixture pointer valid after destroy. */
        g_signal_connect(main_window, "hide", G_CALLBACK(destroy_on_hide), NULL);
    }
    if (!strcmp(mode, "late-main") || !strcmp(mode, "late-modal")) {
        /* VM order: both TOPLEVELs are hidden when gtk_main starts; the
         * dictionary window is first shown from inside its event loop. */
        GtkWidget *hidden_owner = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_widget_realize(hidden_owner);
        g_timeout_add(50, show_startup, NULL);
    } else {
        gtk_widget_show(main_window);
    }
    if (!strcmp(mode, "popup")) {
        dialog_window = gtk_window_new(GTK_WINDOW_POPUP);
        g_signal_connect(dialog_window, "delete-event", G_CALLBACK(hide_on_delete), NULL);
        gtk_widget_show(dialog_window);
        g_timeout_add(100, emit_delete, dialog_window);
    } else if (!strcmp(mode, "nested-then-reenter")) {
        g_timeout_add(50, start_nested, NULL);
        g_timeout_add(350, emit_delete, main_window);
    } else if (!strcmp(mode, "nested") || !strcmp(mode, "nested-unwind")) {
        g_timeout_add(50, start_nested, NULL);
    } else if (!strcmp(mode, "modal") || !strcmp(mode, "late-modal")) {
        dialog_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_transient_for(GTK_WINDOW(dialog_window), GTK_WINDOW(main_window));
        gtk_window_set_modal(GTK_WINDOW(dialog_window), TRUE);
        g_signal_connect(dialog_window, "delete-event", G_CALLBACK(hide_on_delete), NULL);
        gtk_widget_show(dialog_window);
        g_timeout_add(100, emit_delete, dialog_window);
    } else if (!strcmp(mode, "other-visible") || !strcmp(mode, "other-visible-then-hide")) {
        dialog_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_widget_show(dialog_window);
        g_timeout_add(100, emit_delete, main_window);
        if (!strcmp(mode, "other-visible-then-hide"))
            g_timeout_add(200, direct_hide, dialog_window);
    } else if (!strcmp(mode, "startup")) {
        g_timeout_add(100, hide_startup, NULL);
        g_timeout_add(200, show_startup, NULL);
    } else {
        g_timeout_add(100, emit_delete, main_window);
    }
    if (!strcmp(mode, "refuse-then-hide")) {
        g_timeout_add(200, hide_startup, NULL);
        g_timeout_add(300, show_startup, NULL);
    }
    g_timeout_add(700, finish, NULL);
    gtk_main();
    if (reenters()) {
        if ((!button_mode && !delete_seen) || gtk_widget_get_visible(main_window)) return 14;
        if (unnotified) g_timeout_add(30, notify_without_hide, NULL);
        /* A queued observation from the returned loop is no longer a request
         * to finish this new loop, even while the old window remains hidden. */
        gtk_main();
    }
    if (!expects_close() && !timer_finished) return 12;
    if (expects_close()) {
        if (destroyed) return 10;
        int loop_result = result;
        /* Model orderly product cleanup after its outer main loop returns. */
        gtk_widget_destroy(main_window);
        if (!destroyed) return 11;
        destroyed = 0;
        result = loop_result;
    }
    if (!button_mode && (expects_close() || !strcmp(mode, "propertyaux") || !strcmp(mode, "optout")) &&
        !delete_seen) return 9;
    if (button_mode && delete_seen) return 15;
    if (mock_error) return mock_error;
    if (destroy_in_hide && !destroyed) return 16;
    if (use_mock) {
        int rc = mock_finish();
        if (rc) return rc;
    }
    if (destroy_in_hide) g_object_unref(main_window);
    return result;
}
