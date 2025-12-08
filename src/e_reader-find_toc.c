#include "e_reader-find_toc.h"
#include "e_reader-ncx_parser.c"
void print_toc(const gchar *opf_path);

typedef struct {
  gchar *id;
  gchar *href;
} ManifestItem;

typedef struct {
  gchar *idref;
} SpineItem;


typedef struct {
  gchar *title;
  gchar *href;
} GuideItem;

typedef struct {
  GList *manifest_items;  // List of ManifestItem*
  GList *spine_items;     // List of SpineItem*
  GList *guide_items;     // List of GuideItem*
  gboolean in_manifest;
  gboolean in_spine;
  gboolean in_guide;
  gchar *ncx_href;
} OPFParseContext;



static gchar* read_file_to_string(GFile *file, GError **error) {
    gchar *contents = NULL;
    gsize length = 0;
    if (!g_file_load_contents(file, NULL, &contents, &length, NULL, error))
        return NULL;
    return contents; // caller must g_free()
}

/* parse META-INF/container.xml to get rootfile full-path */
static gchar* find_rootfile_from_container(const gchar *unpack_dir, GError **error) {
    GFile *f = g_file_new_for_path(g_build_filename(unpack_dir, "META-INF", "container.xml", NULL));
    if (!g_file_query_exists(f, NULL)) { g_object_unref(f); return NULL; }

    gchar *xml = read_file_to_string(f, error);
    g_object_unref(f);
    if (!xml) return NULL;

    xmlDocPtr doc = xmlReadMemory(xml, strlen(xml), "container.xml", NULL, 0);
    g_free(xml);
    if (!doc) return NULL;

    xmlNodePtr root = xmlDocGetRootElement(doc);
    xmlNodePtr node = NULL;
    gchar *result = NULL;
    for (node = root; node; node = node->next) {
        /* traverse to find rootfile element anywhere */
        xmlNodePtr cur = NULL;
        for (cur = node; cur; cur = cur->children) {
            /* do a simple recursive search */
            break;
        }
    }
    /* simpler: use XPath would be nicer, but iterate nodes */
    xmlNodePtr cur = NULL;
    xmlNodePtr stack[256];
    int top = 0;
    stack[top++] = root;
    while (top) {
        xmlNodePtr n = stack[--top];
        for (xmlNodePtr c = n; c; c = c->next) {
            if (c->type == XML_ELEMENT_NODE && xmlStrcmp(c->name, (const xmlChar*)"rootfile") == 0) {
                xmlChar *path = xmlGetProp(c, (const xmlChar*)"full-path");
                if (path) {
                    result = g_strdup((const char*)path);
                    xmlFree(path);
                    break;
                }
            }
            if (c->children)
                stack[top++] = c->children;
        }
        if (result) break;
    }

    xmlFreeDoc(doc);
    return result;
}

void process_dir(const char* path)
{
    g_warning("process_dir: %s", path);
    const char *dir = path;
    GError *err = NULL;

    gchar *opf_path = find_rootfile_from_container(dir, &err);
    g_warning("opf_path: %s", path);
    if (!opf_path) {
        if (err) { g_printerr("Error parsing container.xml: %s\n", err->message); g_clear_error(&err); }
        g_print("No container.xml found or no rootfile entry. Searching for OPF files...\n");
        /* fallback: search for *.opf or *.ncx or common filenames */
        GFile *d = g_file_new_for_path(dir);
        GFileEnumerator *e = g_file_enumerate_children(d, G_FILE_ATTRIBUTE_STANDARD_NAME, G_FILE_QUERY_INFO_NONE, NULL, &err);
        if (e) {
            GFileInfo *info;
            while ((info = g_file_enumerator_next_file(e, NULL, &err)) != NULL) {
                const gchar *name = g_file_info_get_name(info);
                if (g_str_has_suffix(name, ".opf")) {
                    opf_path = g_strdup(name);
                    g_object_unref(info);
                    break;
                }
                g_object_unref(info);
            }
            g_object_unref(e);
        }
        g_object_unref(d);
    }

    if (opf_path) {
        g_print("Found OPF: %s\n", opf_path);
        /* opf_path may be relative inside the EPUB; build absolute path */
        gchar *full = g_build_filename(dir, opf_path, NULL);
        g_print("OPF full path: %s\n", full);
        /* parse OPF to get manifest/spine/cover (left as next step) */
        print_toc(full);
        g_free(full);
        g_free(opf_path);
    } else {
        g_print("No OPF found; you can search files for nav/cover heuristics.\n");
    }

    return ;
}



