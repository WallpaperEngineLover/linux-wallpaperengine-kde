#include "TexturePreview.h"

#include <algorithm>
#include <cstring>
#include <sstream>

#include "WallpaperEngine/Data/Assets/Texture.h"
#include "WallpaperEngine/Data/Parsers/TextureParser.h"
#include "WallpaperEngine/Data/Utils/BinaryReader.h"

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
		? static_cast<uint8_t> (((8 - i) * alphas[0] + (i - 1) * alphas[1]) / 7)
		: (i < 6 ? static_cast<uint8_t> (((6 - i) * alphas[0] + (i - 1) * alphas[1]) / 5) : (i == 6 ? 0 : 255));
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

    std::vector<uint8_t>
    decodeToRgba (Data::Assets::TextureFormat format, const uint8_t* data, size_t size, int width, int height) {
	switch (format) {
	    case Data::Assets::TextureFormat_ARGB8888:
		if (size >= static_cast<size_t> (width) * height * 4) {
		    return std::vector<uint8_t> (data, data + static_cast<size_t> (width) * height * 4);
		}

		return {};
	    case Data::Assets::TextureFormat_RG88:
		return greyToRgba (data, size, width, height, 2);
	    case Data::Assets::TextureFormat_R8:
		return greyToRgba (data, size, width, height, 1);
	    case Data::Assets::TextureFormat_DXT1:
		return decodeDxt (data, size, width, height, 1);
	    case Data::Assets::TextureFormat_DXT3:
		return decodeDxt (data, size, width, height, 3);
	    case Data::Assets::TextureFormat_DXT5:
		return decodeDxt (data, size, width, height, 5);
	    default:
		return {};
	}
    }
}

std::optional<TexturePicture> previewTexture (const std::vector<uint8_t>& tex) {
    using namespace WallpaperEngine::Data;

    try {
	auto stream = std::make_shared<std::stringstream> (std::string (tex.begin (), tex.end ()));
	const auto texture = Parsers::TextureParser::parse (Utils::BinaryReader (stream));

	if (texture == nullptr || texture->images.empty () || texture->images.begin ()->second.empty ()) {
	    return std::nullopt;
	}

	const auto& mipmap = *texture->images.begin ()->second.begin ();

	if (mipmap == nullptr || mipmap->uncompressedData == nullptr || mipmap->uncompressedSize <= 0) {
	    return std::nullopt;
	}

	TexturePicture picture;
	const auto* data = reinterpret_cast<const uint8_t*> (mipmap->uncompressedData.get ());
	const auto size = static_cast<size_t> (mipmap->uncompressedSize);

	if (texture->freeImageFormat != Assets::FIF_UNKNOWN) {
	    picture.width = static_cast<int> (mipmap->width);
	    picture.height = static_cast<int> (mipmap->height);
	    picture.encoded.assign (data, data + size);

	    return picture;
	}

	const int width = static_cast<int> (mipmap->width);
	const int height = static_cast<int> (mipmap->height);

	if (width <= 0 || height <= 0 || width > 16384 || height > 16384) {
	    return std::nullopt;
	}

	const std::vector<uint8_t> rgba = decodeToRgba (texture->format, data, size, width, height);

	if (rgba.empty ()) {
	    return std::nullopt;
	}

	// the mipmap is the padded size, the picture is the texture's own
	const int shownWidth = std::min (width, static_cast<int> (texture->width > 0 ? texture->width : width));
	const int shownHeight = std::min (height, static_cast<int> (texture->height > 0 ? texture->height : height));

	picture.width = shownWidth;
	picture.height = shownHeight;
	picture.rgba.resize (static_cast<size_t> (shownWidth) * shownHeight * 4);

	for (int y = 0; y < shownHeight; y++) {
	    std::memcpy (
		&picture.rgba[static_cast<size_t> (y) * shownWidth * 4], &rgba[static_cast<size_t> (y) * width * 4],
		static_cast<size_t> (shownWidth) * 4
	    );
	}

	return picture;
    } catch (const std::exception&) {
	return std::nullopt;
    }
}

std::optional<TextureInfo> describeTexture (const std::vector<uint8_t>& tex) {
    using namespace WallpaperEngine::Data;

    try {
	auto stream = std::make_shared<std::stringstream> (std::string (tex.begin (), tex.end ()));
	const auto texture = Parsers::TextureParser::parse (Utils::BinaryReader (stream));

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
	info.pointFilter = (texture->flags & Assets::TextureFlags_NoInterpolation) != 0;
	info.animated = texture->isAnimated ();
	info.writable = texture->freeImageFormat == Assets::FIF_UNKNOWN;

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
}
