#include <algorithm>
#include <cstdlib>

#include <lz4.h>
#include <nlohmann/json.hpp>

#include "TextureParser.h"
#include "WallpaperEngine/Data/Assets/Texture.h"
#include "WallpaperEngine/Logging/Log.h"

using namespace WallpaperEngine::Data::Assets;
using namespace WallpaperEngine::Data::Parsers;

namespace {
// after a skipped mip 0 the sprite frame rectangles (x, y, both widths and heights, not the number
// or the time) are halved to match the half sized levels
void halveFrames (Texture& texture) {
    for (const auto& frame : texture.frames) {
	frame->x *= 0.5f;
	frame->y *= 0.5f;
	frame->width1 *= 0.5f;
	frame->width2 *= 0.5f;
	frame->height1 *= 0.5f;
	frame->height2 *= 0.5f;
    }
}
}

TextureUniquePtr TextureParser::parse (const BinaryReader& file, const bool skipTopMip) {
    auto result = std::make_unique<Texture> ();
    const std::string magic = file.nextNullTerminatedString ();

    // TEXV0004 is an untagged v0 TEXI + v0 TEXB, TEXV0005 tagged sections whose last four
    // digits are the version, stopping at the first unknown tag
    if (magic == "TEXV0004") {
	parseTextureHeader (*result, file, 0);
	parseContainer (*result, file, 0, skipTopMip);
	return result;
    }

    if (magic != "TEXV0005") {
	sLog.exception ("unexpected texture container type: ", magic);
    }

    while (file.base ().peek () != std::char_traits<char>::eof ()) {
	const std::string tag = file.nextNullTerminatedString ();
	const uint32_t version = tag.size () > 4
	    ? static_cast<uint32_t> (static_cast<int> (std::strtol (tag.c_str () + 4, nullptr, 10)))
	    : 0;

	if (tag.starts_with ("TEXI")) {
	    parseTextureHeader (*result, file, version);
	} else if (tag.starts_with ("TEXB")) {
	    parseContainer (*result, file, version, skipTopMip);
	} else if (tag.starts_with ("TEXS")) {
	    parseAnimations (*result, file, version);
	} else {
	    break;
	}
    }

    if (result->topMipSkipped) {
	halveFrames (*result);
    }

    return result;
}

MipmapSharedPtr TextureParser::parseMipmap (const BinaryReader& file, const Texture& header, const bool skip) {
    auto result = std::make_shared<Mipmap> ();

    result->width = file.nextUInt32 ();
    result->height = file.nextUInt32 ();

    // volume textures (image filter LUTs)
    if (header.flags & TextureFlags_Volume) {
	result->depth = file.nextUInt32 ();
    }

    if (header.containerVersion >= 2) {
	result->compression = file.nextUInt32 ();
	result->uncompressedSize = file.nextInt ();
    }

    result->compressedSize = file.nextInt ();

    if ((result->compression & 1) == 0) {
	// misnamed: in uncompressed files compressedSize actually holds the file length
	result->uncompressedSize = result->compressedSize;
    }

    // the sizes are the file's word, don't allocate (up to 2 GB) what it can't back. An LZ4 block never expands past
    // 255:1, so a bigger claim is a lie too
    const bool compressed = (result->compression & 1) != 0;

    if (result->compressedSize < 0 || result->uncompressedSize < 0
	|| !file.fits (static_cast<uint64_t> (result->compressedSize), 1)
	|| (compressed
	    && static_cast<uint64_t> (result->uncompressedSize)
		> static_cast<uint64_t> (result->compressedSize) * 255 + 1024)) {
	sLog.exception (
	    "Texture mipmap claims ", result->compressedSize, " bytes (", result->uncompressedSize,
	    " unpacked), the file holds ", file.remaining ()
	);
    }

    if (skip) {
	file.base ().ignore (result->compressedSize);
	return result;
    }

    result->uncompressedData = std::unique_ptr<char[]> (new char[result->uncompressedSize]);

    if (result->compression & 1) {
	result->compressedData = std::unique_ptr<char[]> (new char[result->compressedSize]);
	file.next (result->compressedData.get (), result->compressedSize);
	int bytes = LZ4_decompress_safe (
	    result->compressedData.get (), result->uncompressedData.get (), result->compressedSize,
	    result->uncompressedSize
	);

	result->compressedData.reset ();

	if (bytes < 0) {
	    sLog.exception ("Cannot decompress texture data, LZ4_decompress_safe returned an error");
	}

	std::fill (
	    result->uncompressedData.get () + bytes, result->uncompressedData.get () + result->uncompressedSize, 0
	);
    } else {
	file.next (result->uncompressedData.get (), result->uncompressedSize);
    }

    return result;
}

