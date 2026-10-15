#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Test-only passive observer: it never changes focus, widget contents or events. */
static gboolean sample(gpointer unused) {
  (void)unused;
  const char *path = getenv("ATOK_XIM_READBACK_JSON");
  if (!path) return TRUE;
  GList *wins = gtk_window_list_toplevels();
  char temporary[4096];
  int n = snprintf(temporary, sizeof(temporary), "%s.tmp.%ld", path, (long)getpid());
  FILE *f = n > 0 && (size_t)n < sizeof(temporary) ? fopen(temporary, "w") : NULL;
  if (f) {
    fputs("{\"source\":\"GTK2_widget_readback\",\"entries\":[", f);
    int comma = 0;
    for (GList *it = wins; it; it = it->next) {
      GtkWidget *w = GTK_WIDGET(it->data);
      if (!GTK_IS_WINDOW(w)) continue;
      GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(w));
      if (!focus || !GTK_IS_ENTRY(focus)) continue;
      const gchar *text = gtk_entry_get_text(GTK_ENTRY(focus));
      if (comma++) fputc(',', f);
      fputs("{\"text\":\"", f);
      for (const unsigned char *p = (const unsigned char *)(text ? text : ""); *p; ++p) {
        if (*p == '"' || *p == '\\') { fputc('\\', f); fputc(*p, f); }
        else if (*p < 0x20) fprintf(f, "\\u%04x", *p);
        else fputc(*p, f);
      }
      fputs("\"}", f);
    }
    fputs("]}\n", f);
    if (fclose(f) == 0) rename(temporary, path);
    else unlink(temporary);
  }
  g_list_free(wins);
  return TRUE;
}

void gtk_main(void) {
  static void (*real_gtk_main)(void);
  if (!real_gtk_main) real_gtk_main = dlsym(RTLD_NEXT, "gtk_main");
  if (real_gtk_main) g_timeout_add(250, sample, NULL);
  if (real_gtk_main) real_gtk_main();
}
