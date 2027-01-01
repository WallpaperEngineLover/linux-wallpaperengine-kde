#pragma once

#include <array>
#include <cstdint>

namespace WallpaperEngine::Editor::Bc7 {
// The BC7 block encoder of resourcecompiler64.exe 2.8.42 (a statically linked AMD Compressonator "CCodec_BC7",
// compression quality 0.05, modes 0 1 2 3 6 7, no restrictions): the bytes of every block equal the original's
// (`tools/wecompare/dxt`, tests `Bc7Encoder`). The code follows the MIT licensed Compressonator sources
// (cmp_compressonatorlib/bc7), cut down to what that quality reaches. The floating point steps keep the original's
// order, so this file is built without fused multiply-adds.

std::array<uint8_t, 16> compressBlock (const uint8_t (&pixels)[16][4]);

// all eight modes, a block without a mode is transparent black
void decompressBlock (const uint8_t* block, uint8_t (&pixels)[16][4]);
}
