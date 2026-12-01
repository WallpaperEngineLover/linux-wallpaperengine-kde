#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "TestSupport.h"
#include "WallpaperEngine/Data/Utils/FileIo.h"
#include "WallpaperEngine/Editor/DxtEncoder.h"

using namespace WallpaperEngine::Editor::Dxt;

namespace {
using WallpaperEngine::Testing::hexOf;

// blocks of the original's own encoder (resourcecompiler64.exe 2.8.42 run on x86 code, `tools/wecompare/dxt`): the
// sixteen pixels as 0xAARRGGBB, then the dxt1, dxt3 and dxt5 bytes as hex
struct Case {
    std::array<uint32_t, 16> pixels;
    const char* dxt1;
    const char* dxt3;
    const char* dxt5;
};

const Case CASES[] = {
    { { 0xff0000ce, 0xff0400ce, 0xff0800ce, 0xff0c00ce, 0xff0004ce, 0xff0404ce, 0xff0804ce, 0xff0c04ce, 0xff0008ce,
	0xff0408ce, 0xff0808ce, 0xff0c08ce, 0xff000cce, 0xff040cce, 0xff080cce, 0xff0c0cce },
      "7908190855ffaa00",
      "ffffffffffffffff7908190855ffaa00",
      "00ff4992244992247908190855ffaa00" },
    { { 0xc527f8d0, 0x07cfe76a, 0xc527f8d0, 0x07cfe76a, 0xc527f8d0, 0xc527f8d0, 0x07cfe76a, 0xc527f8d0, 0x07cfe76a,
	0x07cfe76a, 0x07cfe76a, 0xc527f8d0, 0xc527f8d0, 0x07cfe76a, 0xc527f8d0, 0xc527f8d0 },
      "b92f2dcf44101504",
      "0c0cccc000c00ccc2dcfb92f11454051",
      "c5070802044980002dcfb92f11454051" },
    { { 0x005d37e8, 0x008ff215, 0x0082a298, 0x00e9c0c7, 0x001d1479, 0x004c40c2, 0x00272404, 0x006fd2b9, 0x00fa664f,
	0x000611f3, 0x007965db, 0x00970fca, 0x003fdc7f, 0x00bb86a7, 0x00104c87, 0x005b7e06 },
      "b0cef220239df6da",
      "0000000000000000b0cef220239df6da",
      "0100499224499224b0cef220239df6da" },
    { { 0xf926cf28, 0xf92acf2a, 0xf82ecf2c, 0xf732cf2e, 0xf926cb2a, 0xf82acb2c, 0xf72ecb2e, 0xf732cb30, 0xf826c72c,
	0xf82ac72e, 0xf72ec730, 0xf632c732, 0xf826c32e, 0xf72ac330, 0xf62ec332, 0xf532c334 },
      "6536062e2aaaffd5",
      "ffefffeeffeeefee6536062e2aaaffd5",
      "f4f94999922d574e6536062e2aaaffd5" },
    { { 0x255ddf19, 0x6a4e25e8, 0x0d5a242d, 0x262a385a, 0x66367244, 0xb1192e1d, 0xc4b6a646, 0x7d35e081, 0x2e7766f6,
	0x4a7eaa92, 0xca4374e4, 0xf00c4c44, 0x1921d4a2, 0x54c63784, 0xd8885299, 0x1bab0bab },
      "3665c650da27c0ec",
      "6221a67b43ec512d3665c650da27c0ec",
      "ee056fde89b770eb3665c650da27c0ec" },
    { { 0x039bd414, 0x0b9bd414, 0x179bd414, 0x279bd414, 0x039bd414, 0x0b9bd414, 0x179bd414, 0x279bd414, 0x039bd414,
	0x0b9bd414, 0x179bd414, 0x279bd414, 0x039bd414, 0x0b9bd414, 0x179bd414, 0x279bd414 },
      "829e839eaaaaaaaa",
      "1021102110211021a39e629eaaaaaaaa",
      "2602311113311113a39e629eaaaaaaaa" },
    { { 0x5fb33f00, 0x61ac3f07, 0x5ab33c04, 0x5fb0370c, 0x64af3700, 0x5bae3b0b, 0x5ab03d0c, 0x61b23d02, 0x63ae3f03,
	0x5baf3d04, 0x60ae4109, 0x5ba93a02, 0x61b34001, 0x62af350c, 0x5aa93c0c, 0x62a93501 },
      "e0a9e1a964141a14",
      "6665566556566665e1a9c0a92281ca42",
      "635a5c8867f83e45e1a9c0a92281ca42" },
    { { 0xffa0c09a, 0xffa4c09a, 0xffa8c09a, 0xffacc09a, 0xffa0c49a, 0xffa4c49a, 0xffa8c49a, 0xffacc49a, 0xffa0c89a,
	0xffa4c89a, 0xffa8c89a, 0xffacc89a, 0xffa0cc9a, 0xffa4cc9a, 0xffa8cc9a, 0xffaccc9a },
      "53a6f3a5ffffaa00",
      "ffffffffffffffff53a6f3a5ffffaa00",
      "00ff49922449922453a6f3a5ffffaa00" },
    { { 0x80349487, 0x99349487, 0xb1349487, 0xc7349487, 0x80349487, 0x99349487, 0xb1349487, 0xc7349487, 0x80349487,
	0x99349487, 0xb1349487, 0xc7349487, 0x80349487, 0x99349487, 0xb1349487, 0xc7349487 },
      "b03c912caaaaaaaa",
      "97ca97ca97ca97cab03c912caaaaaaaa",
      "d381311553311553b03c912caaaaaaaa" },
    { { 0xff008400, 0xff008800, 0xff008c00, 0xff009000, 0xff008500, 0xff008900, 0xff008d00, 0xff009100, 0xff008600,
	0xff008a00, 0xff008e00, 0xff009200, 0xff008700, 0xff008b00, 0xff008f00, 0xff009300 },
      "800420042d2d2d2d",
      "ffffffffffffffff800420042d2d2d2d",
      "00ff499224499224800420042d2d2d2d" },
    { { 0x4bc40fd8, 0x48c80fda, 0x44cc0fdc, 0x40d00fde, 0x48c40bda, 0x45c80bdc, 0x41cc0bde, 0x3dd00be0, 0x45c407dc,
	0x42c807de, 0x3ecc07e0, 0x3ad007e2, 0x42c403de, 0x3fc803e0, 0x3bcc03e2, 0x37d003e4 },
      "9bc83bc00aabbdf5",
      "44444444443444339bc83bc00aabbdf5",
      "4a38d0aad1a3cf3e9bc83bc00aabbdf5" },
    { { 0xd56b7ace, 0xd56b7ace, 0x0fd2f4cb, 0xd56b7ace, 0x0fd2f4cb, 0x0fd2f4cb, 0xd56b7ace, 0xd56b7ace, 0x0fd2f4cb,
	0xd56b7ace, 0x0fd2f4cb, 0x0fd2f4cb, 0x0fd2f4cb, 0xd56b7ace, 0xd56b7ace, 0x0fd2f4cb },
      "d96b99d710055141",
      "ccc111ccc111c11c99d7d96b45500414",
      "d50f40900041122099d7d96b45500414" },
    { { 0xff733643, 0xff8a42c1, 0xff73ba96, 0xffaa4d8b, 0xff8d64a1, 0xff6df9a5, 0xffd2fde1, 0xff9b02fa, 0xff4a0743,
	0xff645222, 0xffdd3d85, 0xfff7685e, 0xffee384b, 0xff1ecca9, 0xffe82a45, 0xff6a5353 },
      "2ba1f97eb8968084",
      "ffffffffffffffff2ba1f97eb8968084",
      "00ff4992244992242ba1f97eb8968084" },
    { { 0xe3e7df80, 0xe3ebdf82, 0xe2efdf84, 0xe2f3df86, 0xe0e7db82, 0xdfebdb84, 0xdfefdb86, 0xdef3db88, 0xdce7d784,
	0xdcebd786, 0xdbefd788, 0xdbf3d78a, 0xd9e7d386, 0xd8ebd388, 0xd8efd38a, 0xd7f3d38c },
      "f0ee91ee00a8fe57",
      "ddddddddddddddddf0ee91ee00a8fe57",
      "e2d800b08dadfd24f0ee91ee00a8fe57" },
    { { 0x90faa3f8, 0xcaf2af55, 0x15abca98, 0x10d171dc, 0xc33ce88c, 0xcb310ad0, 0x347073cf, 0xbb546fe9, 0xc8fae4ca,
	0x7d5a6116, 0xfd06a91d, 0xa5c9c0d8, 0x29f3253a, 0x2ab4ab71, 0xef2f16d6, 0xa8d0becf },
      "3adde91a28af143a",
      "c811cbb37caf22ae3adde91a28af143a",
      "ed1154227d2af6633adde91a28af143a" },
    { { 0xfda62b70, 0xf7a62b70, 0xeca62b70, 0xdda62b70, 0xfda62b70, 0xf7a62b70, 0xeca62b70, 0xdda62b70, 0xfda62b70,
	0xf7a62b70, 0xeca62b70, 0xdda62b70, 0xfda62b70, 0xf7a62b70, 0xeca62b70, 0xdda62b70 },
      "6ea14da1aaaaaaaa",
      "efdeefdeefdeefde6ea14da1aaaaaaaa",
      "fcde5003355003356ea14da1aaaaaaaa" },
    { { 0x386bfacf, 0x3966fad2, 0x3967fecf, 0x3e66ffd2, 0x3968fed5, 0x416dffd6, 0x3b6cffd1, 0x3866ffd2, 0x406affd8,
	0x3d69fcd1, 0x3b69fbd9, 0x4268fbd7, 0x426efdd7, 0x3a70ffd2, 0x396ffcd1, 0x3b67ffd4 },
      "d967fa6faa965995",
      "3343433344433433f977da67feebffea",
      "4238f97939aa81dff977da67feebffea" },
    { { 0xff60c0fe, 0xff64c0fe, 0xff68c0fe, 0xff6cc0fe, 0xff60c4fe, 0xff64c4fe, 0xff68c4fe, 0xff6cc4fe, 0xff60c8fe,
	0xff64c8fe, 0xff68c8fe, 0xff6cc8fe, 0xff60ccfe, 0xff64ccfe, 0xff68ccfe, 0xff6cccfe },
      "ff6d5f662aaffdd5",
      "ffffffffffffffffff6d5f662aaffdd5",
      "00ff499224499224ff6d5f662aaffdd5" },
    { { 0x691ab50e, 0x511ab50e, 0x3a1ab50e, 0x271ab50e, 0x691ab50e, 0x511ab50e, 0x3a1ab50e, 0x271ab50e, 0x691ab50e,
	0x511ab50e, 0x3a1ab50e, 0x271ab50e, 0x691ab50e, 0x511ab50e, 0x3a1ab50e, 0x271ab50e },
      "a2258115aaaaaaaa",
      "5623562356235623a2258115aaaaaaaa",
      "0f7ee5544ee5544ea2258115aaaaaaaa" },
    { { 0xff004400, 0xff004800, 0xff004c00, 0xff005000, 0xff004500, 0xff004900, 0xff004d00, 0xff005100, 0xff004600,
	0xff004a00, 0xff004e00, 0xff005200, 0xff004700, 0xff004b00, 0xff004f00, 0xff005300 },
      "800220022d2d2d0b",
      "ffffffffffffffff800220022d2d2d0b",
      "00ff499224499224800220022d2d2d0b" },
    { { 0x87870fb8, 0x848b0fba, 0x808f0fbc, 0x7c930fbe, 0x85870bba, 0x828b0bbc, 0x7e8f0bbe, 0x7a930bc0, 0x838707bc,
	0x808b07be, 0x7c8f07c0, 0x789307c2, 0x818703be, 0x7e8b03c0, 0x7a8f03c2, 0x769303c4 },
      "779037800b2bafad",
      "8877887778777877779037800b2bafad",
      "877710adf5a3b33e779037800b2bafad" },
    { { 0x3e32aa2d, 0x3e32aa2d, 0x3e32aa2d, 0x44289ebd, 0x44289ebd, 0x44289ebd, 0x44289ebd, 0x44289ebd, 0x1e8fe785,
	0x44289ebd, 0x1e8fe785, 0x3e32aa2d, 0x3e32aa2d, 0x1e8fe785, 0x1e8fe785, 0x1e8fe785 },
      "4535f45d40551554",
      "4444444442422422f45d453515004001",
      "441e92000041a424f45d453515004001" },
    { { 0xff5e4ca4, 0xff37915f, 0xffc29f05, 0xff67b67b, 0xff6450ef, 0xff2ef0cd, 0xffe1d0fc, 0xffb35ee1, 0xff95f9ea,
	0xffedf62e, 0xffcd9056, 0xff2bfd2f, 0xff2dec88, 0xffa4ed87, 0xffed1338, 0xffc36ef6 },
      "82d33a66cfd5e9cd",
      "ffffffffffffffff82d33a66cfd5e9cd",
      "00ff49922449922482d33a66cfd5e9cd" },
    { { 0xeba4df60, 0xeba8df62, 0xeaacdf64, 0xeab0df66, 0xe9a4db62, 0xe8a8db64, 0xe8acdb66, 0xe7b0db68, 0xe6a4d764,
	0xe6a8d766, 0xe5acd768, 0xe5b0d76a, 0xe4a4d366, 0xe3a8d368, 0xe3acd36a, 0xe2b0d36c },
      "ecae8da602aabffd",
      "eeeeeeeeddddddddecae8da602aabffd",
      "ebe280b48dadfd3fecae8da602aabffd" },
    { { 0xd483f3ce, 0xc13976e3, 0x62a94d87, 0x0c70bd60, 0xef9998f9, 0xbff922d2, 0xec89fe02, 0x4dce1280, 0x9c0b0c0f,
	0x7b46c20c, 0xfa33ade7, 0x3106e6b2, 0x88c07b37, 0x003c9b82, 0x1ef0e0fd, 0x2b2a3dc8 },
      "9b7d0072a0f80d8b",
      "bc16be5e793f08329b7d0072a0f80d8b",
      "ea055203c123cefc9b7d0072a0f80d8b" },
    { { 0x0164e6e4, 0x0664e6e4, 0x0f64e6e4, 0x1d64e6e4, 0x0164e6e4, 0x0664e6e4, 0x0f64e6e4, 0x1d64e6e4, 0x0164e6e4,
	0x0664e6e4, 0x0f64e6e4, 0x1d64e6e4, 0x0164e6e4, 0x0664e6e4, 0x0f64e6e4, 0x1d64e6e4 },
      "3c671b67aaaaaaaa",
      "00210021002100213c671b67aaaaaaaa",
      "061dc6622cc6622c3c671b67aaaaaaaa" },
    { { 0x811c3bc5, 0x762243ce, 0x7b2540c9, 0x7e213dc6, 0x7a1d3fca, 0x781e42cd, 0x771d3dc2, 0x811e3bc3, 0x7d2243ca,
	0x7f1b3bc4, 0x7f2647c3, 0x782546cd, 0x811c45c4, 0x76203fcb, 0x7c1c3bc2, 0x762041c2 },
      "592af819e95fa6df",
      "7877778777777877592af819e95fa6df",
      "817648e707948e30592af819e95fa6df" },
    { { 0xff20c0f6, 0xff24c0f6, 0xff28c0f6, 0xff2cc0f6, 0xff20c4f6, 0xff24c4f6, 0xff28c4f6, 0xff2cc4f6, 0xff20c8f6,
	0xff24c8f6, 0xff28c8f6, 0xff2cc8f6, 0xff20ccf6, 0xff24ccf6, 0xff28ccf6, 0xff2cccf6 },
      "5e2efe25fdaf2a02",
      "ffffffffffffffff5e2efe25fdaf2a02",
      "00ff4992244992245e2efe25fdaf2a02" },
    { { 0x8e67ae81, 0xa767ae81, 0xbe67ae81, 0xd367ae81, 0x8e67ae81, 0xa767ae81, 0xbe67ae81, 0xd367ae81, 0x8e67ae81,
	0xa767ae81, 0xbe67ae81, 0xd367ae81, 0x8e67ae81, 0xa767ae81, 0xbe67ae81, 0xd367ae81 },
      "706d6f65aaaaaaaa",
      "a8cba8cba8cba8cb706d6f65aaaaaaaa",
      "df8f311553311553706d6f65aaaaaaaa" },
    { { 0xff000000, 0xff000004, 0xff000008, 0xff00000c, 0xff000001, 0xff000005, 0xff000009, 0xff00000d, 0xff000002,
	0xff000006, 0xff00000a, 0xff00000e, 0xff000003, 0xff000007, 0xff00000b, 0xff00000f },
      "02000000adad2d2f",
      "ffffffffffffffff02000000adad2d2f",
      "00ff49922449922402000000adad2d2f" },
    { { 0xc3420f98, 0xc0460f9a, 0xbc4a0f9c, 0xb84e0f9e, 0xc2420b9a, 0xbf460b9c, 0xbb4a0b9e, 0xb74e0ba0, 0xc142079c,
	0xbe46079e, 0xba4a07a0, 0xb64e07a2, 0xc042039e, 0xbd4603a0, 0xb94a03a2, 0xb54e03a4 },
      "73405448a060685a",
      "bbbbbbbbbbbbbbbb73483440000aaaff",
      "c2b4108dd15aaf3573483440000aaaff" },
    { { 0x0a511d80, 0xc26b3b60, 0xdc25db0d, 0xc26b3b60, 0xc26b3b60, 0xdc25db0d, 0x0a511d80, 0xdc25db0d, 0xc26b3b60,
	0xc26b3b60, 0x909197e1, 0xdc25db0d, 0x909197e1, 0xc26b3b60, 0xc26b3b60, 0xdc25db0d },
      "c2262f6a45111515",
      "b1bddbd1bbd8b8db2f6ac22610444040",
      "df0f1124041241092f6ac22610444040" },
    { { 0x00f8b924, 0x008a8ed4, 0x00fcab6f, 0x0047b4b9, 0x003f164f, 0x004d8a09, 0x0010b7c7, 0x00f2ca17, 0x00040380,
	0x00deabc6, 0x00d7ea05, 0x00d116b4, 0x00d1361f, 0x001ac2c3, 0x0028d6b3, 0x00428c5b },
      "a7ec1614cc1b89d4",
      "0000000000000000a7ec1614cc1b89d4",
      "0100499224499224a7ec1614cc1b89d4" },
    { { 0xf363df40, 0xf367df42, 0xf26bdf44, 0xf26fdf46, 0xf263db42, 0xf167db44, 0xf16bdb46, 0xf06fdb48, 0xf063d744,
	0xf067d746, 0xef6bd748, 0xef6fd74a, 0xef63d346, 0xee67d348, 0xee6bd34a, 0xed6fd34c },
      "e86e896e00aaff55",
      "eeeeeeeeeeeeeeeee86e896e00aaff55",
      "f3ec80a48d645bfbe86e896e00aaff55" },
    { { 0x731ea310, 0x2ad1105f, 0x527afa08, 0x32d337fb, 0x10b9eca5, 0x57aaf55e, 0x32a405a0, 0xdeb9a0bf, 0x6dc7ab98,
	0x745c9a81, 0xe3e227f0, 0x596ae2a3, 0xaef6758a, 0x8d522bd0, 0xc3b2a4ce, 0xcdb14d26 },
      "b8c1a86f1187cea2",
      "273551d3765d8acbb8c1a86f1187cea2",
      "e616bd1f1f2d3c4ab8c1a86f1187cea2" },
    { { 0xfe92aaf9, 0xfb92aaf9, 0xf392aaf9, 0xe692aaf9, 0xfe92aaf9, 0xfb92aaf9, 0xf392aaf9, 0xe692aaf9, 0xfe92aaf9,
	0xfb92aaf9, 0xf392aaf9, 0xe692aaf9, 0xfe92aaf9, 0xfb92aaf9, 0xf392aaf9, 0xe692aaf9 },
      "5f955d8daaaaaaaa",
      "ffdeffdeffdeffde5f955d8daaaaaaaa",
      "e6fb0ff1100ff1105f955d8daaaaaaaa" },
    { { 0x0691b2ac, 0x0293aeab, 0x0090b3a6, 0x0093b3a2, 0x048fb2a0, 0x008cada2, 0x0091b5a1, 0x0395aeac, 0x038cb0a0,
	0x0094b8aa, 0x028ab8a1, 0x0689b9a0, 0x038eb3ac, 0x008cb6aa, 0x008cb5a5, 0x008aafa0 },
      "7595b38de03f5bfa",
      "00000000000000007595b38de03f5bfa",
      "070072c2a48dd5247595b38de03f5bfa" },
    { { 0xffe0b071, 0xffe4b071, 0xffe8b071, 0xffecb071, 0xffe0b471, 0xffe4b471, 0xffe8b471, 0xffecb471, 0xffe0b871,
	0xffe4b871, 0xffe8b871, 0xffecb871, 0xffe0bc71, 0xffe4bc71, 0xffe8bc71, 0xffecbc71 },
      "0ee68ee55555ffaa",
      "ffffffffffffffff0ee68ee55555ffaa",
      "00ff4992244992240ee68ee55555ffaa" },
    { { 0x7840b77d, 0x5f40b77d, 0x4740b77d, 0x3240b77d, 0x7840b77d, 0x5f40b77d, 0x4740b77d, 0x3240b77d, 0x7840b77d,
	0x5f40b77d, 0x4740b77d, 0x3240b77d, 0x7840b77d, 0x5f40b77d, 0x4740b77d, 0x3240b77d },
      "d0458e3daaaaaaaa",
      "6734673467346734d0458e3daaaaaaaa",
      "7725588ff5588ff5d0458e3daaaaaaaa" },
    { { 0xffc00000, 0xffc40000, 0xffc80000, 0xffcc0000, 0xffc10000, 0xffc50000, 0xffc90000, 0xffcd0000, 0xffc20000,
	0xffc60000, 0xffca0000, 0xffce0000, 0xffc30000, 0xffc70000, 0xffcb0000, 0xffcf0000 },
      "00c800b82f2f2b0b",
      "ffffffffffffffff00c800b82f2f2b0b",
      "00ff49922449922400c800b82f2f2b0b" },
};
}

