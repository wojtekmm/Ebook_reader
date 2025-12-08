/* ebook-reader-window.c
 *
 * Copyright 2025 wojtek
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "config.h"

#include "ebook-reader-window.h"
#include "e_reader-archive.c"
#include "e_reader-find_toc.c"


struct _EbookReaderWindow
{
  AdwApplicationWindow  parent_instance;

  GtkHeaderBar        *header_bar;
  GtkLabel            *label;
  GtkButton           *open_button;
  gchar               *current_epub_tmpdir;

};
static void
e_reader_window_open_file_dialog (GAction          *action,
                                      GVariant         *parameter,
                                      EbookReaderWindow *self);

G_DEFINE_FINAL_TYPE (EbookReaderWindow, ebook_reader_window, ADW_TYPE_APPLICATION_WINDOW)

static void
ebook_reader_window_class_init (EbookReaderWindowClass *klass)
{
	GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

	gtk_widget_class_set_template_from_resource (widget_class, "/com/epub/Bookviewer/ebook-reader-window.ui");
	gtk_widget_class_bind_template_child (widget_class, EbookReaderWindow, label);
        gtk_widget_class_bind_template_child (widget_class, EbookReaderWindow, header_bar);

        gtk_widget_class_bind_template_child (widget_class,
                                        EbookReaderWindow,
                                        open_button);
}

static void
ebook_reader_window_init (EbookReaderWindow *self)
{
	gtk_widget_init_template (GTK_WIDGET (self));
   g_autoptr (GSimpleAction) open_action =
              g_simple_action_new ("open", NULL);

  g_signal_connect (open_action,
                    "activate",
                    G_CALLBACK (e_reader_window_open_file_dialog),
                    self);

  g_action_map_add_action (G_ACTION_MAP (self),
                           G_ACTION (open_action));

  self->current_epub_tmpdir = NULL;
}


static void
unzip_task_data_free (void *d);
static void
extract_function_thread_cb (GTask         *task,
                            gpointer       source_object,
                            gpointer       task_data,
                            GCancellable  *cancellable);

//int extract_zip_from_memory(const void *zip_data, size_t zip_size, const char *output_path) ;

void unzip_task_complete(GObject *source, GAsyncResult *result, gpointer user_data);

void
extract_function_async (GCancellable         *cancellable,
                        GAsyncReadyCallback   callback,
                        gpointer              user_data);


static void
on_open_response (GtkNativeDialog  *native,
                  int               response,
                  EbookReaderWindow *self);


 typedef struct {
  EbookReaderWindow *window;
  gchar *contents;
  gsize length;
  gchar *tmpdir;
} UnzipTaskData;





static void
open_file_complete (GObject          *source_object,
          GAsyncResult     *result,
          EbookReaderWindow *self)
{
  GFile *file = G_FILE (source_object);

  char *contents = NULL;
  gsize length = 0;

  g_autoptr (GError) error = NULL;

  gboolean success = g_file_load_contents_finish (file,
                 result,
                 &contents,
                 &length,
                 NULL,
                 &error);

  if (!success) {
    g_warning ("Error loading file: %s", error->message);
    g_clear_error (&error);
    return;
  }

  GError *err = NULL;
  gchar *tmpdir = g_dir_make_tmp(NULL, &err); /* returns like /tmp/glib-XXXXXX */
  if (!tmpdir) {
    g_warning("g_dir_make_tmp failed: %s", err->message);
    g_clear_error(&err);
    return;
  } else {
    UnzipTaskData *cb_data = g_new(UnzipTaskData, 1);
    cb_data->window = self;
    cb_data->tmpdir = tmpdir;  // Transfer ownership
    cb_data->contents = contents;
    cb_data->length = length;

    g_warning("g_dir_make_tmp OK: %s", cb_data->tmpdir);
    extract_function_async( NULL,
            unzip_task_complete, cb_data);

    g_autofree char *display_name = NULL;
    g_autoptr (GFileInfo) info =
                            g_file_query_info (file,
                            "standard::display-name",
                            G_FILE_QUERY_INFO_NONE,
                            NULL,
                            NULL);
    if (info != NULL)
    {
      display_name =
                g_strdup (g_file_info_get_attribute_string (info,
                                                            "standard::display-name"));
    }
    else
    {
      display_name = g_file_get_basename (file);
    }

    if (error != NULL)
    {
      g_autofree char *msg =
      g_strdup_printf ("Unable to open “%s”", display_name);
      return;
    }
  }
  contents = NULL;
}  /* <-- added: close the function */

static void
open_file (EbookReaderWindow *self,
           GFile            *file)
{
  g_file_load_contents_async (file,
                              NULL,
                              (GAsyncReadyCallback) open_file_complete,
                              self);
}


