#pragma once
#include <stdint.h>

/* Write an 8-bit RGB PNG (uncompressed deflate, no zlib needed). Returns 0 on success. */
int png_write_rgb(const char *path, const uint8_t *rgb, int w, int h);
