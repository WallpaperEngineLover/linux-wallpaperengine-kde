#include "FreeImageJpeg.h"

#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

extern "C" {
#include <jpeglib.h>
}

namespace WallpaperEngine::Editor {
namespace {
    struct Failure {
	jpeg_error_mgr manager;
	std::jmp_buf jump;
    };

    void fail (j_common_ptr info) { std::longjmp (reinterpret_cast<Failure*> (info->err)->jump, 1); }
}

std::vector<uint8_t> freeImageJpeg (const TextureImage& image) {
    if (image.width <= 0 || image.height <= 0
	|| image.rgba.size () != static_cast<size_t> (image.width) * static_cast<size_t> (image.height) * 4) {
	throw std::runtime_error ("jpeg: the picture has no pixels or the wrong size");
    }

    jpeg_compress_struct info {};
    Failure failure {};
    unsigned char* buffer = nullptr;
    unsigned long size = 0;
    std::vector<JSAMPLE> row (static_cast<size_t> (image.width) * 3);

    info.err = jpeg_std_error (&failure.manager);
    failure.manager.error_exit = fail;

    if (setjmp (failure.jump) != 0) {
	jpeg_destroy_compress (&info);
	std::free (buffer); //-V575

	throw std::runtime_error ("jpeg: the encoder failed");
    }

    jpeg_create_compress (&info);
    jpeg_mem_dest (&info, &buffer, &size);

    info.image_width = static_cast<JDIMENSION> (image.width);
    info.image_height = static_cast<JDIMENSION> (image.height);
    info.input_components = 3;
    info.in_color_space = JCS_RGB;

    jpeg_set_defaults (&info);

    info.optimize_coding = TRUE;
    // JPEG_BASELINE: no JFIF or other marker
    info.write_JFIF_header = FALSE;
    info.write_Adobe_marker = FALSE;
    info.comp_info[0].h_samp_factor = 2;
    info.comp_info[0].v_samp_factor = 2;
    info.comp_info[1].h_samp_factor = 1;
    info.comp_info[1].v_samp_factor = 1;
    info.comp_info[2].h_samp_factor = 1;
    info.comp_info[2].v_samp_factor = 1;

    jpeg_set_quality (&info, 100, TRUE);

    jpeg_start_compress (&info, TRUE);

    while (info.next_scanline < info.image_height) {
	const uint8_t* source = &image.rgba[static_cast<size_t> (info.next_scanline) * image.width * 4];

	for (int x = 0; x < image.width; x++) {
	    row[static_cast<size_t> (x) * 3] = source[static_cast<size_t> (x) * 4];
	    row[static_cast<size_t> (x) * 3 + 1] = source[static_cast<size_t> (x) * 4 + 1];
	    row[static_cast<size_t> (x) * 3 + 2] = source[static_cast<size_t> (x) * 4 + 2];
	}

	JSAMPROW line = row.data ();

	jpeg_write_scanlines (&info, &line, 1);
    }

    jpeg_finish_compress (&info);
    jpeg_destroy_compress (&info);

    std::vector<uint8_t> out (buffer, buffer + size);

    std::free (buffer);

    return out;
}
}
