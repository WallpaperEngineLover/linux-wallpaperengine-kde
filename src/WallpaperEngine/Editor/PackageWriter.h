#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace WallpaperEngine::Editor {
struct PackedFile {
    std::string name;
    std::vector<uint8_t> data;
};

// A.pkg as the editor writes it: `u32 length + "PKGV0024"`, `u32 count`, per file `u32 name length +
// name, u32 offset, u32 size`, then the data of every file in that order. Backslashes in names become slashes, repeated
// slashes collapse and a repeated name is dropped (first wins; dropRepeats = false keeps them, three library packages
// were written that way). Repacking the entries of any installed package gives the same bytes
std::vector<uint8_t>
writePackage (const std::vector<PackedFile>& files, const std::string& version = "PKGV0024", bool dropRepeats = true);

std::string packedName (const std::string& path);

bool isPictureName (const std::string& path);

// what a .tex is compiled from stays out of a wallpaper's package, no published one has any
bool isTextureSource (const std::string& path);

// what the original keeps next to a model's .mdl and never packs, without the options in its .json
const std::vector<std::string>& modelSourceExtensions ();
bool isModelSource (const std::string& path);

// a project's files as scene.pkg: without project.json, other packages and what a .tex or an .mdl is compiled from
std::vector<uint8_t> writeProjectPackage (std::map<std::string, std::vector<uint8_t>> files);

std::vector<PackedFile> readPackage (const std::vector<uint8_t>& bytes);

// The file names of a .pkg in file order, read from the header alone (a package can be hundreds of megabytes). Throws
// std::runtime_error for anything that is not a package
std::vector<std::string> readPackageNames (const std::filesystem::path& file);
}
