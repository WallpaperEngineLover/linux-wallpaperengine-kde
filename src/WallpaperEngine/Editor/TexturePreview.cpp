#include "TexturePreview.h"
#include "Bc7Encoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <sstream>
#include <stdexcept>

#include "WallpaperEngine/Data/Assets/Texture.h"
#include "WallpaperEngine/Data/Parsers/TextureParser.h"
#include "WallpaperEngine/Data/Utils/BinaryReader.h"
#include "WallpaperEngine/Render/ImageDecoder.h"

namespace WallpaperEngine::Editor {
namespace {
    struct Colour {
	uint8_t r, g, b, a;
    };

    Colour fromRgb565 (uint16_t value) {
	const uint8_t r = (value >> 11) & 31;
	const uint8_t g = (value >> 5) & 63;
	const uint8_t b = value & 31;

	return { static_cast<uint8_t> ((r << 3) | (r >> 2)), static_cast<uint8_t> ((g << 2) | (g >> 4)),
		 static_cast<uint8_t> ((b << 3) | (b >> 2)), 255 };
    }

    // the four colours of a DXT colour block; `opaque` forces the four colour mode of DXT3 / DXT5, DXT1 may have a
    // transparent fourth colour
    void colourBlock (const uint8_t* block, bool opaque, Colour out[4]) {
	uint16_t c0, c1;

	std::memcpy (&c0, block, 2);
	std::memcpy (&c1, block + 2, 2);
	out[0] = fromRgb565 (c0);
	out[1] = fromRgb565 (c1);

	if (c0 > c1 || opaque) {
	    out[2] = { static_cast<uint8_t> ((2 * out[0].r + out[1].r) / 3),
		       static_cast<uint8_t> ((2 * out[0].g + out[1].g) / 3),
		       static_cast<uint8_t> ((2 * out[0].b + out[1].b) / 3), 255 };
	    out[3] = { static_cast<uint8_t> ((out[0].r + 2 * out[1].r) / 3),
		       static_cast<uint8_t> ((out[0].g + 2 * out[1].g) / 3),
		       static_cast<uint8_t> ((out[0].b + 2 * out[1].b) / 3), 255 };
	} else {
	    out[2]
		= { static_cast<uint8_t> ((out[0].r + out[1].r) / 2), static_cast<uint8_t> ((out[0].g + out[1].g) / 2),
		    static_cast<uint8_t> ((out[0].b + out[1].b) / 2), 255 };
	    out[3] = { 0, 0, 0, 0 };
	}
    }

    void alphaPalette (const uint8_t* block, uint8_t (&alphas)[8]) {
	alphas[0] = block[0];
	alphas[1] = block[1];

	for (int i = 2; i < 8; i++) {
	    alphas[i] = alphas[0] > alphas[1]
		? static_cast<uint8_t> (((8 - i) * alphas[0] + (i - 1) * alphas[1] + 3) / 7)
		: (i < 6 ? static_cast<uint8_t> (((6 - i) * alphas[0] + (i - 1) * alphas[1] + 2) / 5)
			 : (i == 6 ? 0 : 255));
	}
    }

    struct DxtBlock {
	Colour palette[4] {};
	uint8_t alphas[8] = {};
	uint32_t indices = 0;
	uint64_t alphaBits = 0;
    };

    DxtBlock readDxtBlock (const uint8_t* block, int kind) {
	DxtBlock out;
	const uint8_t* colours = kind == 1 ? block : block + 8;

	colourBlock (colours, kind != 1, out.palette);
	std::memcpy (&out.indices, colours + 4, 4);

	if (kind == 5) {
	    alphaPalette (block, out.alphas);

	    for (int i = 0; i < 6; i++) {
		out.alphaBits |= static_cast<uint64_t> (block[2 + i]) << (8 * i);
	    }
	}

	return out;
    }

    Colour dxtPixel (const DxtBlock& decoded, const uint8_t* block, int kind, int pixel) {
	Colour colour = decoded.palette[(decoded.indices >> (2 * pixel)) & 3];

	if (kind == 3) {
	    const uint8_t nibble = (block[pixel / 2] >> (4 * (pixel & 1))) & 15;

	    colour.a = static_cast<uint8_t> (nibble * 17);
	} else if (kind == 5) {
	    colour.a = decoded.alphas[(decoded.alphaBits >> (3 * pixel)) & 7];
	}

	return colour;
    }