void TextureParser::parseMipmapPatches (Mipmap& mipmap, const BinaryReader& file) {
    const uint32_t groupCount = file.nextUInt32 ();

    if (!file.fits (groupCount, sizeof (uint32_t))) {
	sLog.exception ("Texture lists ", groupCount, " patch groups, more than the file holds");
    }

    for (uint32_t group = 0; group < groupCount; group++) {
	const uint32_t patchCount = file.nextUInt32 ();

	if (!file.fits (patchCount, 8 * sizeof (uint32_t))) {
	    sLog.exception ("Texture group lists ", patchCount, " patches, more than the file holds");
	}

	for (uint32_t index = 0; index < patchCount; index++) {
	    MipmapPatch patch;

	    std::ignore = file.nextUInt32 ();
	    patch.key = file.nextUInt32 ();
	    patch.x = file.nextUInt32 ();
	    patch.y = file.nextUInt32 ();
	    patch.width = file.nextUInt32 ();
	    patch.height = file.nextUInt32 ();
	    patch.format = file.nextInt ();

	    const uint32_t dataSize = file.nextUInt32 ();

	    if (!file.fits (dataSize, 1)) {
		sLog.exception ("Texture patch claims ", dataSize, " bytes, the file holds ", file.remaining ());
	    }

	    patch.data.resize (dataSize);
	    file.next (patch.data.data (), patch.data.size ());
	    mipmap.patches.push_back (std::move (patch));
	}
    }
}

FrameSharedPtr TextureParser::parseFrameV1 (const BinaryReader& file) {
    auto result = std::make_shared<Frame> ();

    result->frameNumber = file.nextUInt32 ();
    result->frametime = file.nextFloat ();
    // signed: a frame packed on its side has a negative width2 or height2
    result->x = static_cast<float> (file.nextInt ());
    result->y = static_cast<float> (file.nextInt ());
    result->width1 = static_cast<float> (file.nextInt ());
    result->width2 = static_cast<float> (file.nextInt ());
    result->height2 = static_cast<float> (file.nextInt ());
    result->height1 = static_cast<float> (file.nextInt ());

    return result;
}

FrameSharedPtr TextureParser::parseFrame (const BinaryReader& file) {
    auto result = std::make_shared<Frame> ();

    result->frameNumber = file.nextUInt32 ();
    result->frametime = file.nextFloat ();
    result->x = file.nextFloat ();
    result->y = file.nextFloat ();
    result->width1 = file.nextFloat ();
    result->width2 = file.nextFloat ();
    result->height2 = file.nextFloat ();
    result->height1 = file.nextFloat ();

    return result;
}

TextureMap TextureParser::parseTextureMap (const JSON& it) {
    if (!it.is_array ()) {
	return {};
    }

    TextureMap result = {};
    int textureIndex = -1;

    for (const auto& cur : it) {
	textureIndex++;

	if (cur.is_null ()) {
	    continue;
	}

	if (cur.is_object ()) {
	    const auto nameIt = cur.find ("name");
	    if (nameIt != cur.end () && nameIt->is_string ()) {
		result.emplace (textureIndex, nameIt->get<std::string> ());
	    }
	} else if (cur.is_string ()) {
	    std::string texName = cur;
	    if (!texName.empty ()) {
		result.emplace (textureIndex, texName);
	    }
	}
    }

    return result;
}

// unknown formats are RGBA8 at upload
TextureFormat TextureParser::parseTextureFormat (uint32_t value) { return static_cast<TextureFormat> (value); }

void TextureParser::parseTextureHeader (Texture& header, const BinaryReader& file, const uint32_t version) {
    header.format = parseTextureFormat (file.nextUInt32 ());
    header.flags = parseTextureFlags (file.nextUInt32 ());
    header.textureWidth = file.nextUInt32 ();
    header.textureHeight = file.nextUInt32 ();
    header.width = file.nextUInt32 ();
    header.height = file.nextUInt32 ();

    if (header.flags & TextureFlags_Volume) {
	header.depth = file.nextUInt32 ();
    }

    if (version >= 1) {
	std::ignore = file.nextUInt32 ();
    }
}

