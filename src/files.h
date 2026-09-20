/* zpilot - the files the game writes: a folder made where it is missing, and bytes published as a file all or nothing. */
#ifndef ZP_FILES_H
#define ZP_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The folder at path, made with its parents where it is missing. False, with why in message, where it cannot be. */
bool zp_folder_make(const char* path, size_t len, char* message, size_t cap);

/* Whether the path names a folder. */
bool zp_path_is_folder(const char* path, size_t len);

/* Whether the path names a file or folder of any kind. */
bool zp_path_exists(const char* path, size_t len);

/* Reads the file at path into out, of cap bytes, and gives its length in count. False where it cannot be read or is larger
   than out. */
bool zp_file_read(const char* path, size_t len, uint8_t* out, size_t cap, size_t* count);

/* The file at path, replaced all or nothing: the bytes are written beside it, flushed and moved over it. False, with why in
   message, where it cannot be. */
bool zp_file_publish(const char* path, size_t len, const uint8_t* bytes, size_t count, char* message, size_t cap);

#endif
