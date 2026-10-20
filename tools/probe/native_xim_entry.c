/* Minimal 32-bit GTK2 XIM client for the isolated installed ATOK input test.
 *
 * It is the only ordinary input context in this test: it opens a real XIM
 * connection to the isolated Fcitx, keeps a single focusable GtkEntry, and
 * mirrors the entry buffer to a JSON file so committed text is read back from
 * a genuine GTK2 widget without touching the product GUI or the input method.
 */
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *output_path;

static void write_text(const char *text)
{
    FILE *stream = fopen(output_path, "w");
    if (!stream) {
        return;
    }
    fputs("{\"text\":\"", stream);
    for (const unsigned char *cursor = (const unsigned char *)text; cursor && *cursor; ++cursor) {
        switch (*cursor) {
        case '"':  fputs("\\\"", stream); break;
        case '\\': fputs("\\\\", stream); break;
        case '\n': fputs("\\n", stream); break;
        case '\t': fputs("\\t", stream); break;
        default:
            if (*cursor < 0x20) {
                fprintf(stream, "\\u%04x", *cursor);
            } else {
                fputc(*cursor, stream);
            }
        }
    }
    fputs("\"}\n", stream);
    fclose(stream);
}

static void on_changed(GtkEditable *editable, gpointer data)
{
    (void)data;
    write_text(gtk_entry_get_text(GTK_ENTRY(editable)));
}

/* Optional distinct title/position let the runner drive more than one ordinary
 * client (the original and a second application) in the same isolated session
 * without overlapping windows or ambiguous window-name lookup. */
int main(int argc, char **argv)
{
    const char *title = "ATOK native entry";
    int x = 40, y = 420;
    if (argc < 2) {
        fprintf(stderr, "usage: %s OUTPUT_JSON [TITLE [X Y]]\n", argv[0]);
        return 2;
    }
    output_path = argv[1];
    if (argc >= 3 && argv[2][0]) {
        title = argv[2];
    }
    if (argc >= 5) {
        x = atoi(argv[3]);
        y = atoi(argv[4]);
    }
    if (!gtk_init_check(&argc, &argv)) {
        fprintf(stderr, "gtk_init_check failed\n");
        return 3;
    }
    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), title);
    gtk_window_set_default_size(GTK_WINDOW(window), 520, 120);
    gtk_window_move(GTK_WINDOW(window), x, y);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    GtkWidget *box = gtk_vbox_new(FALSE, 0);
    gtk_container_add(GTK_CONTAINER(window), box);
    GtkWidget *entry = gtk_entry_new();
    g_signal_connect(entry, "changed", G_CALLBACK(on_changed), NULL);
    gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 8);
    gtk_widget_show_all(window);
    write_text("");
    gtk_main();
    return 0;
}
