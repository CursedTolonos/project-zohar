/* Discovery, safe import (folder, ZIP, or SWF), validation and state persistence for the
 * Flash content folder (A Missing Year, id "amy"). */
#ifndef ZOHAR_APP_FLASH_LIBRARY_H
#define ZOHAR_APP_FLASH_LIBRARY_H

#include <cstdint>
#include <string>
#include <vector>

struct FlashEntry {
    std::string rel_path; /* UTF-8 path relative to root_dir, using '/' */
    std::string label;    /* display name (file stem, cleaned) */
    uint64_t bytes = 0;
};

struct FlashLibrary {
    std::string root_dir;
    std::vector<FlashEntry> entries; /* naturally sorted valid .swf files */
    uint64_t total_bytes = 0;
};

/* True when the file starts with a valid SWF magic header (FWS, CWS or ZWS) and has at least 8 bytes. */
bool flash_is_valid_swf_file(const std::string &path);

/* Scans root_dir recursively for valid .swf files and sorts them naturally (Chapter 01 < 02 < 10). */
FlashLibrary flash_scan_library(const std::string &root_dir);

/* Natural case-insensitive comparison used for chapter/SWF ordering. */
bool flash_natural_less(const std::string &a, const std::string &b);

/* Imports user-supplied Flash content from source_path (a folder, a .zip archive, or a single .swf)
 * into dest_dir. Replaces existing files when replace_existing is true; validates zip entries against
 * path traversal (zip-slip), zip bombs, and encryption; refuses imports that yield zero valid .swf files.
 * On error, sets error_out to a localization key (launcher.amy.err.*) and returns a negative ZError.
 * If imported_count_out is non-null, writes the number of valid .swf files imported.
 * If cancel_fn is non-null and returns true, aborts cleanly, sets error_out to "launcher.amy.err.cancelled",
 * and returns Z_ERROR_IO. */
int flash_import_source(const std::string &source_path, const std::string &dest_dir, bool replace_existing,
                        std::string &error_out, size_t *imported_count_out = nullptr,
                        bool (*cancel_fn)(void *) = nullptr, void *cancel_user = nullptr);

/* Default folders for A Missing Year data and saves under ZP_PATH_USER_DATA. */
std::string flash_default_data_dir();
std::string flash_save_dir();

/* Remembers and restores the last opened relative SWF path in <save_dir>/state.toml
 * (kept outside settings.toml so zcfg_save never discards it). */
std::string flash_load_last_entry(const std::string &save_dir);
bool flash_save_last_entry(const std::string &save_dir, const std::string &rel_path);

/* Checks that candidate lies inside root_dir after lexical/canonical normalization. */
bool flash_path_within_root(const std::string &root_dir, const std::string &candidate);

#endif
