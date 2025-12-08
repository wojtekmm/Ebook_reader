#include "e_reader-archive.h"

int extract_zip_from_memory(const void *zip_data, size_t zip_size, const char *output_path) {

  g_warning ("extract_zip_from_memory: %s", output_path);
    struct archive *archive;
    struct archive *disk;
    struct archive_entry *entry;
    int r;
    char buffer[10240]; // 10KB buffer

    // Create a new archive reading object
    archive = archive_read_new();
    archive_read_support_format_zip(archive);
    archive_read_support_filter_all(archive);

    // Open archive from memory
    r = archive_read_open_memory(archive, zip_data, zip_size);
    if (r != ARCHIVE_OK) {
      g_warning("Failed to open archive: %s\n", archive_error_string(archive));
        return r;
    }

    // Create an archive to extract files to
    disk = archive_write_disk_new();
    archive_write_disk_set_options(disk, ARCHIVE_EXTRACT_OWNER | ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_TIME);

    // Iterate over the entries in the archive
    while ((r = archive_read_next_header(archive, &entry)) == ARCHIVE_OK) {
        const char *current_file = archive_entry_pathname(entry);
        char output_file[1024];

        // Construct output path
        snprintf(output_file, sizeof(output_file), "%s/%s", output_path, current_file);

        // Create directory if the entry is a directory
        if (archive_entry_filetype(entry) == AE_IFDIR) {
            mkdir(output_file, 0755);
        } else {
            // Extract file
            archive_entry_set_pathname(entry, output_file);
            r = archive_write_header(disk, entry);
            if (r != ARCHIVE_OK) {
                fprintf(stderr, "Failed to write header: %s\n", archive_error_string(disk));
            } else {
                // Read file data and write it to disk
                while ((r = archive_read_data(archive, buffer, sizeof(buffer))) > 0) {
                    archive_write_data(disk, buffer, r);
                }
                if (r < 0) {
                    fprintf(stderr, "Failed to extract file data: %s\n", archive_error_string(archive));
                }
                archive_write_finish_entry(disk);
            }
        }
    }

    // Check for read errors
    if (r != ARCHIVE_EOF) {
        fprintf(stderr, "Error reading archive: %s\n", archive_error_string(archive));
    }

    // Cleanup
    archive_read_close(archive);
    archive_read_free(archive);
    archive_write_close(disk);
    archive_write_free(disk);
  return 0;
}
