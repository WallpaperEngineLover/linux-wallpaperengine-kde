#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <lz4.h>
#include <vector>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Render/TexturePatches.h"

using namespace WallpaperEngine::Data::Assets;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Render;

namespace {
MipmapPatch patch (const uint32_t x, const uint32_t y, const uint32_t width, const uint32_t height) {
    return MipmapPatch { .x = x, .y = y, .width = width, .height = height };
}

std::vector<unsigned char> filled (const size_t size, const unsigned char value) {
    return std::vector<unsigned char> (size, value);
}
}

TEST_CASE ("A conditional patch reads as many bytes as its format has for the rectangle") {
    const auto rectangle = patch (0, 0, 8, 8);

    CHECK (TexturePatches::patchSize (TextureFormat_ARGB8888, 0, rectangle) == 4 * 8 * 8);
    CHECK (TexturePatches::patchSize (TextureFormat_RG88, 0, rectangle) == 2 * 8 * 8);
    CHECK (TexturePatches::patchSize (TextureFormat_R8, 0, rectangle) == 8 * 8);
    CHECK (TexturePatches::patchSize (TextureFormat_DXT5, 0, rectangle) == 8 * 8);
    CHECK (TexturePatches::patchSize (TextureFormat_DXT3, 0, rectangle) == 8 * 8);
    CHECK (TexturePatches::patchSize (TextureFormat_DXT1, 0, rectangle) == 8 * 8 / 2);
    CHECK (TexturePatches::patchSize (TextureFormat_BC7, 0, rectangle) == 0);
    CHECK (TexturePatches::patchSize (TextureFormat_BC7, 1, rectangle) == 4 * 8 * 8);
}

TEST_CASE ("A patch that is not a multiple of four rows still counts its last block row") {
    CHECK (TexturePatches::patchSize (TextureFormat_DXT5, 0, patch (0, 0, 8, 5)) == 4 * 8 + 4 * 8);
    CHECK (TexturePatches::patchSize (TextureFormat_DXT1, 0, patch (0, 0, 8, 5)) == (4 * 8 / 2) + 2 * 8);
}

TEST_CASE ("Uncompressed patches are copied row by row into the mipmap") {
    constexpr uint32_t targetWidth = 6;
    auto target = filled (4 * targetWidth * 4, 0);
    auto source = filled (4 * 2 * 2, 0xAB);

    TexturePatches::blit (TextureFormat_ARGB8888, 0, patch (1, 1, 2, 2), source.data (), target.data (), targetWidth);

    CHECK (target[4 * (1 + targetWidth * 1)] == 0xAB);
    CHECK (target[4 * (2 + targetWidth * 2) + 3] == 0xAB);
    CHECK (target[4 * (0 + targetWidth * 1)] == 0);
    CHECK (target[4 * (3 + targetWidth * 1)] == 0);
    CHECK (target[4 * (1 + targetWidth * 3)] == 0);

    auto rg = filled (2 * targetWidth * 4, 0);
    auto rgSource = filled (2 * 2 * 2, 0x11);

    TexturePatches::blit (TextureFormat_RG88, 0, patch (2, 0, 2, 2), rgSource.data (), rg.data (), targetWidth);

    CHECK (rg[2 * 2] == 0x11);
    CHECK (rg[2 * (3 + targetWidth)] == 0x11);
    CHECK (rg[2 * 1] == 0);
    CHECK (rg[2 * 4] == 0);

    auto grey = filled (targetWidth * 4, 0);
    auto greySource = filled (2 * 2, 0x22);

    TexturePatches::blit (TextureFormat_R8, 0, patch (3, 1, 2, 2), greySource.data (), grey.data (), targetWidth);

    CHECK (grey[3 + targetWidth] == 0x22);
    CHECK (grey[4 + 2 * targetWidth] == 0x22);
    CHECK (grey[2 + targetWidth] == 0);
    CHECK (grey[5 + targetWidth] == 0);
}

