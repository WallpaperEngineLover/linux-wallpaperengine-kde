#include "PackageWriter.h"

#include "ByteOut.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Data/Utils/LowerCase.h"

namespace WallpaperEngine::Editor {
std::string packedName (const std::string& path) {
    std::string name;

    for (const char c : path) {
	const char converted = c == '\\' ? '/' : c;

	if (converted == '/' && !name.empty () && name.back () == '/') {
	    continue;
	}

	name += converted;
    }

    return name;
}

bool isPictureName (const std::string& path) {
    static const std::set<std::string> PICTURES = { ".png",  ".jpg", ".jpeg", ".jfif", ".bmp",  ".gif", ".tga",
						    ".webp", ".ico", ".psd",  ".tif",  ".tiff", ".dds" };

    return PICTURES.contains (Data::Utils::lowerExtension (path));
}

bool isTextureSource (const std::string& path) {
    const std::string extension = Data::Utils::lowerExtension (path);

    return isPictureName (path) || extension == ".exr" || extension == ".tex-json";
}

const std::vector<std::string>& modelSourceExtensions () {
    static const std::vector<std::string> SOURCES
	= { ".obj", ".mtl", ".fbx", ".blend", ".dae", ".3ds", ".x", ".lxo", ".gltf", ".osmodel", ".osmodel.bin" };

    return SOURCES;
}

bool isModelSource (const std::string& path) {
    const std::string extension = Data::Utils::lowerExtension (path);

    return path.starts_with ("models/")
	&& (extension == ".bin"
	    || std::ranges::find (modelSourceExtensions (), extension) != modelSourceExtensions ().end ());
}

namespace {
    // models/<name>_puppet.json, what the .mdl next to it is compiled from
    bool isPuppetSource (const std::string& path, const std::vector<uint8_t>& bytes) {
	if (!path.starts_with ("models/") || !path.ends_with (".json")) {
	    return false;
	}

	const auto source = nlohmann::json::parse (bytes.begin (), bytes.end (), nullptr, false, true);

	return source.is_object () && source.contains ("puppet") && source["puppet"].is_object ();
    }

