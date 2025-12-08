#include "e_reader-ncx_parser.h"


typedef struct {
  gchar *title;
  gchar *href;
  int play_order;
} NCXNavPoint;

typedef struct {
  GList *nav_points;
  gboolean in_nav_point;
  gboolean in_nav_label;
  gboolean in_text;
  gboolean in_content;
  NCXNavPoint *current_item;
  GString *text_buffer;
} NCXParseContext;

static void
ncx_nav_point_free(NCXNavPoint *item)
{
  g_free(item->title);
  g_free(item->href);
  g_free(item);
}

static void
start_element1(GMarkupParseContext *context,
              const gchar *element_name,
              const gchar **attribute_names,
              const gchar **attribute_values,
              gpointer user_data,
              GError **error)
{
  NCXParseContext *ctx = user_data;

  if (g_strcmp0(element_name, "navPoint") == 0) {
    ctx->in_nav_point = TRUE;
    ctx->current_item = g_new0(NCXNavPoint, 1);

    for (int i = 0; attribute_names[i] != NULL; i++) {
      if (g_strcmp0(attribute_names[i], "playOrder") == 0) {
        ctx->current_item->play_order = atoi(attribute_values[i]);
        break;
      }
    }
  }
  else if (g_strcmp0(element_name, "navLabel") == 0 && ctx->in_nav_point) {
    ctx->in_nav_label = TRUE;
  }
  else if (g_strcmp0(element_name, "text") == 0 && ctx->in_nav_label) {
    ctx->in_text = TRUE;
    if (ctx->text_buffer) {
      g_string_free(ctx->text_buffer, TRUE);
    }
    ctx->text_buffer = g_string_new(NULL);
  }
  else if (g_strcmp0(element_name, "content") == 0 && ctx->in_nav_point) {
    ctx->in_content = TRUE;

    for (int i = 0; attribute_names[i] != NULL; i++) {
      if (g_strcmp0(attribute_names[i], "src") == 0) {
        if (ctx->current_item) {
          ctx->current_item->href = g_strdup(attribute_values[i]);
        }
        break;
      }
    }
  }
}

static void
end_element1(GMarkupParseContext *context,
            const gchar *element_name,
            gpointer user_data,
            GError **error)
{
  NCXParseContext *ctx = user_data;

  if (g_strcmp0(element_name, "navPoint") == 0) {
    ctx->in_nav_point = FALSE;

    if (ctx->current_item && ctx->current_item->title && ctx->current_item->href) {
      ctx->nav_points = g_list_append(ctx->nav_points, ctx->current_item);
      ctx->current_item = NULL;
    } else {
      if (ctx->current_item) {
        ncx_nav_point_free(ctx->current_item);
        ctx->current_item = NULL;
      }
    }
  }
  else if (g_strcmp0(element_name, "navLabel") == 0) {
    ctx->in_nav_label = FALSE;
  }
  else if (g_strcmp0(element_name, "text") == 0 && ctx->in_text) {
    ctx->in_text = FALSE;

    if (ctx->text_buffer && ctx->current_item) {
      ctx->current_item->title = g_strdup(g_strstrip(ctx->text_buffer->str));
    }
  }
  else if (g_strcmp0(element_name, "content") == 0) {
    ctx->in_content = FALSE;
  }
}

static void
text_handler(GMarkupParseContext *context,
             const gchar *text,
             gsize text_len,
             gpointer user_data,
             GError **error)
{
  NCXParseContext *ctx = user_data;

  if (ctx->in_text && ctx->text_buffer) {
    g_string_append_len(ctx->text_buffer, text, text_len);
  }
}

// Returns a GList of NCXNavPoint* in playOrder
// Caller must free with g_list_free_full(list, (GDestroyNotify)ncx_nav_point_free)
GList*
parse_ncx_toc(const gchar *ncx_path)
{
  GError *error = NULL;
  gchar *contents = NULL;
  gsize length = 0;
  GList *result = NULL;

  if (!g_file_test(ncx_path, G_FILE_TEST_EXISTS)) {
    g_warning("NCX file not found: %s", ncx_path);
    return NULL;
  }

  if (!g_file_get_contents(ncx_path, &contents, &length, &error)) {
    g_warning("Failed to read NCX file: %s", error->message);
    g_error_free(error);
    return NULL;
  }

  NCXParseContext ctx = {
    .nav_points = NULL,
    .in_nav_point = FALSE,
    .in_nav_label = FALSE,
    .in_text = FALSE,
    .in_content = FALSE,
    .current_item = NULL,
    .text_buffer = NULL
  };

  GMarkupParser parser = {
    .start_element = start_element1,
    .end_element = end_element1,
    .text = text_handler,
    .passthrough = NULL,
    .error = NULL
  };

  GMarkupParseContext *parse_ctx = g_markup_parse_context_new(
    &parser, 0, &ctx, NULL);

  if (!g_markup_parse_context_parse(parse_ctx, contents, length, &error)) {
    g_warning("Failed to parse NCX: %s", error->message);
    g_error_free(error);
    goto cleanup;
  }

  if (!g_markup_parse_context_end_parse(parse_ctx, &error)) {
    g_warning("Failed to finish parsing NCX: %s", error->message);
    g_error_free(error);
    goto cleanup;
  }

  g_print("Found %d navigation points in NCX\n", g_list_length(ctx.nav_points));

  result = ctx.nav_points;
  ctx.nav_points = NULL;

cleanup:
  g_markup_parse_context_free(parse_ctx);
  g_free(contents);
  if (ctx.text_buffer) {
    g_string_free(ctx.text_buffer, TRUE);
  }
  if (ctx.current_item) {
    ncx_nav_point_free(ctx.current_item);
    ctx.current_item = NULL;
  }
  g_list_free_full(ctx.nav_points, (GDestroyNotify)ncx_nav_point_free);

  return result;
}