    std::vector<uint8_t> decodeDxt (const uint8_t* data, size_t size, int width, int height, int kind) {
	const int blocksX = (width + 3) / 4;
	const int blocksY = (height + 3) / 4;
	const size_t blockBytes = kind == 1 ? 8 : 16;
	std::vector<uint8_t> out (static_cast<size_t> (width) * height * 4, 0);

	if (size < static_cast<size_t> (blocksX) * blocksY * blockBytes) {
	    return {};
	}

	for (int by = 0; by < blocksY; by++) {
	    for (int bx = 0; bx < blocksX; bx++) {
		const uint8_t* block = data + (static_cast<size_t> (by) * blocksX + bx) * blockBytes;
		const DxtBlock decoded = readDxtBlock (block, kind);

		for (int py = 0; py < 4; py++) {
		    for (int px = 0; px < 4; px++) {
			const int x = bx * 4 + px;
			const int y = by * 4 + py;

			if (x >= width || y >= height) {
			    continue;
			}

			const Colour colour = dxtPixel (decoded, block, kind, py * 4 + px);
			uint8_t* target = &out[(static_cast<size_t> (y) * width + x) * 4];

			target[0] = colour.r;
			target[1] = colour.g;
			target[2] = colour.b;
			target[3] = colour.a;
		    }
		}
	    }
	}

	return out;
    }

    std::vector<uint8_t> decodeBc7 (const uint8_t* data, size_t size, int width, int height) {
	const int blocksX = (width + 3) / 4;
	const int blocksY = (height + 3) / 4;

	if (size < static_cast<size_t> (blocksX) * blocksY * 16) {
	    return {};
	}

	std::vector<uint8_t> out (static_cast<size_t> (width) * height * 4);
	uint8_t pixels[16][4];

	for (int by = 0; by < blocksY; by++) {
	    for (int bx = 0; bx < blocksX; bx++) {
		const int columns = std::min (4, width - bx * 4);

		Bc7::decompressBlock (data + (static_cast<size_t> (by) * blocksX + bx) * 16, pixels);

		for (int row = 0; row < std::min (4, height - by * 4); row++) {
		    std::copy_n (
			pixels[row * 4], columns * 4, &out[((static_cast<size_t> (by) * 4 + row) * width + bx * 4) * 4]
		    );
		}
	    }
	}

	return out;
    }

    std::vector<uint8_t> greyToRgba (const uint8_t* data, size_t size, int width, int height, size_t stride) {
	const size_t pixels = static_cast<size_t> (width) * height;
	std::vector<uint8_t> rgba;

	if (size < pixels * stride) {
	    return rgba;
	}

	rgba.resize (pixels * 4);

	for (size_t i = 0; i < pixels; i++) {
	    rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = data[i * stride];
	    rgba[i * 4 + 3] = 255;
	}

	return rgba;
    }

    std::vector<uint8_t> twoChannels (const uint8_t* data, size_t size, int width, int height) {
	auto rgba = greyToRgba (data, size, width, height, 2);

	for (size_t i = 0; i * 4 < rgba.size (); i++) {
	    rgba[i * 4 + 1] = data[i * 2 + 1];
	    rgba[i * 4 + 2] = 0;
	}

	return rgba;
    }

    std::vector<uint8_t> decodeToRgba (
	Data::Assets::TextureFormat format, const uint8_t* data, size_t size, int width, int height, bool channels
    ) {
	switch (format) {
	    case Data::Assets::TextureFormat_ARGB8888:
		if (size >= static_cast<size_t> (width) * height * 4) {
		    return std::vector<uint8_t> (data, data + static_cast<size_t> (width) * height * 4);
		}

		return {};
	    case Data::Assets::TextureFormat_RG88:
		return channels ? twoChannels (data, size, width, height) : greyToRgba (data, size, width, height, 2);
	    case Data::Assets::TextureFormat_R8:
		return greyToRgba (data, size, width, height, 1);
	    case Data::Assets::TextureFormat_DXT1:
		return decodeDxt (data, size, width, height, 1);
	    case Data::Assets::TextureFormat_DXT3:
		return decodeDxt (data, size, width, height, 3);
	    case Data::Assets::TextureFormat_DXT5:
		return decodeDxt (data, size, width, height, 5);
	    case Data::Assets::TextureFormat_BC7:
		return decodeBc7 (data, size, width, height);
	    default:
		return {};
	}
    }
}

namespace {
    Data::Assets::TextureUniquePtr parsedTexture (const std::vector<uint8_t>& tex) {
	auto stream = std::make_shared<std::stringstream> (std::string (tex.begin (), tex.end ()));

	return Data::Parsers::TextureParser::parse (Data::Utils::BinaryReader (stream));
    }