static void
manifest_item_free(ManifestItem *item)
{
  g_free(item->id);
  g_free(item->href);
  g_free(item);
}

static void
spine_item_free(SpineItem *item)
{
  g_free(item->idref);
  g_free(item);
}
static void
guide_item_free(GuideItem *item)
{
  g_free(item->title);
  g_free(item->href);
  g_free(item);
}

static void
start_element(GMarkupParseContext *context,
              const gchar *element_name,
              const gchar **attribute_names,
              const gchar **attribute_values,
              gpointer user_data,
              GError **error)
{
  OPFParseContext *ctx = user_data;

  if (g_strcmp0(element_name, "manifest") == 0) {
    ctx->in_manifest = TRUE;
  }
  else if (g_strcmp0(element_name, "spine") == 0) {
    ctx->in_spine = TRUE;
  }
   else if (g_strcmp0(element_name, "guide") == 0) {
    ctx->in_guide = TRUE;
  }
  else if (g_strcmp0(element_name, "item") == 0 && ctx->in_manifest) {
    // Parse manifest item
    const gchar *id = NULL;
    const gchar *href = NULL;
    const gchar *media_type = NULL;

    for (int i = 0; attribute_names[i] != NULL; i++) {
      if (g_strcmp0(attribute_names[i], "id") == 0) {
        id = attribute_values[i];
      }
      else if (g_strcmp0(attribute_names[i], "href") == 0) {
        href = attribute_values[i];
      }
      else if (g_strcmp0(attribute_names[i], "media-type") == 0) {
        media_type = attribute_values[i];
      }
    }
    // Check if this is the NCX file
    if (href && media_type &&
        g_strcmp0(media_type, "application/x-dtbncx+xml") == 0) {
      if (!ctx->ncx_href) {  // Only store first NCX found
        ctx->ncx_href = g_strdup(href);
      }
    }
    // Only store XHTML items
    if (id && href && media_type &&
        g_strcmp0(media_type, "application/xhtml+xml") == 0) {
      ManifestItem *item = g_new(ManifestItem, 1);
      item->id = g_strdup(id);
      item->href = g_strdup(href);
      ctx->manifest_items = g_list_append(ctx->manifest_items, item);
    }
  }
  else if (g_strcmp0(element_name, "itemref") == 0 && ctx->in_spine) {
    // Parse spine itemref
    const gchar *idref = NULL;

    for (int i = 0; attribute_names[i] != NULL; i++) {
      if (g_strcmp0(attribute_names[i], "idref") == 0) {
        idref = attribute_values[i];
        break;
      }
    }

    if (idref) {
      SpineItem *item = g_new(SpineItem, 1);
      item->idref = g_strdup(idref);
      ctx->spine_items = g_list_append(ctx->spine_items, item);
    }
  }
  else if (g_strcmp0(element_name, "reference") == 0 && ctx->in_guide) {
    // Parse guide reference
    const gchar *title = NULL;
    const gchar *href = NULL;

    for (int i = 0; attribute_names[i] != NULL; i++) {
      if (g_strcmp0(attribute_names[i], "title") == 0) {
        title = attribute_values[i];
      }
      else if (g_strcmp0(attribute_names[i], "href") == 0) {
        href = attribute_values[i];
      }
    }

    if (title && href) {
      GuideItem *item = g_new(GuideItem, 1);
      item->title = g_strdup(title);
      item->href = g_strdup(href);
      ctx->guide_items = g_list_append(ctx->guide_items, item);
    }
  }
}

static void
end_element(GMarkupParseContext *context,
            const gchar *element_name,
            gpointer user_data,
            GError **error)
{
  OPFParseContext *ctx = user_data;

  if (g_strcmp0(element_name, "manifest") == 0) {
    ctx->in_manifest = FALSE;
  }
  else if (g_strcmp0(element_name, "spine") == 0) {
    ctx->in_spine = FALSE;
  }
  else if (g_strcmp0(element_name, "guide") == 0) {
    ctx->in_guide = FALSE;
  }
}

static const gchar*
find_href_for_id(GList *manifest_items, const gchar *id)
{
  for (GList *l = manifest_items; l != NULL; l = l->next) {
    ManifestItem *item = l->data;
    if (g_strcmp0(item->id, id) == 0) {
      return item->href;
    }
  }
  return NULL;
}