    // the import's options of a 3D model. An image layer's model can have the same name, that one has a material
    bool isModelOptions (const std::vector<uint8_t>& bytes) {
	const auto options = nlohmann::json::parse (bytes.begin (), bytes.end (), nullptr, false, true);

	return options.is_object () && !options.contains ("material");
    }
}

std::vector<uint8_t> writeProjectPackage (std::map<std::string, std::vector<uint8_t>> files) {
    std::vector<PackedFile> packed;
    std::set<std::string> options;

    for (const auto& [name, bytes] : files) {
	if (isModelSource (name)) {
	    options.insert (name.substr (0, name.rfind ('.')) + ".json");
	}
    }

    for (auto& [name, bytes] : files) {
	if (name != "project.json" && Data::Utils::lowerExtension (name) != ".pkg" && !isTextureSource (name)
	    && !isModelSource (name) && !(options.contains (name) && isModelOptions (bytes))
	    && !isPuppetSource (name, bytes)) {
	    packed.push_back ({ name, std::move (bytes) });
	}
    }

    return writePackage (packed);
}

std::vector<uint8_t> writePackage (const std::vector<PackedFile>& files, const std::string& version, bool dropRepeats) {
    std::vector<const PackedFile*> kept;
    std::vector<std::string> names;
    std::set<std::string> seen;

    for (const auto& file : files) {
	std::string name = packedName (file.name);

	if (seen.insert (name).second || !dropRepeats) {
	    kept.push_back (&file);
	    names.push_back (std::move (name));
	}
    }

    if (kept.empty ()) {
	throw std::runtime_error ("Pkg file list empty");
    }

    size_t header = version.size () + 8;
    uint64_t data = 0;

    for (size_t i = 0; i < kept.size (); i++) {
	header += names[i].size () + 12;
	data += kept[i]->data.size ();
    }

    if (data > UINT32_MAX) {
	throw std::runtime_error ("The files do not fit one package, it holds 4 GB");
    }

    std::vector<uint8_t> out;

    out.reserve (header + data);
    put32 (out, static_cast<uint32_t> (version.size ()));
    out.insert (out.end (), version.begin (), version.end ());
    put32 (out, static_cast<uint32_t> (kept.size ()));

    uint32_t offset = 0;

    for (size_t i = 0; i < kept.size (); i++) {
	put32 (out, static_cast<uint32_t> (names[i].size ()));
	out.insert (out.end (), names[i].begin (), names[i].end ());
	put32 (out, offset);
	put32 (out, static_cast<uint32_t> (kept[i]->data.size ()));
	offset += static_cast<uint32_t> (kept[i]->data.size ());
    }

    for (const auto* file : kept) {
	out.insert (out.end (), file->data.begin (), file->data.end ());
    }

    return out;
}

std::vector<PackedFile> readPackage (const std::vector<uint8_t>& bytes) {
    size_t at = 0;
    const auto get32 = [&bytes, &at] () {
	if (at + 4 > bytes.size ()) {
	    throw std::runtime_error ("package ends inside its header");
	}

	const uint32_t value = static_cast<uint32_t> (bytes[at]) | static_cast<uint32_t> (bytes[at + 1]) << 8
	    | static_cast<uint32_t> (bytes[at + 2]) << 16 | static_cast<uint32_t> (bytes[at + 3]) << 24;

	at += 4;

	return value;
    };
    const uint32_t versionLength = get32 ();

    if (versionLength < 8 || versionLength > 32 || at + versionLength > bytes.size () || bytes[at] != 'P'
	|| bytes[at + 1] != 'K' || bytes[at + 2] != 'G' || bytes[at + 3] != 'V') {
	throw std::runtime_error ("not a package (no PKGV tag)");
    }

    at += versionLength;

    const uint32_t count = get32 ();

    if (count == 0 || count > 1000000) {
	throw std::runtime_error ("package with an impossible file count");
    }

    struct Entry {
	std::string name;
	uint32_t offset {};
	uint32_t size {};
    };

    std::vector<Entry> table;

    for (uint32_t i = 0; i < count; i++) {
	const uint32_t length = get32 ();

	if (length > 4096 || at + length > bytes.size ()) {
	    throw std::runtime_error ("package file name runs past the end");
	}

	Entry entry;

	entry.name.assign (reinterpret_cast<const char*> (bytes.data ()) + at, length);
	at += length;
	entry.offset = get32 ();
	entry.size = get32 ();
	table.push_back (std::move (entry));
    }

    const size_t dataStart = at;
    std::vector<PackedFile> files;
    uint64_t total = 0;

    for (auto& entry : table) {
	if (dataStart + static_cast<uint64_t> (entry.offset) + entry.size > bytes.size ()) {
	    throw std::runtime_error ("package file " + entry.name + " runs past the end");
	}

	// the entries of a package are what its data holds, one after the other; a million of them all pointing at the
	// same big block would copy it a million times
	total += entry.size;

	if (total > bytes.size ()) {
	    throw std::runtime_error ("package files overlap, they hold more than the package does");
	}

	const auto from = bytes.begin () + static_cast<std::ptrdiff_t> (dataStart + entry.offset);

	files.push_back ({ std::move (entry.name), std::vector<uint8_t> (from, from + entry.size) });
    }

    return files;
}

std::vector<std::string> readPackageNames (const std::filesystem::path& file) {
    std::ifstream in (file, std::ios::binary);
    const auto get32 = [&in] () {
	uint8_t bytes[4];

	in.read (reinterpret_cast<char*> (bytes), sizeof (bytes));

	if (in.gcount () != static_cast<std::streamsize> (sizeof (bytes))) {
	    throw std::runtime_error ("package ends inside its header");
	}

	return static_cast<uint32_t> (bytes[0]) | static_cast<uint32_t> (bytes[1]) << 8
	    | static_cast<uint32_t> (bytes[2]) << 16 | static_cast<uint32_t> (bytes[3]) << 24;
    };
    const uint32_t versionLength = get32 ();
    char tag[4] = {};

    in.read (tag, sizeof (tag));

    if (versionLength < 8 || versionLength > 32 || in.gcount () != static_cast<std::streamsize> (sizeof (tag))
	|| std::memcmp (tag, "PKGV", sizeof (tag)) != 0) {
	throw std::runtime_error ("not a package (no PKGV tag)");
    }

    in.seekg (static_cast<std::streamoff> (versionLength) - static_cast<std::streamoff> (sizeof (tag)), std::ios::cur);

    const uint32_t count = get32 ();

    if (count == 0 || count > 1000000) {
	throw std::runtime_error ("package with an impossible file count");
    }

    std::vector<std::string> names;

    for (uint32_t i = 0; i < count; i++) {
	const uint32_t length = get32 ();

	if (length > 4096) {
	    throw std::runtime_error ("package file name runs past the end");
	}

	std::string name (length, '\0');

	in.read (name.data (), static_cast<std::streamsize> (length));

	if (in.gcount () != static_cast<std::streamsize> (length)) {
	    throw std::runtime_error ("package file name runs past the end");
	}

	get32 ();
	get32 ();
	names.push_back (std::move (name));
    }

    return names;
}
}