TEST_CASE ("Block compressed patches are copied a block row at a time") {
    constexpr uint32_t targetWidth = 16;
    auto target = filled (targetWidth * 12, 0);
    auto source = filled (8 * 8, 0x5A);

    TexturePatches::blit (TextureFormat_DXT5, 0, patch (4, 4, 8, 8), source.data (), target.data (), targetWidth);

    CHECK (target[targetWidth * 4 + 4 * 4] == 0x5A);
    CHECK (target[targetWidth * 4 + 4 * 4 + 4 * 8 - 1] == 0x5A);
    CHECK (target[targetWidth * 4 + 4 * 4 - 1] == 0);
    CHECK (target[targetWidth * 4 + 4 * 4 + 4 * 8] == 0);

    auto half = filled (targetWidth * 12 / 2, 0);
    auto halfSource = filled (8 * 8 / 2, 0x3C);

    TexturePatches::blit (TextureFormat_DXT1, 0, patch (4, 4, 8, 8), halfSource.data (), half.data (), targetWidth);

    CHECK (half[(targetWidth * 4 + 4 * 4) / 2] == 0x3C);
    CHECK (half[(targetWidth * 4 + 4 * 4) / 2 - 1] == 0);
}

TEST_CASE ("A raw patch with the blend flag mixes by its own alpha and keeps the larger alpha") {
    constexpr uint32_t opaqueGreen = 0xFF00FF00;
    constexpr uint32_t clear = 0;
    uint32_t pixel = clear;
    uint32_t source = opaqueGreen;
    auto* target = reinterpret_cast<unsigned char*> (&pixel);

    TexturePatches::blit (
	TextureFormat_ARGB8888, 1, patch (0, 0, 1, 1), reinterpret_cast<const unsigned char*> (&source), target, 1
    );

    CHECK ((pixel >> 24) == 0xFF);
    CHECK (((pixel >> 8) & 0xFF) == 0xFE);

    pixel = 0x80102030;
    source = 0x00FFFFFF;

    TexturePatches::blit (
	TextureFormat_ARGB8888, 1, patch (0, 0, 1, 1), reinterpret_cast<const unsigned char*> (&source), target, 1
    );

    CHECK (pixel == 0x80102030);

    pixel = 0x12345678;
    source = 0xFFFFFFFF;

    TexturePatches::blit (
	TextureFormat_DXT5, 1, patch (0, 0, 1, 1), reinterpret_cast<const unsigned char*> (&source), target, 1
    );

    CHECK (pixel == 0x12345678);
}

TEST_CASE ("A texture condition names a true bool property or a string property with the wanted value") {
    Project project;

    project.properties.emplace ("night", std::make_shared<PropertyBoolean> (PropertyData { .name = "night" }, true));
    project.properties.emplace ("day", std::make_shared<PropertyBoolean> (PropertyData { .name = "day" }, false));
    project.properties.emplace (
	"mood", std::make_shared<PropertyTextInput> (PropertyData { .name = "mood" }, std::string ("calm"))
    );

    CHECK (TexturePatches::conditionHolds (R"({"condition": "night"})", project));
    CHECK_FALSE (TexturePatches::conditionHolds (R"({"condition": "day"})", project));
    CHECK_FALSE (TexturePatches::conditionHolds (R"({"condition": "missing"})", project));
    CHECK_FALSE (TexturePatches::conditionHolds (R"({"condition": "mood"})", project));
    CHECK (TexturePatches::conditionHolds (R"({"condition": {"name": "mood", "condition": "calm"}})", project));
    CHECK_FALSE (TexturePatches::conditionHolds (R"({"condition": {"name": "mood", "condition": "loud"}})", project));
    CHECK_FALSE (TexturePatches::conditionHolds (R"({"condition": {"name": "night", "condition": "true"}})", project));
    CHECK_FALSE (TexturePatches::conditionHolds (R"({"condition": {"name": "mood"}})", project));
    CHECK_FALSE (TexturePatches::conditionHolds (R"({"condition": 3})", project));
    CHECK_FALSE (TexturePatches::conditionHolds (R"({"other": "night"})", project));
    CHECK_FALSE (TexturePatches::conditionHolds ("not json", project));
}

