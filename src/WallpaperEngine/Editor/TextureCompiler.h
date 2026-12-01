#pragma once

#include <cstdint>
#include <string>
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
};

// A variant of a texture (`variants` of the .tex-json): another picture of the same size that replaces, or with `blend`
// is laid over, the base where a condition holds. The file carries the conditions and, in every mipmap, the block
// aligned rectangle in which the variant's pixels differ from the base (editor notes 85, measured with
// resourcecompiler64)
struct TextureVariant {
    TextureImage image;
    std::string conditionJson;
    // `blend: "alphablend"`; only an uncompressed rgba8888 texture keeps it (the compiler drops it for the others)
    bool blend = false;
};

struct TextureOptions {
    TextureEncoding encoding = TextureEncoding::Dxt5;
    bool mipmaps = true;
    bool halfMipmaps = false;
    // "rg88n": the colour is a normal vector, (r, g, b) -> 2 * c / 255 - 1, normalised, and r and g are its x and y
    // again (checked pixel by pixel against the real compiler's .tex of a gradient picture)
    bool normalizeVectors = false;
    bool clampUvs = false;
    bool pointFilter = false;
    // `bilateralfilterkernel` and `bilateralfilterstrength` of the .tex-json: an edge keeping noise reduction of the
    // colour channels before the mipmaps are made, off with a kernel under 2 or no strength
    int bilateralKernel = 0;
    float bilateralStrength = 0.0f;
    std::vector<std::vector<TextureVariant>> variants;
};

// The compiler's bilateral filter, measured against resourcecompiler64 (noisy pictures with a step edge, kernel 3 to
// 15, strength 1 to 255; a stronger value filters less): a Gaussian in space with sigma kernel / 5 over a window of
// kernel / 2 pixels around the pixel, a Gaussian in colour over the length of the three channels' difference with sigma
// 255 * sqrt (3) / strength, the border pixels repeated, the float result cut to 8 bit (not rounded). Within 0.1 of a
// level on the mean of the measured pictures (the last bit of some pixels differs); the alpha channel is left alone
// (not measured)
TextureImage bilateralFiltered (const TextureImage& image, int kernel, float strength);

std::vector<uint8_t> compileTexture (const TextureImage& image, const TextureOptions& options = {});

TextureEncoding textureEncodingFromName (std::string name);
TextureOptions textureOptionsFromJson (const nlohmann::json& settings);

// An image sequence (`imagesequence` in the .tex-json): the frames of one size packed into a sheet with the compiler's
// grid rule (frames in rows, `columns` from the rule found in tools/wecompare/probes/sheet_layout.py), texture flag 4
// and a TEXS0003 block with one record per frame. Block compressed sheets are padded to a multiple of 16 (4 without
// mipmaps) instead of powers of two. One frame is a plain texture; more frames than fit one 8192 x 8192 sheet are
// refused
std::vector<uint8_t>
compileSpriteSheet (const std::vector<TextureImage>& frames, float frameDuration, const TextureOptions& options = {});
}
