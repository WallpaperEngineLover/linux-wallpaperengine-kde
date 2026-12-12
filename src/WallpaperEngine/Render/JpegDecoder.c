#include "JpegDecoder.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jpeglib.h"

struct ErrorManager {
    struct jpeg_error_mgr base;
    jmp_buf escape;
};

// libjpeg's own handler ends the process
static void leave (j_common_ptr info) { longjmp (((struct ErrorManager*)info->err)->escape, 1); }

static void quiet (j_common_ptr info, int level) { (void)info, (void)level; }

unsigned char* lweDecodeJpeg (const unsigned char* data, size_t size, int maxSide, int* width, int* height) {
    struct jpeg_decompress_struct info;
    struct ErrorManager errors;
    unsigned char* volatile pixels = NULL;
    unsigned char* volatile row = NULL;

    *width = 0;
    *height = 0;

    if (data == NULL || size < 4 || size > (size_t)0xFFFFFFFFu) {
	return NULL;
    }

    info.err = jpeg_std_error (&errors.base);
    errors.base.error_exit = leave;
    errors.base.emit_message = quiet;

    if (setjmp (errors.escape)) {
	goto fail;
    }

    jpeg_create_decompress (&info);
    jpeg_mem_src (&info, data, (unsigned long)size);

    if (jpeg_read_header (&info, TRUE) != JPEG_HEADER_OK) {
	goto fail;
    }

    // stb cannot read the size of every JPEG libjpeg decodes (arithmetic coding), the limit is checked here too
    if (maxSide > 0 && (info.image_width > (JDIMENSION)maxSide || info.image_height > (JDIMENSION)maxSide)) {
	*width = (int)info.image_width;
	*height = (int)info.image_height;
	goto fail;
    }

    // CMYK and YCCK stay as they are in libjpeg: leave those to the other decoder
    if (info.jpeg_color_space == JCS_CMYK || info.jpeg_color_space == JCS_YCCK) {
	goto fail;
    }

    info.out_color_space = info.jpeg_color_space == JCS_GRAYSCALE ? JCS_GRAYSCALE : JCS_RGB;
    jpeg_start_decompress (&info);

    const size_t w = info.output_width;
    const size_t h = info.output_height;
    const int channels = info.output_components;

    if (w == 0 || h == 0 || w > 65535 || h > 65535 || (channels != 1 && channels != 3)) {
	goto fail;
    }

    pixels = malloc (w * h * 4);
    row = malloc (w * (size_t)channels);

    if (pixels == NULL || row == NULL) {
	goto fail;
    }

    while (info.output_scanline < h) {
	JSAMPROW rows[1] = { row };
	unsigned char* out = pixels + (size_t)info.output_scanline * w * 4;

	jpeg_read_scanlines (&info, rows, 1);

	for (size_t x = 0; x < w; x++) {
	    const unsigned char* in = row + x * (size_t)channels;
	    out[4 * x] = in[0];
	    out[4 * x + 1] = in[channels == 3 ? 1 : 0];
	    out[4 * x + 2] = in[channels == 3 ? 2 : 0];
	    out[4 * x + 3] = 255;
	}
    }

    jpeg_finish_decompress (&info);
    jpeg_destroy_decompress (&info);
    free (row);
    *width = (int)w;
    *height = (int)h;
    return pixels;

fail:
    jpeg_destroy_decompress (&info);
    free (pixels);
    free (row);
    return NULL;
}