    std::optional<TexturePicture>
    levelPicture (const Data::Assets::Texture& texture, const Data::Assets::Mipmap* mipmap, bool channels = false) {
	if (mipmap == nullptr || mipmap->uncompressedData == nullptr || mipmap->uncompressedSize <= 0) {
	    return std::nullopt;
	}

	TexturePicture picture;
	const auto* data = reinterpret_cast<const uint8_t*> (mipmap->uncompressedData.get ());
	const auto size = static_cast<size_t> (mipmap->uncompressedSize);

	picture.width = static_cast<int> (mipmap->width);
	picture.height = static_cast<int> (mipmap->height);

	if (texture.freeImageFormat != Data::Assets::FIF_UNKNOWN) {
	    int width = 0, height = 0;

	    if (stbi_uc* pixels = Render::decodeImageRGBA (data, size, width, height)) {
		picture.width = width;
		picture.height = height;
		picture.rgba.assign (pixels, pixels + static_cast<size_t> (width) * height * 4);
		stbi_image_free (pixels);
	    } else {
		picture.encoded.assign (data, data + size);
	    }

	    return picture;
	}

	if (picture.width <= 0 || picture.height <= 0 || picture.width > 16384 || picture.height > 16384) {
	    return std::nullopt;
	}

	picture.rgba = decodeToRgba (texture.format, data, size, picture.width, picture.height, channels);

	return picture.rgba.empty () ? std::nullopt : std::optional (std::move (picture));
    }
}

std::optional<TexturePicture> previewTexture (const std::vector<uint8_t>& tex, bool channels) {
    try {
	const auto texture = parsedTexture (tex);

	if (texture == nullptr || texture->images.empty () || texture->images.begin ()->second.empty ()) {
	    return std::nullopt;
	}

	auto level = levelPicture (*texture, texture->images.begin ()->second.begin ()->get (), channels);

	if (!level || texture->freeImageFormat != Data::Assets::FIF_UNKNOWN) {
	    return level;
	}

	// the mipmap is the padded size, the picture is the texture's own
	const int width = level->width, height = level->height;
	const int shownWidth = std::min (width, static_cast<int> (texture->width > 0 ? texture->width : width));
	const int shownHeight = std::min (height, static_cast<int> (texture->height > 0 ? texture->height : height));

	if (shownWidth <= 0 || shownHeight <= 0) {
	    return std::nullopt;
	}

	TexturePicture picture;

	picture.width = shownWidth;
	picture.height = shownHeight;
	picture.rgba.resize (static_cast<size_t> (shownWidth) * shownHeight * 4);

	for (int y = 0; y < shownHeight; y++) {
	    std::memcpy (
		&picture.rgba[static_cast<size_t> (y) * shownWidth * 4],
		&level->rgba[static_cast<size_t> (y) * width * 4], static_cast<size_t> (shownWidth) * 4
	    );
	}

	return picture;
    } catch (const std::exception&) {
	return std::nullopt;
    }
}

std::optional<TextureImage> mergedFrames (const std::vector<uint8_t>& tex) {
    const auto texture = parsedTexture (tex);

    if (texture == nullptr || texture->frames.size () < 2) {
	return std::nullopt;
    }

    if ((texture->flags & (Data::Assets::TextureFlags_Video | Data::Assets::TextureFlags_Volume)) != 0) {
	throw std::runtime_error ("puppet compiler: The puppet texture does not contain a supported image sheet.");
    }

    const auto width = static_cast<int> (texture->gifWidth), height = static_cast<int> (texture->gifHeight);

    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) {
	throw std::runtime_error ("puppet compiler: Invalid puppet source-sheet dimensions.");
    }

    std::map<uint32_t, TexturePicture> sheets;

    for (const auto& [index, levels] : texture->images) {
	auto level = levels.empty () ? std::nullopt : levelPicture (*texture, levels.front ().get ());

	if (!level || level->rgba.empty ()) {
	    throw std::runtime_error ("puppet compiler: The puppet texture could not be decoded.");
	}

	sheets.emplace (index, std::move (*level));
    }