namespace {
Project projectWithFlag (const char* name, const bool value) {
    Project project;

    project.properties.emplace (name, std::make_shared<PropertyBoolean> (PropertyData { .name = name }, value));

    return project;
}

Texture rawTexture (const uint32_t width, const uint32_t height, const unsigned char value) {
    Texture texture;
    auto mipmap = std::make_shared<Mipmap> ();

    mipmap->width = width;
    mipmap->height = height;
    mipmap->uncompressedSize = static_cast<int> (4 * width * height);
    mipmap->uncompressedData = std::make_unique<char[]> (mipmap->uncompressedSize);
    std::memset (mipmap->uncompressedData.get (), value, mipmap->uncompressedSize);

    texture.format = TextureFormat_ARGB8888;
    texture.width = width;
    texture.height = height;
    texture.images.emplace (0, MipmapList { mipmap });

    return texture;
}

MipmapPatch rawPatch (
    const uint32_t key, const uint32_t x, const uint32_t y, const uint32_t width, const uint32_t height,
    const unsigned char value
) {
    return MipmapPatch { .key = key,
			 .x = x,
			 .y = y,
			 .width = width,
			 .height = height,
			 .data = std::string (4 * width * height, static_cast<char> (value)) };
}

unsigned char pixelByte (const Texture& texture, const uint32_t x, const uint32_t y) {
    const auto& mipmap = texture.images.at (0)[0];

    return static_cast<unsigned char> (mipmap->uncompressedData[4 * (x + y * mipmap->width)]);
}
}

TEST_CASE ("A patch is painted over the mipmap only while its condition holds") {
    auto texture = rawTexture (4, 4, 0x10);

    texture.conditions.push_back ({ .group = 0, .key = 7, .flags = 0, .json = R"({"condition": "night"})" });
    texture.images.at (0)[0]->patches.push_back (rawPatch (7, 1, 1, 2, 2, 0xEE));

    TexturePatches::apply (texture, projectWithFlag ("night", false));

    CHECK (pixelByte (texture, 1, 1) == 0x10);

    TexturePatches::apply (texture, projectWithFlag ("night", true));

    CHECK (pixelByte (texture, 1, 1) == 0xEE);
    CHECK (pixelByte (texture, 2, 2) == 0xEE);
    CHECK (pixelByte (texture, 0, 0) == 0x10);
    CHECK (pixelByte (texture, 3, 3) == 0x10);
}

TEST_CASE ("Only the first condition that holds within a group selects its patch") {
    auto texture = rawTexture (4, 4, 0x10);

    texture.conditions.push_back ({ .group = 1, .key = 1, .flags = 0, .json = R"({"condition": "a"})" });
    texture.conditions.push_back ({ .group = 1, .key = 2, .flags = 0, .json = R"({"condition": "b"})" });
    texture.images.at (0)[0]->patches.push_back (rawPatch (1, 0, 0, 1, 1, 0x21));
    texture.images.at (0)[0]->patches.push_back (rawPatch (2, 3, 3, 1, 1, 0x22));

    Project project = projectWithFlag ("a", true);

    project.properties.emplace ("b", std::make_shared<PropertyBoolean> (PropertyData { .name = "b" }, true));

    TexturePatches::apply (texture, project);

    CHECK (pixelByte (texture, 0, 0) == 0x21);
    CHECK (pixelByte (texture, 3, 3) == 0x10);
}

TEST_CASE ("A replacing patch swaps the whole mipmap when it covers it") {
    auto texture = rawTexture (2, 2, 0x10);

    texture.conditions.push_back ({ .group = 0, .key = 1, .flags = 2, .json = R"({"condition": "on"})" });
    texture.images.at (0)[0]->patches.push_back (rawPatch (1, 0, 0, 2, 2, 0x77));

    TexturePatches::apply (texture, projectWithFlag ("on", true));

    CHECK (pixelByte (texture, 0, 0) == 0x77);
    CHECK (pixelByte (texture, 1, 1) == 0x77);

    auto small = rawTexture (2, 2, 0x10);

    small.conditions.push_back ({ .group = 0, .key = 1, .flags = 2, .json = R"({"condition": "on"})" });
    small.images.at (0)[0]->patches.push_back (rawPatch (1, 0, 0, 1, 1, 0x77));

    TexturePatches::apply (small, projectWithFlag ("on", true));

    CHECK (pixelByte (small, 0, 0) == 0x10);
}

