#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor {
// What the original resourcecompiler64 writes for `-tex` (TEXV0005, TEXI0001, TEXB0004), compared with the real
// compiler's output for the formats, padding, mipmap counts, mipmap filter and flags (tools/wecompare/probes/
// compile_matrix.py, mip_filter.py); an uncompressed texture is the compiler's file byte for byte, LZ4 blocks included
// (liblz4's default compressor). The DXT1, 3, 5 and BC7 blocks are ports of the compiler's own block encoders
// (DxtEncoder, Bc7Encoder): the same bytes
enum class TextureEncoding {
    Dxt5,
    Dxt3,
    Dxt1,
    Bc7,
    // the compiler's "rgba8888" (it calls the format ARGB8888 in the header, the bytes are R G B A)
    Rgba8888,
    Rg88,
    R8,
};

struct TextureImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;

    bool operator== (const TextureImage&) const = default;
};

// A variant of a texture (`variants` of the .tex-json): another picture of the same size that replaces, or with `blend`
// is laid over, the base where a condition holds. The file carries the conditions and, in every mipmap, the block
// aligned rectangle in which the variant's pixels differ from the base (measured with
// resourcecompiler64)
struct TextureVariant {
    TextureImage image;
    std::string conditionJson;
    // `blend: "alphablend"`; only an uncompressed rgba8888 texture keeps it (the compiler drops it for the others)
    bool blend = false;
};

// `croptransparent` with `cropx0` .. `cropy1` (the opaque part of the picture, ends exclusive) and `croppadding`
struct TextureCrop {
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    int padding = 0;
};

struct TextureOptions {
    TextureEncoding encoding = TextureEncoding::Dxt5;
    bool mipmaps = true;
    bool halfMipmaps = false;
    // "rg88n": the colour is a normal vector, (r, g, b) -> 2 * c / 255 - 1, normalised, and r and g are its x and y
    // again (checked pixel by pixel against the real compiler's .tex of a gradient picture)
    bool normalizeVectors = false;
    bool clampUvs = false;
    // `clampu` / `clampv` / `mirroru` / `mirrorv` (WE 2.9): flags 0x80 / 0x100 / 0x200 / 0x400, all left out when
    // `clampuvs` is set
    bool clampU = false;
    bool clampV = false;
    bool mirrorU = false;
    bool mirrorV = false;
    bool pointFilter = false;
    // `bilateralfilterkernel` and `bilateralfilterstrength` of the .tex-json: an edge keeping noise reduction of the
    // colour channels before the mipmaps are made, off with a kernel under 2 or no strength
    int bilateralKernel = 0;
    float bilateralStrength = 0.0f;
    std::vector<std::vector<TextureVariant>> variants;
    // `bleedtransparentcolors`: the colours of the pixels with alpha 0 or 1 are painted from their surroundings first
    // (the loader's bleed, see bleedTransparent)
    bool bleedTransparent = false;
    // the kind of file the picture came from. An rgba8888 texture of a PNG or JPEG picture of more than 16384 pixels
    // keeps every level as a file of that kind (FreeImage 13 / 2 in the container), unless `forcerawcompression`;
    // `ignoresizefornativecompression` drops the size limit. A JPEG's own bytes (`sourceBytes`) are its first level
    enum class SourceFile { Other, Png, Jpeg };
    SourceFile sourceFile = SourceFile::Other;
    std::vector<uint8_t> sourceBytes;
    bool forceRaw = false;
    bool nativeAnySize = false;
    std::optional<TextureCrop> crop;
    // `cropandresize` with `cropresizewidth` and `cropresizeheight`: scaled until it covers that size, what is over at
    // the sides cut off evenly. A `crop` comes first, the compiler then ignores these
    std::optional<std::pair<int, int>> cover;
};

TextureOptions::SourceFile sourceFileOf (const std::vector<uint8_t>& bytes);

// The compiler's bilateral filter, measured against resourcecompiler64 (noisy pictures with a step edge, kernel 3 to
// 15, strength 1 to 255; a stronger value filters less): a Gaussian in space with sigma kernel / 5 over a window of
// kernel / 2 pixels around the pixel, a Gaussian in colour over the length of the three channels' difference with sigma
// 255 * sqrt (3) / strength, the border pixels repeated, the float result cut to 8 bit (not rounded). Within 0.1 of a
// level on the mean of the measured pictures (the last bit of some pixels differs); the alpha channel is left alone
// (not measured)
TextureImage bilateralFiltered (const TextureImage& image, int kernel, float strength);

std::vector<uint8_t> compileTexture (const TextureImage& image, const TextureOptions& options = {});

// scaled as the compiler does it (OpenCV's INTER_LINEAR on bytes)
TextureImage coverResized (const TextureImage& image, int width, int height);
// the picture a crop leaves, throws when that is nothing
TextureImage croppedPicture (const TextureImage& image, const TextureCrop& crop);
// what a puppet's mesh and shapes are cut from: the (cropped) sheet's alpha as 0 or 255 (8 and more), with the alpha of
// the texture channels' pictures over it as it is. The channels are cropped like the sheet and scaled to its size
std::vector<uint8_t> sheetAlpha (
    const TextureImage& sheet, const std::vector<TextureImage>& channels = {},
    const std::optional<TextureCrop>& crop = {}
);

TextureEncoding textureEncodingFromName (std::string name);
const char* textureEncodingName (TextureEncoding encoding);
TextureOptions textureOptionsFromJson (const nlohmann::json& settings);
// the .tex-json of `options`; the importer writes `nonpoweroftwo` into every picture's
nlohmann::json textureSettingsOf (const TextureOptions& options);
TextureOptions withSource (TextureOptions options, std::vector<uint8_t> bytes);
std::pair<int, int> texturePictureSize (const TextureImage& image, const TextureOptions& options);

// An image sequence (`imagesequence` in the .tex-json): the frames of one size packed into a sheet with the compiler's
// grid rule (frames in rows, `columns` from the rule found in tools/wecompare/probes/sheet_layout.py), texture flag 4
// and a TEXS0003 block with one record per frame. One frame is a plain texture; more frames than fit one 8192 x 8192
// sheet are refused
std::vector<uint8_t>
compileSpriteSheet (const std::vector<TextureImage>& frames, float frameDuration, const TextureOptions& options = {});
// `durations`: the seconds of each frame
std::vector<uint8_t> compileSpriteSheet (
    const std::vector<TextureImage>& frames, const std::vector<float>& durations, const TextureOptions& options = {}
);

// the seconds of each frame of a GIF as the compiler writes them: 0 stays 0, a frame without a graphics control block
// has the delay of the one before it
std::vector<float> gifDelays (std::span<const uint8_t> gif);
}
