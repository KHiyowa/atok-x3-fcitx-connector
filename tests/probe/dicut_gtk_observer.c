/* Test-only passive GTK2 module observer for the installed DicUT acceptance.
 *
 * The installed standalone launcher fixes ``LD_PRELOAD`` to its own
 * ``libiiimcf.so.3`` shim, so a preload-based observer cannot be injected into
 * the genuine 32-bit DicUT GUI.  Instead this module is loaded only through
 * ``GTK_MODULES`` (plus ``GTK_PATH``), which the launcher does not filter, by
 * the product process itself.
 *
 * It is a strict passive sampler: it never changes focus, widget contents,
 * key/pointer events, or the input method.  Every 250ms it mirrors the text of
 * every ``GtkEntry`` (the focused one first) of every toplevel window, plus this
 * process id, into ``ATOK_XIM_READBACK_JSON`` so the acceptance can correlate an
 * XTest-driven real-LE commit with what the genuine GUI widget actually shows.
 * Reporting every entry (not only the focused one) keeps the check honest when
 * focus moves between the registration fields.  This is the GTK_MODULES sibling
 * of tools/docker/dicut-ui/xim-observer.c (which intercepts gtk_main and
 * therefore needs LD_PRELOAD).
 */
#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void put_escaped(FILE *f, const char *text)
{
    for (const unsigned char *p = (const unsigned char *)(text ? text : ""); *p; ++p) {
        if (*p == '"' || *p == '\\') {
            fputc('\\', f);
            fputc(*p, f);
        } else if (*p < 0x20) {
            fprintf(f, "\\u%04x", *p);
        } else {
            fputc(*p, f);
        }
    }
}

static void put_entry(FILE *f, int *comma, const gchar *text)
{
    if (*comma) {
        fputc(',', f);
    }
    *comma = 1;
    fputs("{\"text\":\"", f);
    put_escaped(f, text);
    fputs("\"}", f);
}

/* Recursively report every GtkEntry below ``widget``; contents are only read. */
static void collect_entries(GtkWidget *widget, FILE *f, int *comma)
{
    if (!widget) {
        return;
    }
    if (GTK_IS_ENTRY(widget)) {
        put_entry(f, comma, gtk_entry_get_text(GTK_ENTRY(widget)));
    }
    if (GTK_IS_CONTAINER(widget)) {
        GList *children = gtk_container_get_children(GTK_CONTAINER(widget));
        for (GList *it = children; it; it = it->next) {
            collect_entries(GTK_WIDGET(it->data), f, comma);
        }
        g_list_free(children);
    }
}

static gboolean sample(gpointer unused)
{
    (void)unused;
    const char *path = getenv("ATOK_XIM_READBACK_JSON");
    if (!path) {
        return TRUE;
    }
    GList *wins = gtk_window_list_toplevels();
    char temporary[4096];
    int n = snprintf(temporary, sizeof(temporary), "%s.tmp.%ld", path, (long)getpid());
    FILE *f = (n > 0 && (size_t)n < sizeof(temporary)) ? fopen(temporary, "w") : NULL;
    if (f) {
        fprintf(f, "{\"source\":\"GTK2_widget_readback\",\"pid\":%ld,\"entries\":[", (long)getpid());
        int comma = 0;
        for (GList *it = wins; it; it = it->next) {
            GtkWidget *w = GTK_WIDGET(it->data);
            if (!GTK_IS_WINDOW(w)) {
                continue;
            }
            /* The focused entry is reported first purely for ordering; the
             * widget focus and contents are never modified. */
            GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(w));
            if (focus && GTK_IS_ENTRY(focus)) {
                put_entry(f, &comma, gtk_entry_get_text(GTK_ENTRY(focus)));
            }
            collect_entries(w, f, &comma);
        }
        fputs("]}\n", f);
        if (fclose(f) == 0) {
            rename(temporary, path);
        } else {
            unlink(temporary);
        }
    }
    g_list_free(wins);
    return TRUE;
}

/* GTK2 loads this entry point from every module named in GTK_MODULES. */
void gtk_module_init(gint *argc, gchar ***argv)
{
    (void)argc;
    (void)argv;
    g_timeout_add(250, sample, NULL);
}
