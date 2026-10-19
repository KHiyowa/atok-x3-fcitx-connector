/* Public GTK2 lifecycle contract for the DicUT-only preload bridge.
 * This is a synthetic application, not product code or a fabricated IPC reply. */
#include <gtk/gtk.h>
#include <string.h>

static GtkWidget *main_window;
static GtkWidget *dialog_window;
static const char *mode;
static int destroyed;
static int delete_seen;
static int result;
static int timer_finished;
static int nested_finished;

static int expects_close(void)
{ return !strcmp(mode, "main") || !strcmp(mode, "late-main"); }

static int reenters(void)
{ return !strcmp(mode, "reenter") || !strcmp(mode, "nested-then-reenter"); }

static gboolean hide_on_delete(GtkWidget *widget, GdkEvent *event, gpointer data)
{
    (void)event;
    if (data) delete_seen = 1;
    if (strcmp(mode, "refuse-close")) gtk_widget_hide(widget);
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
    /* The application's post-main cleanup owns destruction. A bridge must not
     * destroy its widget tree first and leave application pointers dangling. */
    result = 8;
    if (gtk_main_level()) gtk_main_quit();
}

static gboolean emit_delete(gpointer data)
{
    GtkWidget *widget = data;
    GdkEvent event;
    memset(&event, 0, sizeof(event));
    event.type = GDK_DELETE;
    event.any.window = gtk_widget_get_window(widget);
    gboolean handled = FALSE;
    g_signal_emit_by_name(widget, "delete-event", &event, &handled);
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
    if (strcmp(mode, "main") && strcmp(mode, "late-main") &&
        strcmp(mode, "late-modal") && strcmp(mode, "other-visible") && strcmp(mode, "modal") &&
        strcmp(mode, "nested") && strcmp(mode, "refuse-close") && strcmp(mode, "popup") &&
        strcmp(mode, "nested-unwind") &&
        strcmp(mode, "reenter") &&
        strcmp(mode, "nested-then-reenter") &&
        strcmp(mode, "startup") && strcmp(mode, "propertyaux") && strcmp(mode, "optout")) return 2;
    if (!gtk_init_check(&argc, &argv)) return 3;
    main_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(main_window), "DicUT close lifecycle fixture");
    gtk_widget_set_size_request(main_window, 300, 100);
    g_signal_connect(main_window, "delete-event", G_CALLBACK(hide_on_delete), &delete_seen);
    g_signal_connect(main_window, "destroy", G_CALLBACK(main_destroyed), NULL);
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
    } else if (!strcmp(mode, "other-visible")) {
        dialog_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_widget_show(dialog_window);
        g_timeout_add(100, emit_delete, main_window);
    } else if (!strcmp(mode, "startup")) {
        g_timeout_add(100, hide_startup, NULL);
        g_timeout_add(200, show_startup, NULL);
    } else {
        g_timeout_add(100, emit_delete, main_window);
    }
    g_timeout_add(700, finish, NULL);
    gtk_main();
    if (reenters()) {
        if (!delete_seen || gtk_widget_get_visible(main_window)) return 14;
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
    if ((expects_close() || !strcmp(mode, "propertyaux") || !strcmp(mode, "optout")) &&
        !delete_seen) return 9;
    return result;
}