TEST_CASE ("Patches outside the mipmap or without data are skipped") {
    auto texture = rawTexture (4, 4, 0x10);
    auto& patches = texture.images.at (0)[0]->patches;

    texture.conditions.push_back ({ .group = 0, .key = 1, .flags = 0, .json = R"({"condition": "on"})" });
    patches.push_back (rawPatch (1, 3, 3, 2, 2, 0x55));
    patches.push_back (rawPatch (1, 0, 0, 0, 2, 0x55));
    patches.push_back (MipmapPatch { .key = 1, .x = 0, .y = 0, .width = 1, .height = 1 });
    patches.push_back (rawPatch (1, 0, 0, 2, 2, 0x33));
    patches.back ().data.resize (4);

    TexturePatches::apply (texture, projectWithFlag ("on", true));

    for (uint32_t y = 0; y < 4; y++) {
	for (uint32_t x = 0; x < 4; x++) {
	    CHECK (pixelByte (texture, x, y) == 0x10);
	}
    }
}

TEST_CASE ("Patches of a compressed mipmap are LZ4 blocks") {
    auto texture = rawTexture (4, 4, 0x10);
    auto& mipmap = texture.images.at (0)[0];
    const std::string pixels (4 * 2 * 2, '\x42');
    std::string packed (LZ4_compressBound (static_cast<int> (pixels.size ())), '\0');
    const int size = LZ4_compress_default (
	pixels.data (), packed.data (), static_cast<int> (pixels.size ()), static_cast<int> (packed.size ())
    );

    REQUIRE (size > 0);
    packed.resize (size);
    mipmap->compression = 1;
    mipmap->patches.push_back (MipmapPatch { .key = 1, .x = 2, .y = 2, .width = 2, .height = 2, .data = packed });
    texture.conditions.push_back ({ .group = 0, .key = 1, .flags = 0, .json = R"({"condition": "on"})" });

    TexturePatches::apply (texture, projectWithFlag ("on", true));

    CHECK (pixelByte (texture, 2, 2) == 0x42);
    CHECK (pixelByte (texture, 3, 3) == 0x42);
    CHECK (pixelByte (texture, 1, 1) == 0x10);

    mipmap->patches.back ().data = "not an lz4 block";
    mipmap->uncompressedData[4 * (2 + 2 * 4)] = 0x10;

    TexturePatches::apply (texture, projectWithFlag ("on", true));

    CHECK (pixelByte (texture, 2, 2) == 0x10);
}

TEST_CASE ("A block compressed patch is only written where the mipmap has bytes") {
    CHECK (TexturePatches::patchWriteEnd (TextureFormat_DXT5, 0, patch (0, 4, 8, 4), 8) == 64);
    CHECK (TexturePatches::patchWriteEnd (TextureFormat_DXT5, 0, patch (0, 0, 8, 8), 8) == 64);
    CHECK (TexturePatches::patchWriteEnd (TextureFormat_DXT5, 0, patch (0, 3, 8, 5), 8) == 88);
    CHECK (TexturePatches::patchWriteEnd (TextureFormat_DXT3, 0, patch (4, 4, 4, 4), 8) == 8 * 4 + 4 * 4 + 4 * 4);
    CHECK (TexturePatches::patchWriteEnd (TextureFormat_DXT1, 0, patch (0, 4, 8, 4), 8) == 32);
    CHECK (TexturePatches::patchWriteEnd (TextureFormat_DXT1, 0, patch (0, 3, 8, 5), 8) == 44);
    CHECK (TexturePatches::patchWriteEnd (TextureFormat_ARGB8888, 0, patch (0, 3, 8, 5), 8) == 0);
    CHECK (TexturePatches::patchWriteEnd (TextureFormat_DXT5, 1, patch (0, 3, 8, 5), 8) == 0);
    CHECK (TexturePatches::patchWriteEnd (TextureFormat_DXT5, 0, patch (0, 0, 8, 0), 8) == 0);
}
