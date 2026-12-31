#ifndef GTA2_VERSION_H
#define GTA2_VERSION_H
#include <stddef.h>
#include <stdint.h>

/* Version resources as version.dll reads them, for GetFileVersionInfoSizeA,
 * GetFileVersionInfoA and VerQueryValueA (gta2_version_hle.c, the guest
 * side). Pure C over host bytes: a PE file's RT_VERSION resource, a
 * VS_VERSIONINFO block and its tree of { wLength, wValueLength, [wType,] key,
 * value, children } nodes, each DWORD-aligned from its own start. A PE's
 * block is the 32-bit form (UTF-16 keys, wType); the 16-bit form (ANSI keys,
 * no wType) is an NE file's, which VerQueryValueA walks as well. */

#define GTA2_VER_RT_VERSION      16u    /* RT_VERSION */
#define GTA2_VER_VS_VERSION_INFO 1u     /* VS_VERSION_INFO, the resource's name */

/* Win32 errors these answers leave, as Windows does. */
#define GTA2_VER_ERROR_FILE_NOT_FOUND          2u
#define GTA2_VER_ERROR_INVALID_DATA           13u
#define GTA2_VER_ERROR_INVALID_PARAMETER      87u
#define GTA2_VER_ERROR_BAD_PATHNAME          161u
#define GTA2_VER_ERROR_BAD_EXE_FORMAT        193u
#define GTA2_VER_ERROR_RESOURCE_DATA_NOT_FOUND 1812u
#define GTA2_VER_ERROR_RESOURCE_TYPE_NOT_FOUND 1813u
#define GTA2_VER_ERROR_RESOURCE_NAME_NOT_FOUND 1814u

/* The RT_VERSION resource named VS_VERSION_INFO in a PE file's bytes, as
 * FindResource finds it (language neutral first, then US English, then any
 * English, then the first there is): its offset in the file and its size.
 * Returns 0, or the error: ERROR_BAD_EXE_FORMAT (not a PE image, or a
 * resource tree that leaves the file), ERROR_RESOURCE_DATA_NOT_FOUND (no
 * resources), ERROR_RESOURCE_TYPE_NOT_FOUND (no RT_VERSION),
 * ERROR_RESOURCE_NAME_NOT_FOUND (no VS_VERSION_INFO). */
uint32_t gta2_ver_find(const uint8_t *file, size_t n, size_t *off, uint32_t *size);

/* GetFileVersionInfoSizeA's answer for a PE's version resource of res_size
 * bytes: twice that and 4, the block, "FE2X" and the room VerQueryValueA
 * fills with ANSI copies of its strings. */
uint32_t gta2_ver_info_size(uint32_t res_size);

/* GetFileVersionInfoA's copy: up to cap bytes of the resource into out, then
 * "FE2X" just past the block when the buffer holds it. Returns the bytes
 * copied. */
uint32_t gta2_ver_info_copy(const uint8_t *res, uint32_t res_size, uint8_t *out, uint32_t cap);

/* 1 if a block is the 16-bit form (its key's first byte where the 32-bit
 * form has wType). avail must be at least 6. */
int gta2_ver_is16(const uint8_t *block);

/* VerQueryValue's walk from the root of a block whose first avail bytes may
 * be read: sub is a path of keys between backslashes, matched without case
 * ("\\" or "" or NULL the root, whose value is VS_FIXEDFILEINFO;
 * "\\VarFileInfo\\Translation"; "\\StringFileInfo\\040904B0\\ProductVersion").
 * Returns 1 with the value's offset in the block, wValueLength (characters
 * for text in the 32-bit form, else bytes) and wType (1 text, 0 binary; 0 in
 * the 16-bit form); 0 when a key is missing or the tree is malformed. */
int gta2_ver_query(const uint8_t *block, uint32_t avail, const char *sub, uint32_t *off, uint32_t *len, int *text);

/* VerQueryValueA's ANSI copy of a 32-bit block's text value of wchars
 * characters at offset off: into block + wLength + 4 + off (the room
 * gta2_ver_info_size counts), at most wLength - off bytes, a character past
 * Latin-1 as '?'. Returns the bytes written. */
uint32_t gta2_ver_text_ansi(uint8_t *block, uint32_t off, uint32_t wchars);

#endif
