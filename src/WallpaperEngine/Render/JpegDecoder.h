#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A JPEG decoded the way Wallpaper Engine's FreeImage does it (IJG libjpeg 10, the same pixels as the 9c of WE 2.8,
 * with its defaults: the accurate integer IDCT and chroma upsampled through the scaled IDCT), as 4 byte RGBA rows top
 * first, alpha 255. Returns a malloc'd buffer (free it), NULL for a file it cannot decode or one with a side past
 * maxSide (0: no limit), whose size is still given then
 */
unsigned char* lweDecodeJpeg (const unsigned char* data, size_t size, int maxSide, int* width, int* height);

#ifdef __cplusplus
}
#endif