// Returns a GList of gchar* hrefs in reading order
// Caller must free the list and strings with g_list_free_full(list, g_free)
GList*
parse_opf_spine(const gchar *opf_path, GList **guide_out, gchar **ncx_out)
{
  GError *error = NULL;
  gchar *contents = NULL;
  gsize length = 0;
  GList *result = NULL;

  // Read file
  if (!g_file_get_contents(opf_path, &contents, &length, &error)) {
    g_warning("Failed to read OPF file: %s", error->message);
    g_error_free(error);
    return NULL;
  }

  // Set up parser
  OPFParseContext ctx = {
    .manifest_items = NULL,
    .spine_items = NULL,
    .guide_items = NULL,
    .ncx_href = NULL,
    .in_manifest = FALSE,
    .in_spine = FALSE,
    .in_guide = FALSE
  };

  GMarkupParser parser = {
    .start_element = start_element,
    .end_element = end_element,
    .text = NULL,
    .passthrough = NULL,
    .error = NULL
  };

  GMarkupParseContext *parse_ctx = g_markup_parse_context_new(
    &parser, 0, &ctx, NULL);

  // Parse
  if (!g_markup_parse_context_parse(parse_ctx, contents, length, &error)) {
    g_warning("Failed to parse OPF: %s", error->message);
    g_error_free(error);
    goto cleanup;
  }

  if (!g_markup_parse_context_end_parse(parse_ctx, &error)) {
    g_warning("Failed to finish parsing OPF: %s", error->message);
    g_error_free(error);
    goto cleanup;
  }

  g_print("Found %d manifest items, %d spine items, %d guide items\n",
          g_list_length(ctx.manifest_items),
          g_list_length(ctx.spine_items),
          g_list_length(ctx.guide_items));

  // Build result list by matching spine to manifest
  for (GList *l = ctx.spine_items; l != NULL; l = l->next) {
    SpineItem *spine_item = l->data;
    const gchar *href = find_href_for_id(ctx.manifest_items, spine_item->idref);

    if (href) {
      result = g_list_append(result, g_strdup(href));
    } else {
      g_warning("Spine item %s not found in manifest", spine_item->idref);
    }
  }

    *guide_out = ctx.guide_items;
    ctx.guide_items = NULL;  // Transfer ownership
    *ncx_out = ctx.ncx_href;
    ctx.ncx_href = NULL;

cleanup:
  g_markup_parse_context_free(parse_ctx);
  g_free(contents);
  g_list_free_full(ctx.manifest_items, (GDestroyNotify)manifest_item_free);
  g_list_free_full(ctx.spine_items, (GDestroyNotify)spine_item_free);
  g_list_free_full(ctx.guide_items, (GDestroyNotify)guide_item_free);
  g_free(ctx.ncx_href);
  return result;
}

// Example usage
void print_toc(const gchar *opf_path)
{
// Parse OPF
GList *guide = NULL;
gchar *ncx_href = NULL;
GList *spine = parse_opf_spine(opf_path, &guide, &ncx_href);

// Build full path to NCX
if (ncx_href) {
  gchar *opf_dir = g_path_get_dirname(opf_path);
  gchar *ncx_path = g_build_filename(opf_dir, ncx_href, NULL);

  // Parse NCX to get nice titles
  GList *ncx_toc = parse_ncx_toc(ncx_path);

  // Use ncx_toc instead of spine for display
    g_print("\nTable of Contents from NCX: (%d items):\n", g_list_length(ncx_toc));
  int i = 1;
/*   typedef struct { */
/*   gchar *title; */
/*   gchar *href; */
/*   int play_order; */
/* } NCXNavPoint; */

  for (GList *l = ncx_toc; l != NULL; l = l->next) {
    NCXNavPoint *item = l->data;
    g_print("%3d. %s\t%s\n", item->play_order, (gchar*)item->title, (gchar*)item->href);
  }

  g_list_free_full(ncx_toc, (GDestroyNotify)ncx_nav_point_free);
  g_free(ncx_path);
  g_free(opf_dir);
  g_free(ncx_href);
}



  if (!spine) {
    g_print("Failed to parse OPF\n");
    return;
  }

  g_print("\nTable of Contents from Spine: (%d items):\n", g_list_length(spine));
  int i = 1;
  for (GList *l = spine; l != NULL; l = l->next) {
    g_print("%3d. %s\n", i++, (gchar*)l->data);
  }

  g_list_free_full(spine, g_free);

  if (guide) {
    g_print("\nGuide (%d items):\n", g_list_length(guide));
    for (GList *l = guide; l != NULL; l = l->next) {
      GuideItem *item = l->data;
      g_print("  %s -> %s\n", item->title, item->href);
    }
    g_list_free_full(guide, (GDestroyNotify)guide_item_free);
  }
}