TEST_CASE ("the DXT block encoder writes the original's bytes", "[editor][dxt]") {
    for (const Case& test : CASES) {
	const auto one = compressDxt1 (test.pixels);
	const auto three = compressDxt3 (test.pixels);
	const auto five = compressDxt5 (test.pixels);

	CHECK (hexOf (one.data (), one.size ()) == test.dxt1);
	CHECK (hexOf (three.data (), three.size ()) == test.dxt3);
	CHECK (hexOf (five.data (), five.size ()) == test.dxt5);
    }
}

TEST_CASE ("blocks of one colour or two are exact", "[editor][dxt]") {
    std::array<uint32_t, 16> flat {};

    flat.fill (0xFF3050A0u);

    const auto block = compressDxt1 (flat);

    CHECK (block[4] == block[5]);
    CHECK (block[5] == block[6]);
    CHECK (block[6] == block[7]);

    std::array<uint8_t, 16> alpha {};

    alpha.fill (200);

    const auto bytes = compressAlphaDxt5 (alpha);

    CHECK (bytes[0] != bytes[1]);
}

TEST_CASE ("the eight and six value alpha searches match the original on random blocks", "[editor][dxt][.alpha]") {
    // 6000 blocks of tools/wecompare/dxt/vectors.py alpha: `levels extra <16 hex bytes> -> <2 endpoint bytes> <16
    // indices>` per line
    const char* path = std::getenv ("LWE_DXT_ALPHA_VECTORS");

    if (path == nullptr) {
	SKIP ("LWE_DXT_ALPHA_VECTORS names the vector file");
    }

    std::ifstream in (path);
    std::string line;
    size_t checked = 0;

    while (std::getline (in, line)) {
	const int levels = line[0] - '0';
	const bool extremes = line[2] == '1';
	std::array<uint8_t, 16> alpha {};

	for (size_t i = 0; i < 16; i++) {
	    alpha[i] = static_cast<uint8_t> (std::stoi (line.substr (4 + i * 2, 2), nullptr, 16));
	}

	const AlphaBlock block = searchAlpha (alpha, levels, extremes);
	const std::string expected = line.substr (line.find ("->") + 3);

	CHECK (hexOf (block.endpoints.data (), 2) + " " + hexOf (block.indices.data (), 16) == expected);
	checked++;
    }

    CHECK (checked > 0);
}