    TextureImage out { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4) };

    for (const auto& frame : texture->frames) {
	const auto sheet = sheets.find (frame->frameNumber);

	if (sheet == sheets.end ()) {
	    throw std::runtime_error ("puppet compiler: The puppet texture does not contain a supported image sheet.");
	}

	const TexturePicture& pixels = sheet->second;

	for (int y = 0; y < height; y++) {
	    const float v = (static_cast<float> (y) + 0.5f) / static_cast<float> (height);

	    for (int x = 0; x < width; x++) {
		const float u = (static_cast<float> (x) + 0.5f) / static_cast<float> (width);
		const float fromX = std::floor (u * frame->width1 + frame->x + v * frame->height2);
		const float fromY = std::floor (u * frame->width2 + frame->y + v * frame->height1);

		if (!(fromX >= 0.0f && fromY >= 0.0f && fromX < static_cast<float> (pixels.width)
		      && fromY < static_cast<float> (pixels.height))) {
		    throw std::runtime_error (
			"puppet compiler: An animation frame extends outside the puppet texture."
		    );
		}

		const uint8_t* from
		    = &pixels.rgba[(static_cast<size_t> (fromY) * pixels.width + static_cast<size_t> (fromX)) * 4];
		uint8_t* to = &out.rgba[(static_cast<size_t> (y) * width + x) * 4];

		if (from[3] > to[3]) {
		    std::copy_n (from, 4, to);
		}
	    }
	}
    }

    return out;
}

TextureImage compiledPicture (const TextureImage& image, TextureOptions options) {
    options.mipmaps = false;
    options.variants.clear ();
    options.sourceFile = TextureOptions::SourceFile::Other;

    if (options.encoding == TextureEncoding::Rgba8888 && !options.crop && !options.cover) {
	return image;
    }

    auto picture = previewTexture (compileTexture (image, options));

    if (!picture || picture->rgba.empty ()) {
	throw std::runtime_error ("the compiled texture cannot be read back");
    }

    return { picture->width, picture->height, std::move (picture->rgba) };
}

std::optional<TextureInfo> describeTexture (const std::vector<uint8_t>& tex) {
    using namespace WallpaperEngine::Data;

    try {
	const auto texture = parsedTexture (tex);

	if (texture == nullptr || texture->images.empty ()) {
	    return std::nullopt;
	}

	TextureInfo info;

	info.width = static_cast<int> (texture->width);
	info.height = static_cast<int> (texture->height);
	info.paddedWidth = static_cast<int> (texture->textureWidth);
	info.paddedHeight = static_cast<int> (texture->textureHeight);
	info.mipmaps = static_cast<int> (texture->images.begin ()->second.size ());
	info.clampUvs = (texture->flags & Assets::TextureFlags_ClampUVs) != 0;
	info.clampU = (texture->flags & Assets::TextureFlags_ClampU) != 0;
	info.clampV = (texture->flags & Assets::TextureFlags_ClampV) != 0;
	info.mirrorU = (texture->flags & Assets::TextureFlags_MirrorU) != 0;
	info.mirrorV = (texture->flags & Assets::TextureFlags_MirrorV) != 0;
	info.pointFilter = (texture->flags & Assets::TextureFlags_NoInterpolation) != 0;
	info.animated = texture->isAnimated ();
	info.frameWidth = static_cast<int> (texture->gifWidth);
	info.frameHeight = static_cast<int> (texture->gifHeight);
	info.writable = texture->freeImageFormat == Assets::FIF_UNKNOWN || texture->freeImageFormat == Assets::FIF_PNG
	    || texture->freeImageFormat == Assets::FIF_JPEG;

	switch (texture->format) {
	    case Assets::TextureFormat_ARGB8888:
		info.encoding = TextureEncoding::Rgba8888;
		break;
	    case Assets::TextureFormat_DXT5:
		info.encoding = TextureEncoding::Dxt5;
		break;
	    case Assets::TextureFormat_DXT3:
		info.encoding = TextureEncoding::Dxt3;
		break;
	    case Assets::TextureFormat_DXT1:
		info.encoding = TextureEncoding::Dxt1;
		break;
	    case Assets::TextureFormat_BC7:
		info.encoding = TextureEncoding::Bc7;
		break;
	    case Assets::TextureFormat_RG88:
		info.encoding = TextureEncoding::Rg88;
		break;
	    case Assets::TextureFormat_R8:
		info.encoding = TextureEncoding::R8;
		break;
	    default:
		info.writable = false;
		break;
	}

	return info;
    } catch (const std::exception&) {
	return std::nullopt;
    }
}

TextureOptions optionsOf (const TextureInfo& info) {
    TextureOptions options;

    options.encoding = info.encoding;
    options.mipmaps = info.mipmaps > 1;
    options.clampUvs = info.clampUvs;
    options.clampU = info.clampU;
    options.clampV = info.clampV;
    options.mirrorU = info.mirrorU;
    options.mirrorV = info.mirrorV;
    options.pointFilter = info.pointFilter;

    return options;
}
}
