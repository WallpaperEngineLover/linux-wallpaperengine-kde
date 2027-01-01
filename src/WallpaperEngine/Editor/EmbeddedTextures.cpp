#include "EmbeddedTextures.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>

namespace WallpaperEngine::Editor {
namespace {
    std::string fileNameOf (const std::string& path) {
	const size_t slash = path.find_last_of ('/');
	const size_t at = slash != std::string::npos ? slash : path.find_last_of ('\\');

	return at == std::string::npos ? path : path.substr (at + 1);
    }

    bool startsWith (const std::vector<uint8_t>& data, std::initializer_list<uint8_t> magic, size_t offset = 0) {
	return data.size () >= offset + magic.size ()
	    && std::equal (magic.begin (), magic.end (), data.begin () + offset);
    }

    // FreeImage_GetFileTypeFromMemory for the formats the editor takes, as the first extension of the format's list
    std::optional<std::string> formatOfBytes (const std::vector<uint8_t>& data) {
	if (startsWith (data, { 'B', 'M' })) {
	    return "bmp";
	}

	if (startsWith (data, { 0, 0, 1, 0 })) {
	    return "ico";
	}

	if (startsWith (data, { 0xFF, 0xD8, 0xFF })) {
	    return "jpg";
	}

	if (startsWith (data, { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A })) {
	    return "png";
	}

	static const char footer[] = "TRUEVISION-XFILE.";

	if (data.size () >= 26 && std::memcmp (data.data () + data.size () - 18, footer, sizeof (footer)) == 0) {
	    return "tga";
	}

	if (startsWith (data, { 'I', 'I', 42, 0 }) || startsWith (data, { 'M', 'M', 0, 42 })) {
	    return "tif";
	}

	if (startsWith (data, { '8', 'B', 'P', 'S' })) {
	    return "psd";
	}

	if (startsWith (data, { 'D', 'D', 'S', ' ' })) {
	    return "dds";
	}

	if (startsWith (data, { 'G', 'I', 'F', '8' })) {
	    return "gif";
	}

	// recognised, but not a picture the editor imports
	if (startsWith (data, { 'R', 'I', 'F', 'F' }) && startsWith (data, { 'W', 'E', 'B', 'P' }, 8)) {
	    return "webp";
	}

	return std::nullopt;
    }

    // FreeImage_GetFIFFromFilename on Assimp's format hint (the file name's extension of at most three letters,
    // "jpeg" as "jpg"), as its format's first extension
    std::optional<std::string> formatOfName (const std::string& fileName) {
	const std::string name = fileNameOf (fileName);
	const size_t dot = name.find_last_of ('.');

	if (dot == std::string::npos) {
	    return std::nullopt;
	}

	std::string hint = Data::Utils::lowerCase (name.substr (dot + 1));

	if (hint == "jpeg") {
	    hint = "jpg";
	}

	if (hint.size () > 3) {
	    return std::nullopt;
	}

	static const std::array<std::pair<const char*, const char*>, 12> lists = { {
	    { "bmp", "bmp" },
	    { "ico", "ico" },
	    { "jpg", "jpg" },
	    { "jif", "jpg" },
	    { "jpe", "jpg" },
	    { "png", "png" },
	    { "tga", "tga" },
	    { "tif", "tif" },
	    { "psd", "psd" },
	    { "psb", "psd" },
	    { "dds", "dds" },
	    { "gif", "gif" },
	} };

	for (const auto& [extension, first] : lists) {
	    if (hint == extension) {
		return std::string (first);
	    }
	}

	return std::nullopt;
    }
}

std::optional<size_t>
embeddedTextureFor (const std::vector<Assimp::EmbeddedTexture>& textures, const std::string& path) {
    if (path.empty ()) {
	return std::nullopt;
    }

    if (path[0] == '*') {
	size_t index = 0;
	const auto [end, error] = std::from_chars (path.data () + 1, path.data () + path.size (), index);

	if (error == std::errc () && index < textures.size ()) {
	    return index;
	}

	return std::nullopt;
    }

    const std::string wanted = fileNameOf (path);

    for (size_t index = 0; index < textures.size (); index++) {
	if (fileNameOf (textures[index].fileName) == wanted) {
	    return index;
	}
    }

    return std::nullopt;
}

std::optional<std::string> embeddedTextureName (const Assimp::EmbeddedTexture& texture, size_t index, bool normal) {
    std::optional<std::string> format = formatOfBytes (texture.data);

    if (!format) {
	format = formatOfName (texture.fileName);
    }

    static const char* const imported[]
	= { "png", "tga", "jpeg", "jpg", "jfif", "bmp", "psd", "ico", "gif", "dds", "tif", "tiff" };

    if (!format || std::none_of (std::begin (imported), std::end (imported), [&format] (const char* extension) {
	    return *format == extension;
	})) {
	return std::nullopt;
    }

    return std::string (normal ? "embedded_normal_" : "embedded_") + std::to_string (index) + "." + *format;
}
}