static void
e_reader_window_open_file_dialog (GAction *action G_GNUC_UNUSED,
                                   GVariant *parameter G_GNUC_UNUSED,
                                   EbookReaderWindow *self)
{
    GtkFileChooserNative *native =
        gtk_file_chooser_native_new ("Open EPUB File",
                                     GTK_WINDOW (self),
                                     GTK_FILE_CHOOSER_ACTION_OPEN,
                                     "_Open",
                                     "_Cancel");

    // === ADD EPUB FILTER ===
    GtkFileFilter *filter = gtk_file_filter_new ();
    gtk_file_filter_set_name (filter, "EPUB Files");
    gtk_file_filter_add_mime_type (filter, "application/epub+zip");  // Official MIME
    gtk_file_filter_add_pattern (filter, "*.epub");                  // Extension fallback
    gtk_file_filter_add_pattern (filter, "*.EPUB");                  // Case-insensitive
    gtk_file_chooser_add_filter (GTK_FILE_CHOOSER (native), filter);

    // Optional: Add "All Files" filter so user can still see everything
    GtkFileFilter *all_filter = gtk_file_filter_new ();
    gtk_file_filter_set_name (all_filter, "All Files");
    gtk_file_filter_add_pattern (all_filter, "*");
    gtk_file_chooser_add_filter (GTK_FILE_CHOOSER (native), all_filter);

    // === END FILTERS ===
    gtk_file_chooser_set_filter(GTK_FILE_CHOOSER(native), filter);
    g_signal_connect (native, "response", G_CALLBACK (on_open_response), self);
    gtk_native_dialog_show (GTK_NATIVE_DIALOG (native));
}

static void
on_open_response (GtkNativeDialog  *native,
                  int               response,
                  EbookReaderWindow *self)
{
  // If the user selected a file...
  if (response == GTK_RESPONSE_ACCEPT)
    {
      GtkFileChooser *chooser = GTK_FILE_CHOOSER (native);

      // ... retrieve the location from the dialog...
      g_autoptr (GFile) file = gtk_file_chooser_get_file (chooser);

      // ... and open it
      open_file (self, file);
    }

  // Release the reference on the file selection dialog now that we
  // do not need it any more
  g_object_unref (native);
}


void
extract_function_async (GCancellable         *cancellable,
                        GAsyncReadyCallback   callback,
                        gpointer              user_data)
{
  GTask *task = NULL;
  UnzipTaskData *data = (UnzipTaskData*)user_data;

  g_warning("extract_function_async dir: %s", data->tmpdir);

  task = g_task_new (NULL, cancellable, callback, data);
  g_task_set_source_tag (task, extract_function_async);
  g_task_set_return_on_cancel (task, FALSE);

  // Set task data with automatic cleanup
  g_task_set_task_data (task, data, unzip_task_data_free);

  g_task_run_in_thread (task, extract_function_thread_cb);

  g_object_unref (task);
}

int
extract_function_finish (GAsyncResult  *result,
                         GError       **error)
{
  g_return_val_if_fail (g_task_is_valid (result, extract_function_async), -1);
  g_return_val_if_fail (error == NULL || *error == NULL, -1);

  return g_task_propagate_int (G_TASK (result), error);
}




static void
unzip_task_data_free (void *d)
{
  UnzipTaskData *data = d;
  g_free(data->contents);
  g_free(data->tmpdir);
  g_free(data);
}

static void
extract_function_thread_cb (GTask         *task,
                            gpointer       source_object,
                            gpointer       task_data,
                            GCancellable  *cancellable)
{
  UnzipTaskData *data = task_data;
  g_warning("extract_function_thread_cb: %s", data->tmpdir);
  int retval;

  /* Handle cancellation. */
  if (g_task_return_error_if_cancelled (task))
    {
      return;
    }

  /* Run the blocking function. */
  retval = extract_zip_from_memory (data->contents, data->length, data->tmpdir);
  g_task_return_int (task, retval);
}

void unzip_task_complete(GObject *source, GAsyncResult *result, gpointer user_data) {
  UnzipTaskData *data = (UnzipTaskData*)user_data;
  EbookReaderWindow *self = data->window;
  gchar *tmpdir = data->tmpdir;

  g_warning("unzip_task_complete: %s", tmpdir);

  // Clean up previous book if any
  if (self->current_epub_tmpdir) {
    rmdir(self->current_epub_tmpdir);
    g_free(self->current_epub_tmpdir);
  }

  // Store new tmpdir (make a copy since we're about to free data)
  self->current_epub_tmpdir = g_strdup(tmpdir);

  // Now load and display the EPUB content...
  process_dir(tmpdir);

  // Data will be freed automatically by GTask
}



