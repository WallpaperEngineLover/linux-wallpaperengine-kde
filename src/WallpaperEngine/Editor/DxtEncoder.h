#pragma once

#include <array>
#include <cstdint>

namespace WallpaperEngine::Editor::Dxt {
// The block encoder of resourcecompiler64.exe 2.8.42 (a statically linked AMD Compressonator "CCodec_DXT1 / DXT3 /
// DXT5", compression quality 0.05, the SSE2 code path), ported from its machine code and compared with it block by
// block: the bytes of every block equal the original's (`tools/wecompare/dxt`, tests `DxtEncoder`). The floating point
// steps keep the original's order, so this file is built without fused multiply-adds.

struct AlphaBlock {
    std::array<uint8_t, 2> endpoints {};
    std::array<uint8_t, 16> indices {};
    float error = 0.0f;
};

struct ColourBlock {
    uint16_t colours[2] = { 0, 0 };
    std::array<uint8_t, 16> indices {};
    // the cumulative squared error of the colours (the original compares the 3 and the 4 colour search by it)
    float error = 0.0f;
};

// A block of sixteen pixels as 0xAARRGGBB words (row by row): the colours of a DXT5 block (four interpolated colours)
ColourBlock compressColourBlock (const std::array<uint32_t, 16>& pixels, int points);

// the sixteen byte block of DXT5 for pixels given as 0xAARRGGBB words: alpha block, then the four colour block
std::array<uint8_t, 16> compressDxt5 (const std::array<uint32_t, 16>& pixels);

// the eight byte block of DXT1 (the better of the three and four colour searches) and the sixteen byte block of DXT3
// (explicit four bit alpha, then the four colour block); pixels as above
std::array<uint8_t, 8> compressDxt1 (const std::array<uint32_t, 16>& pixels);
std::array<uint8_t, 16> compressDxt3 (const std::array<uint32_t, 16>& pixels);

// DXT5's alpha: the better of the eight value and the six value (plus 0 and 255) block
std::array<uint8_t, 8> compressAlphaDxt5 (const std::array<uint8_t, 16>& alpha);

AlphaBlock searchAlpha (const std::array<uint8_t, 16>& alpha, int levels, bool extremes);
}
