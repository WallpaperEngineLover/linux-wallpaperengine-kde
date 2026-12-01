#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace WallpaperEngine::Editor {
struct PackedFile {
    std::string name;
    std::vector<uint8_t> data;
};

// A .pkg as the editor writes it (sub_140209BA0): `u32 length + "PKGV0024"`, `u32 count`, per file `u32 name length +
// name, u32 offset, u32 size`, then the data of every file in that order. Backslashes in names become slashes, repeated
// slashes collapse and a repeated name is dropped (first wins; dropRepeats = false keeps them, three library packages
// were written that way). Repacking the entries of any installed package gives the same bytes
std::vector<uint8_t>
writePackage (const std::vector<PackedFile>& files, const std::string& version = "PKGV0024", bool dropRepeats = true);

std::string packedName (const std::string& path);

std::vector<PackedFile> readPackage (const std::vector<uint8_t>& bytes);

// The file names of a .pkg in file order, read from the header alone (a package can be hundreds of megabytes). Throws
// std::runtime_error for anything that is not a package
std::vector<std::string> readPackageNames (const std::filesystem::path& file);
}