TEST_CASE ("whole pictures through the DXT encoder match the original", "[editor][dxt][.pictures]") {
    // LWE_DXT_PICTURES: a directory from tools/wecompare/dxt/make_blocks.py (64 x 64 pictures as <case>.rgba, blocks as
    // <case>.dxtN.blocks)
    const char* directory = std::getenv ("LWE_DXT_PICTURES");

    if (directory == nullptr) {
	SKIP ("LWE_DXT_PICTURES names the directory");
    }

    size_t blocks = 0;

    for (const auto& entry : std::filesystem::directory_iterator (directory)) {
	if (entry.path ().extension () != ".rgba") {
	    continue;
	}

	const auto rgba = WallpaperEngine::Data::Utils::readBytes (entry.path ());
	std::filesystem::path stem = entry.path ();

	stem.replace_extension ("");

	const auto real1 = WallpaperEngine::Data::Utils::readBytes (stem.string () + ".dxt1.blocks");
	const auto real3 = WallpaperEngine::Data::Utils::readBytes (stem.string () + ".dxt3.blocks");
	const auto real5 = WallpaperEngine::Data::Utils::readBytes (stem.string () + ".dxt5.blocks");

	for (size_t n = 0; n < 256; n++) {
	    std::array<uint32_t, 16> pixels {};

	    for (size_t i = 0; i < 16; i++) {
		const size_t at = (((n / 16) * 4 + i / 4) * 64 + (n % 16) * 4 + i % 4) * 4;

		pixels[i] = static_cast<uint32_t> (rgba[at + 3]) << 24 | static_cast<uint32_t> (rgba[at]) << 16
		    | static_cast<uint32_t> (rgba[at + 1]) << 8 | rgba[at + 2];
	    }

	    const auto one = compressDxt1 (pixels);
	    const auto three = compressDxt3 (pixels);
	    const auto five = compressDxt5 (pixels);

	    REQUIRE (hexOf (one.data (), 8) == hexOf (&real1[n * 8], 8));
	    REQUIRE (hexOf (three.data (), 16) == hexOf (&real3[n * 16], 16));
	    REQUIRE (hexOf (five.data (), 16) == hexOf (&real5[n * 16], 16));
	    blocks++;
	}
    }

    CHECK (blocks > 0);
}
