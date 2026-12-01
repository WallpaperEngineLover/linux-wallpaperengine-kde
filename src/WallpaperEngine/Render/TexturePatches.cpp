#include "TexturePatches.h"

#include "ImageDecoder.h"
#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Parsers/TextureParser.h"

#include <algorithm>
#include <cstring>
#include <lz4.h>
#include <map>
#include <set>
#include <stb_image.h>
#include <vector>

using namespace WallpaperEngine::Data::Assets;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Data::Parsers;

namespace WallpaperEngine::Render::TexturePatches {
std::optional<TextureCondition> parseTextureCondition (const std::string& json) {
    const auto parsed = JSON::parse (json, nullptr, false);

    if (!parsed.is_object () || !parsed.contains ("condition")) {
	return std::nullopt;
    }

    const auto& condition = parsed["condition"];

    if (condition.is_string ()) {
	return TextureCondition { .name = condition.get<std::string> () };
    }

    if (condition.is_object () && condition.contains ("name") && condition["name"].is_string ()
	&& condition.contains ("condition") && condition["condition"].is_string ()) {
	return TextureCondition { .name = condition["name"].get<std::string> (),
				  .wanted = condition["condition"].get<std::string> () };
    }

    return std::nullopt;
}

// sub_140174A60: a plain name needs a true bool property, the object form a string property equal to it
bool conditionHolds (const std::string& json, const Project& project) {
    const auto condition = parseTextureCondition (json);

    if (!condition.has_value ()) {
	return false;
    }

    const auto property = project.properties.find (condition->name);

    if (property == project.properties.end ()) {
	return false;
    }

    if (!condition->wanted.has_value ()) {
	return property->second->getType () == DynamicValue::Boolean && property->second->getBool ();
    }

    return property->second->getType () == DynamicValue::String && property->second->getString () == *condition->wanted;
}

// how many bytes of patch pixels blit reads, WE doesn't check it
size_t patchSize (const uint32_t format, const uint32_t flags, const MipmapPatch& patch) {
    const size_t width = patch.width;
    const size_t lastBlockRow = (patch.height - 1) / 4 * 4;

    if (flags & 1) {
	return 4 * width * patch.height;
    }

    switch (format) {
	case TextureFormat_ARGB8888:
	    return 4 * width * patch.height;
	case TextureFormat_DXT5:
	case TextureFormat_DXT3:
	    return lastBlockRow * width + 4 * width;
	case TextureFormat_DXT1:
	    return ((lastBlockRow * width) >> 1) + 2 * width;
	case TextureFormat_RG88:
	    return 2 * width * patch.height;
	case TextureFormat_R8:
	    return width * patch.height;
	default:
	    return 0;
    }
}

// the byte after the last one blit writes into the mipmap, for the block compressed formats (the others stay inside
// their rectangle, which is checked); a patch whose y is not a multiple of 4 reaches up to three rows past the mipmap
size_t
patchWriteEnd (const uint32_t format, const uint32_t flags, const MipmapPatch& patch, const uint32_t targetWidth) {
    if ((flags & 1) != 0 || patch.height == 0) {
	return 0;
    }

    const size_t width = targetWidth;
    const size_t lastRow = (static_cast<size_t> (patch.height) - 1) / 4 * 4;

    switch (format) {
	case TextureFormat_DXT5:
	case TextureFormat_DXT3:
	    return width * (lastRow + patch.y) + 4 * static_cast<size_t> (patch.x)
		+ 4 * static_cast<size_t> (patch.width);
	case TextureFormat_DXT1:
	    return ((width * (lastRow + patch.y) + 4 * static_cast<size_t> (patch.x)) >> 1)
		+ 2 * static_cast<size_t> (patch.width);
	default:
	    return 0;
    }
}

// wallpaper64.exe 2.8.42 sub_14015C480
void blit (
    const uint32_t format, const uint32_t flags, const MipmapPatch& patch, const unsigned char* source,
    unsigned char* target, const uint32_t targetWidth
) {
    if (flags & 1) {
	if (format != TextureFormat_ARGB8888) {
	    return;
	}

	for (uint32_t row = 0; row < patch.height; row++) {
	    for (uint32_t column = 0; column < patch.width; column++) {
		uint32_t src;
		uint32_t dst;
		unsigned char* out
		    = target + 4 * (column + patch.x + static_cast<size_t> (targetWidth) * (row + patch.y));

		memcpy (&src, source + 4 * (column + static_cast<size_t> (row) * patch.width), 4);
		memcpy (&dst, out, 4);

		const uint32_t alpha = src >> 24;
		const uint32_t green
		    = static_cast<uint16_t> ((dst & 0xFF00) + ((alpha * ((src & 0xFF00) - (dst & 0xFF00))) >> 8))
		    & 0xFF00;
		const uint32_t redBlue
		    = ((dst & 0xFF00FF) + ((alpha * ((src & 0xFF00FF) - (dst & 0xFF00FF))) >> 8)) & 0xFF00FF;
		const uint32_t result = (std::max (dst >> 24, alpha) << 24) | green | redBlue;

		memcpy (out, &result, 4);
	    }
	}

	return;
    }

    const size_t width = targetWidth;

    switch (format) {
	case TextureFormat_ARGB8888:
	    for (size_t row = 0; row < patch.height; row++) {
		memcpy (
		    target + 4 * (patch.x + width * (row + patch.y)), source + 4 * row * patch.width, 4 * patch.width
		);
	    }
	    break;
	case TextureFormat_DXT5:
	case TextureFormat_DXT3:
	    for (size_t row = 0; row < patch.height; row += 4) {
		memcpy (target + width * (row + patch.y) + 4 * patch.x, source + row * patch.width, 4 * patch.width);
	    }
	    break;
	case TextureFormat_DXT1:
	    for (size_t row = 0; row < patch.height; row += 4) {
		memcpy (
		    target + ((width * (row + patch.y) + 4 * patch.x) >> 1), source + ((row * patch.width) >> 1),
		    2 * patch.width
		);
	    }
	    break;
	case TextureFormat_RG88:
	    for (size_t row = 0; row < patch.height; row++) {
		memcpy (
		    target + 2 * (patch.x + width * (row + patch.y)), source + 2 * row * patch.width, 2 * patch.width
		);
	    }
	    break;
	case TextureFormat_R8:
	    for (size_t row = 0; row < patch.height; row++) {
		memcpy (target + patch.x + width * (row + patch.y), source + row * patch.width, patch.width);
	    }
	    break;
	default:
	    break;
    }
}

using PatchList = std::vector<std::pair<const MipmapPatch*, uint32_t>>;

PatchList selectedPatches (const Mipmap& mipmap, const std::map<uint32_t, uint32_t>& selected) {
    PatchList patches;

    for (const auto& patch : mipmap.patches) {
	if (const auto flags = selected.find (patch.key); flags != selected.end ()) {
	    patches.emplace_back (&patch, flags->second);
	}
    }

    // only the last replacing patch matters, WE keeps the one before it too (applied, then thrown away)
    for (size_t index = patches.size (); index-- > 1;) {
	if (patches[index].second & 2) {
	    patches.erase (patches.begin (), patches.begin () + static_cast<long> (index - 1));
	    break;
	}
    }

    return patches;
}

bool mipmapPixels (const Mipmap& mipmap, bool native, std::vector<unsigned char>& pixels) {
    if (!native) {
	pixels.assign (mipmap.uncompressedData.get (), mipmap.uncompressedData.get () + mipmap.uncompressedSize);

	return true;
    }

    int width = 0;
    int height = 0;
    stbi_uc* decoded = decodeImageRGBA (mipmap.uncompressedData.get (), mipmap.uncompressedSize, width, height);

    if (decoded == nullptr || width != static_cast<int> (mipmap.width) || height != static_cast<int> (mipmap.height)) {
	stbi_image_free (decoded);

	return false;
    }

    pixels.assign (decoded, decoded + static_cast<size_t> (width) * height * 4);
    stbi_image_free (decoded);

    return true;
}

bool patchPixels (const Mipmap& mipmap, const MipmapPatch& patch, bool native, std::vector<unsigned char>& source) {
    const size_t size = 4 * static_cast<size_t> (patch.width) * patch.height;

    if (mipmap.compression == 1) {
	source.resize (size);

	return LZ4_decompress_safe (
		   patch.data.data (), reinterpret_cast<char*> (source.data ()), static_cast<int> (patch.data.size ()),
		   static_cast<int> (size)
	       )
	    >= 0;
    }

    if (!native) {
	source.assign (patch.data.begin (), patch.data.end ());

	return true;
    }

    int width = 0;
    int height = 0;
    stbi_uc* decoded = decodeImageRGBA (patch.data.data (), patch.data.size (), width, height);

    if (decoded == nullptr || width != static_cast<int> (patch.width) || height != static_cast<int> (patch.height)) {
	stbi_image_free (decoded);

	return false;
    }

    source.assign (decoded, decoded + size);
    stbi_image_free (decoded);

    return true;
}

void paintPatches (
    const Mipmap& mipmap, const PatchList& patches, uint32_t format, bool native, std::vector<unsigned char>& pixels
) {
    for (const auto& [patch, flags] : patches) {
	if (flags & 2) {
	    // the patch's raw data becomes the mipmap, it has to cover what the upload reads
	    if (patch->data.size () >= pixels.size ()) {
		pixels.assign (patch->data.begin (), patch->data.end ());
	    }
	    break;
	}

	if (patch->width == 0 || patch->height == 0 || static_cast<uint64_t> (patch->x) + patch->width > mipmap.width
	    || static_cast<uint64_t> (patch->y) + patch->height > mipmap.height || patch->data.empty ()) {
	    continue;
	}

	// the rectangle lies inside the mipmap, which has to be there in full before a source as big as the rectangle
	// is allocated
	if (pixels.size () < patchSize (format, 0, { .width = mipmap.width, .height = mipmap.height })) {
	    continue;
	}

	std::vector<unsigned char> source;

	if (!patchPixels (mipmap, *patch, native, source)) {
	    continue;
	}

	if (source.size () < patchSize (format, flags, *patch)
	    || pixels.size () < patchSize (format, 0, { .width = mipmap.width, .height = mipmap.height })
	    || patchWriteEnd (format, flags, *patch, mipmap.width) > pixels.size ()) {
	    continue;
	}

	blit (format, flags, *patch, source.data (), pixels.data (), mipmap.width);
    }
}

// TEXB0004 conditional patches: the parser (sub_14015C8D0) picks the patches of the conditions that hold, the texture
// job (sub_1400CE760) paints them over the decoded mipmap
void apply (Texture& texture, const Project& project) {
    if (texture.conditions.empty ()) {
	return;
    }

    std::set<uint32_t> groups;
    std::map<uint32_t, uint32_t> selected;

    for (const auto& condition : texture.conditions) {
	if (!conditionHolds (condition.json, project) || !groups.insert (condition.group).second) {
	    continue;
	}

	selected[condition.key] = condition.flags;
    }

    const bool native = texture.freeImageFormat != FIF_UNKNOWN;
    const uint32_t format = native ? TextureFormat_ARGB8888 : texture.format;

    for (auto& mipmaps : texture.images | std::views::values) {
	for (const auto& mipmap : mipmaps) {
	    const PatchList patches = selectedPatches (*mipmap, selected);
	    std::vector<unsigned char> pixels;

	    if (patches.empty () || !mipmapPixels (*mipmap, native, pixels)) {
		continue;
	    }

	    paintPatches (*mipmap, patches, format, native, pixels);

	    if (native) {
		mipmap->composedPixels = std::move (pixels);
	    } else {
		mipmap->uncompressedSize = static_cast<int> (pixels.size ());
		mipmap->uncompressedData = std::make_unique<char[]> (pixels.size ());
		memcpy (mipmap->uncompressedData.get (), pixels.data (), pixels.size ());
	    }
	}
    }
}
}