// v1 adds the image count, v2 per mip compression, v3 FreeImage format, v4 conditions
void TextureParser::parseContainer (
    Texture& header, const BinaryReader& file, const uint32_t version, const bool skipTopMip
) {
    header.containerVersion = version;
    header.imageCount = version >= 1 ? file.nextUInt32 () : 1;

    if (version >= 3) {
	header.freeImageFormat = parseFIF (file.nextUInt32 ());

	// no power of two padding for encoded images
	if (header.freeImageFormat != FIF_UNKNOWN) {
	    header.textureWidth = header.width;
	    header.textureHeight = header.height;
	}
    }

    const uint32_t conditionCount = version >= 4 ? file.nextUInt32 () : 0;

    if (!file.fits (conditionCount, 3 * sizeof (uint32_t) + 1) || !file.fits (header.imageCount, sizeof (uint32_t))) {
	sLog.exception (
	    "Texture claims ", header.imageCount, " images and ", conditionCount,
	    " conditions, more than the file holds"
	);
    }

    for (uint32_t index = 0; index < conditionCount; index++) {
	TextureCondition condition;

	condition.group = file.nextUInt32 ();
	condition.key = file.nextUInt32 ();
	condition.flags = file.nextUInt32 ();
	condition.json = file.nextNullTerminatedString ();
	header.conditions.push_back (std::move (condition));
    }

    for (uint32_t image = 0; image < header.imageCount; image++) {
	const uint32_t mipmapCount = file.nextUInt32 ();
	MipmapList mipmaps;

	if (!file.fits (mipmapCount, 3 * sizeof (uint32_t))) {
	    sLog.exception ("Texture image lists ", mipmapCount, " mipmaps, more than the file holds");
	}

	// the original's texture loader leaves the largest level out of every image that has more than one when the
	// scene renders at half or quarter resolution (a7 & 2). Conditional patches address the
	// full size level and encoded images are sized by it, those are read as they are
	const bool skipFirst
	    = skipTopMip && mipmapCount > 1 && conditionCount == 0 && header.freeImageFormat == FIF_UNKNOWN;

	for (uint32_t mipmap = 0; mipmap < mipmapCount; mipmap++) {
	    if (skipFirst && mipmap == 0) {
		parseMipmap (file, header, true);
		header.topMipSkipped = true;
		continue;
	    }

	    mipmaps.emplace_back (parseMipmap (file, header));

	    // present whenever there are conditions, even empty
	    if (conditionCount > 0) {
		parseMipmapPatches (*mipmaps.back (), file);
	    }
	}

	header.images.emplace (image, mipmaps);
    }

    if (header.images.empty ()
	|| std::ranges::any_of (header.images, [] (const auto& image) { return image.second.empty (); })) {
	sLog.exception ("Texture has no image data");
    }
}

// v1 has integer frame rects, v3+ stores the frame size after the count
void TextureParser::parseAnimations (Texture& header, const BinaryReader& file, const uint32_t version) {
    header.animatedVersion = version;

    uint32_t frameCount = file.nextUInt32 ();

    if (!file.fits (frameCount, 8 * sizeof (uint32_t))) {
	sLog.exception ("Texture lists ", frameCount, " animation frames, more than the file holds");
    }

    if (version >= 3) {
	header.gifWidth = file.nextUInt32 ();
	header.gifHeight = file.nextUInt32 ();
    } else {
	header.gifWidth = header.width;
	header.gifHeight = header.height;
    }

    while (frameCount-- > 0) {
	if (version == 1) {
	    header.frames.push_back (parseFrameV1 (file));
	} else {
	    header.frames.push_back (parseFrame (file));
	}
    }
}

uint32_t TextureParser::parseTextureFlags (uint32_t value) { return value & TextureFlags_All; }

FIF TextureParser::parseFIF (uint32_t value) {
    // every format from FIF_UNKNOWN (-1) to FIF_JXR is known, there are no gaps in between
    const auto format = static_cast<int32_t> (value);

    if (format < FIF_UNKNOWN || format > FIF_JXR) {
	sLog.exception ("unknown free image format: ", value);
    }

    return static_cast<FIF> (value);
}
