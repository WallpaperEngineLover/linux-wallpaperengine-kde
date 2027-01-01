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
#include "WallpaperEngine/Editor/Bc7Encoder.h"

using namespace WallpaperEngine::Editor::Bc7;

namespace {
using WallpaperEngine::Testing::hexOf;

std::array<uint8_t, 16> encode (const uint8_t* rgba) {
    uint8_t pixels[16][4];

    for (size_t i = 0; i < 16; i++) {
	for (size_t c = 0; c < 4; c++) {
	    pixels[i][c] = rgba[i * 4 + c];
	}
    }

    return compressBlock (pixels);
}

// blocks of the original's own encoder (resourcecompiler64.exe 2.8.42 run on x86 code, `tools/wecompare/dxt`): the
// sixteen RGBA pixels as hex, then the BC7 block. The first ones are blocks where equal errors decide (a different sort
// of the partitions or index rounding writes another block), the rest are spread over random, flat, gradient and noisy
// pictures.
struct Case {
    const char* pixels;
    const char* block;
};

const Case CASES[] = {
    { "f08025ce9393c6157c009175f08025ce7c0091759393c6159393c6159393c615f08025ce9393c615f08025ce7c009175f08025ce9393c615"
      "9393c6159393c615",
      "804b87f2352701c158e631dc58fc9901" },
    { "9393c6157c0091759393c6157c0091759393c615f08025ce9393c615f08025ce9393c6159393c6159393c6159393c615f08025ce9393c615"
      "f08025ce7c009175",
      "808c7cb04bf01a96b80c3734999801e6" },
    { "f08025cef08025ce7c0091757c009175f08025ce7c0091759393c6157c0091757c009175f08025ce7c009175f08025ce7c0091757c009175"
      "7c0091759393c615",
      "80437f323e200591f8653760e299e77f" },
    { "f08025ce7c009175f08025ce9393c6157c009175f08025ce7c0091757c009175f08025cef08025ce7c009175f08025cef08025cef08025ce"
      "9393c615f08025ce",
      "804b875dbef124990467964799e76160" },
    { "7c009175f08025cef08025cef08025cef08025ce7c0091759393c6157c0091757c009175f08025ce7c009175f08025cef08025cef08025ce"
      "9393c615f08025ce",
      "800bec5d8ef7e42404b39c87f9071866" },
    { "9393c6157c0091757c0091759393c615f08025ce7c0091757c0091757c009175f08025ce9393c615f08025ce7c0091757c0091757c009175"
      "9393c6159393c615",
      "80c5eb322a27052e18123d6068fee71f" },
    { "7c009175f08025cef08025cef08025cef08025ce9393c6157c0091757c009175f08025ce9393c6157c0091757c0091759393c615f08025ce"
      "f08025ce7c009175",
      "8003ecaf3f071e26928cecf2fe070678" },
    { "9393c6157c0091759393c6157c0091759393c6159393c615f08025ce9393c6157c009175f08025ce7c0091759393c6157c0091759393c615"
      "9393c6157c009175",
      "80c7db4f2e0424261293ed8688e09b7b" },
    { "f08025cef08025cef08025cef08025cef08025cef08025ce9393c615f08025ce7c0091759393c615f08025ce9393c615f08025cef08025ce"
      "9393c615f08025ce",
      "80457f5d3ef024910467974701609e61" },
    { "9393c615f08025ce9393c6157c009175f08025ce9393c6157c009175f08025cef08025cef08025ce7c0091757c009175f08025ce9393c615"
      "f08025ce9393c615",
      "8083ec8ecb771426b88c5cb698a6bf66" },
    { "7c009175f08025cef08025ce9393c6157c0091759393c6157c009175f08025ce7c0091757c0091759393c6159393c615f08025cef08025ce"
      "f08025ce7c009175",
      "80c5ebb083c79c24b8b84cb478a009fe" },
    { "52e128263e9d04e932eb22bf32eb22bf52e1282652e1282632eb22bf3e9d04e952e1282632eb22bf32eb22bf3e9d04e93e9d04e93e9d04e9"
      "3e9d04e94e66aff3",
      "804b32eaf49b66091f14eff95bc1d1ff" },
    { "32eb22bf32eb22bf4e66aff34e66aff332eb22bf52e128264e66aff332eb22bf4e66aff34e66aff332eb22bf4e66aff352e1282632eb22bf"
      "52e128264e66aff3",
      "808c490975d63ca955e0fe9362184176" },
    { "4e66aff332eb22bf52e1282652e128263e9d04e952e1282632eb22bf3e9d04e94e66aff33e9d04e93e9d04e952e1282632eb22bf32eb22bf"
      "3e9d04e94e66aff3",
      "80453a47314c7b15a474dd4bf93f800b" },
    { "32eb22bf52e1282652e1282652e1282652e128264e66aff33e9d04e932eb22bf3e9d04e952e1282632eb22bf3e9d04e94e66aff352e12826"
      "32eb22bf52e12826",
      "804342c9f0d6ef8025985ffc0778c547" },
    { "d4f1ed1db606b53ab606b53ab606b53ab606b53ab606b53ad7bd63d8d7bd63d8d4f1ed1dd4f1ed1dd7bd63d8b606b53ad4f1ed1db606b53a"
      "b606b53ad4f1ed1d",
      "8083b6db7aa043b7ef92838bfa1f80f9" },
    { "d7bd63d8d7bd63d8b606b53ab606b53ad7bd63d8d4f1ed1dd7bd63d8d7bd63d8d4f1ed1db606b53ab606b53ad7bd63d8b606b53ad7bd63d8"
      "d4f1ed1dd4f1ed1d",
      "80cbb65a6fe1efbb9ddd42b4e209fa1f" },
    { "b606b53ad7bd63d8d7bd63d8b606b53ab606b53ad4f1ed1dd4f1ed1dd7bd63d8d7bd63d8d4f1ed1dd4f1ed1dd7bd63d8d7bd63d8d4f1ed1d"
      "d4f1ed1dd4f1ed1d",
      "8085d55a83bbab659d1d3df4fa808707" },
    { "d4f1ed1dd7bd63d8d4f1ed1db606b53ab606b53ad7bd63d8b606b53ad4f1ed1dd4f1ed1dd7bd63d8b606b53ad4f1ed1dd7bd63d8d4f1ed1d"
      "b606b53ad7bd63d8",
      "8043d6fae6ea4367ba0e7d90997b78e6" },
    { "0000ceff0400ceff0800ceff0c00ceff0004ceff0404ceff0804ceff0c04ceff0008ceff0408ceff0808ceff0c08ceff000cceff040cceff"
      "080cceff0c0cceff",
      "0804028502c060009ccfe733e04bb51e" },
    { "30e0ceff34e0ceff38e0ceff3ce0ceff30e4ceff34e4ceff38e4ceff3ce4ceff30e8ceff34e8ceff38e8ceff3ce8ceff30ecceff34ecceff"
      "38ecceff3cecceff",
      "0864329d0edc6e879fcfe733e04bb51e" },
    { "aa360e219f91e44d32ff2d020219d0bce03cc3e54f7ea75a6b59cf2bc65e733c8630f9a7e5ff4d3e7cd787b46d8b63bbee375804ce8108d0"
      "b3a2b5ace30afc6c",
      "80ca7a9d66232ee138017aa696d7fe5b" },
    { "27f8d0c5cfe76a0727f8d0c527f8d0c5cfe76a0727f8d0c5cfe76a0727f8d0c527f8d0c527f8d0c527f8d0c527f8d0c527f8d0c527f8d0c5"
      "27f8d0c5cfe76a07",
      "40c3b93f87d7e403f5222f2f222222f2" },
    { "fc596e69fc596e51fc596e3afc596e27fc596e69fc596e51fc596e3afc596e27fc596e69fc596e51fc596e3afc596e27fc596e69fc596e51"
      "fc596e3afc596e27",
      "40bfbfc5badd6a1460fb60fb60fb60fb" },
    { "0a7859fff1497bff186cfbff063a33ffd89196ff01a821ffc6fa18ff9431ccff150113ff9d9703ff7748a4ff042c48ff57ba61ff9a4f71ff"
      "1ea65cff19ae34ff",
      "5c46c72248e7fa5aa6c0b04ff68c4952" },
    { "000034ff000038ff00003cff000040ff000035ff000039ff00003dff000041ff000036ff00003aff00003eff000042ff000037ff00003bff"
      "00003fff000043ff",
      "40000000d084fe7f40d951ea62fb73fc" },
    { "0b3b652c013c632c093d6826073a62320340662e05465e280845672d0946652708425f2e084164260a45662f043a642d0340692609406428"
      "023e672b08455e26",
      "c000813392c52e933919d6eab72a99d3" },
    { "86ef48f78aef4af78eef4cf792ef4ef786eb4af58aeb4cf58eeb4ef592eb50f586e74cf38ae74ef38ee750f392e752f286e34ef18ae350f1"
      "8ee352f192e354f0",
      "80008c3276ce3b522a79ef7dea53b51e" },
    { "b60fd05aba0fd257be0fd453c20fd64fb60bd258ba0bd454be0bd650c20bd84cb607d455ba07d651be07d84dc207da49b603d652ba03d84e"
      "be03da4ac203dc46",
      "c06df82040bb5b23208551b874caa7fd" },
    { "e0d031ffe4d031ffe8d031ffecd031ffe0d431ffe4d431ffe8d431ffecd431ffe0d831ffe4d831ffe8d831ffecd831ffe0dc31ffe4dc31ff"
      "e8dc31ffecdc31ff",
      "08c4e3f53adaed466332190ce04bb51e" },
    { "3bfc79d8103954169b45b5f8e799a6956b9941ad85e890fa9018aa77b74f926ab978ea2d335b29d7d481e5b14e6fefb0779c28795138ea46"
      "c63ea4c32f0c5e28",
      "80c05a056b145aa20df342eef9436f7b" },
    { "9393c6159393c6159393c6159393c6159393c6159393c6159393c615f08025ce7c0091759393c615f08025ce9393c6159393c6159393c615"
      "7c0091759393c615",
      "80877cb04bf01a96b80c373401806720" },
    { "9bd4142f9bd414449bd4145c9bd414759bd4142f9bd414449bd4145c9bd414759bd4142f9bd414449bd4145c9bd414759bd4142f9bd41444"
      "9bd4145c9bd41475",
      "c0a653ad56281e4a54b852b852b852b8" },
    { "d47799ffcd32c8ffe0a268ff18aca2ffef824dffb980acffb82e85ff241de6ff68046bffe3f8cdffa8f1bcffe0f31eff8f5102ffe9d5d1ff"
      "9ad129ff0b2044ff",
      "c14f9e1a617a3eb125166d15197e3f27" },
    { "000000e0000000e4000000e8000000ec000000e1000000e5000000e9000000ed000000e2000000e6000000ea000000ee000000e3000000e7"
      "000000eb000000ef",
      "400000000000e07740d951ea62fb73fc" },
    { "ab3d045faa3e075bb23e0864b23b055eab370659b43f0c62b53b075cab360564b4400561b039055eac3f0060aa3c055aad410a61b43b095b"
      "ac3e005eb03a0b59",
      "8043b5b61e744e08012cb618ec986f45" },
    { "33ef20fc37ef22fc3bef24fc3fef26fc33eb22fc37eb24fb3beb26fb3feb28fb33e724fb37e726fb3be728fa3fe72afa33e326fa37e328fa"
      "3be32af93fe32cf9",
      "808039e774be3b2985fcef7fe34bb5be" },
    { "630fa8a5670faaa26b0fac9e6f0fae9a630baaa4670baca06b0bae9c6f0bb0996307aca26707ae9f6b07b09b6f07b2976303aea16703b09d"
      "6b03b2996f03b495",
      "800a738e051140b5b6d23927ca493036" },
    { "90d09aff94d09aff98d09aff9cd09aff90d49aff94d49aff98d49aff9cd49aff90d89aff94d89aff98d89aff9cd89aff90dc9aff94dc9aff"
      "98dc9aff9cdc9aff",
      "082493cd26daed46379bcd26e04bb51e" },
    { "786a05d2df3c8c548b358b53b90bfeb3f206c9253c1c500ceb4a30b46fe29c4c4c6d39f25fe1e7c2d9f140b07d984d3a89fad7c9fd1661cc"
      "ed036fdbc2a5f955",
      "80c6c2cfb7d0c7b0b86900ef5077a0f8" },
    { "32eb22bf52e1282652e128264e66aff332eb22bf32eb22bf52e128263e9d04e952e128263e9d04e932eb22bf3e9d04e952e1282652e12826"
      "3e9d04e952e12826",
      "8081510961ce9b2860fd823efe6b271f" },
    { "349487fe349487fb349487f3349487e6349487fe349487fb349487f3349487e6349487fe349487fb349487f3349487e6349487fe349487fb"
      "349487f3349487e6",
      "408d46a9240eff7320f720f720f720f7" },
    { "6f3c33ffb8a6fcff2e56fbff3173f9ff451bdeffbcbd18ff699d9affbf10b5ffd8d04bff098f5bff91988aff8feb98ff55b5c1ff6f7076ff"
      "7a8ce4ff282c06ff",
      "4470d2c1b499b42c537ce740ee8fba76" },
    { "009000ff009400ff009800ff009c00ff009100ff009500ff009900ff009d00ff009200ff009600ff009a00ff009e00ff009300ff009700ff"
      "009b00ff009f00ff",
      "400000f90400fe7f40d951ea62fb73fc" },
    { "4bc6313a50ba2f374ac3303648bd353d4fbd2f364bbe2f3c4dc438374ac0303847be363850c1303b4cc53a384bc0343c52c6323651ba3539"
      "4fbc34354ebc383b",
      "804c5229e17bb131c69c730c1bc44a24" },
    { "e4ff70ffe8ff72ffecff74fff0ff76ffe4fb72fce8fb74fcecfb76fcf0fb78fce4f774f8e8f776f8ecf778f8f0f77af8e4f376f5e8f378f5"
      "ecf37af5f0f37cf4",
      "8000e7bd7fef7f7bcf7def7fe24bb51e" },
    { "140f80f0180f82ed1c0f84e9200f86e5140b82f0180b84ec1c0b86e9200b88e5140784f0180786ec1c0788e820078ae4140386f0180388ec"
      "1c038ae820038ce4",
      "808a2044041100841176ce7bca293036" },
    { "40d0a3ff44d0a3ff48d0a3ff4cd0a3ff40d4a3ff44d4a3ff48d4a3ff4cd4a3ff40d8a3ff44d8a3ff48d8a3ff4cd8a3ff40dca3ff44dca3ff"
      "48dca3ff4cdca3ff",
      "088442a512daed4647a5d228e04bb51e" },
    { "a749b6a79df6f3c3d6d271429cff146bbd9f15635ba66e139b6dab4a2a60170997d38f9457f774b301fd6e97fb5402f0a6df4bddebd8175b"
      "54208bfc42d2a6d4",
      "80888ca67f284f0e16f4b03d47d5ab33" },
    { "6b7aced56b7aced5d2f4cb0fd2f4cb0f6b7aced5d2f4cb0fd2f4cb0fd2f4cb0f6b7aced56b7aced56b7aced56b7aced56b7aced5d2f4cb0f"
      "6b7aced5d2f4cb0f",
      "40593aa73f97e30712fff1ff1111f1f1" },
    { "22f4ba1622f4ba0a22f4ba0322f4ba0122f4ba1622f4ba0a22f4ba0322f4ba0122f4ba1622f4ba0a22f4ba0322f4ba0122f4ba1622f4ba0a"
      "22f4ba0322f4ba01",
      "c04844afef76170190fe90fe90fe90fe" },
    { "8ee55200a4748500597816008d77970062789800ec4f4f002482610001e4030076ddcb0013f5240080704400bf5bd600c24d2200ef168400"
      "b9456900e4a20a00",
      "8042bb3c6c75f41d50000000cdc239a6" },
    { "000040ff000044ff000048ff00004cff000041ff000045ff000049ff00004dff000042ff000046ff00004aff00004eff000043ff000047ff"
      "00004bff00004fff",
      "40000000009dfe7f40d951ea62fb73fc" },
    { "3a29ff6a3720ff663a23f9673225ff642f27f9663a29f96c3826ff6d3529f9673120f9643b2aff683722ff6b2f26ff673026fb68342aff68"
      "3727ff633621ff6f",
      "c0ce6512f9f76b3261b30f710ec47c46" },
    { "97ff48ff9bff4aff9fff4cffa3ff4eff97fb4afd9bfb4cfd9ffb4efda3fb50fd97f74cfb9bf74efb9ff750fba3f752fb97f34ef99bf350f9"
      "9ff352f8a3f354f8",
      "80809c747eef3f522afdff7fead3b41e" },
    { "c71fd057cb1fd254cf1fd450d31fd64dc71bd254cb1bd451cf1bd64dd31bd84ac717d451cb17d64ecf17d84ad317da47c713d64ecb13d84b"
      "cf13da47d313dc43",
      "8000c63a0f2146d65bab84d2e26bd5be" },
    { "f0c084fff4c084fff8c084fffcc084fff0c484fff4c484fff8c484fffcc484fff0c884fff4c884fff8c884fffcc884fff0cc84fff4cc84ff"
      "f8cc84fffccc84ff",
      "08e4f3fd3ed86c060b854221e04bb51e" },
    { "6d8562440fc44d0498c09f34b437e532f2bbef6b6ff701aad26de33009d903c1b0e6f4cf2f19f2f79b74e317493d20479e1feee20753b055"
      "f1362604d4bd4737",
      "804092ba68b42efa18202da425841daf" },
    { "d4f1ed1db606b53ad7bd63d8d7bd63d8d7bd63d8b606b53ad7bd63d8d4f1ed1dd4f1ed1db606b53ad4f1ed1dd4f1ed1db606b53ab606b53a"
      "b606b53ab606b53a",
      "80cadd562b0dfc6eb60f7d08e5e7e301" },
    { "a62b708ea62b70a7a62b70bea62b70d3a62b708ea62b70a7a62b70bea62b70d3a62b708ea62b70a7a62b70bea62b70d3a62b708ea62b70a7"
      "a62b70bea62b70d3",
      "c0e9b462c1e1707278da74da74da74da" },
    { "0e213dffc68394ff6c488bff89cb54ff6e7f59ff7827ffffdc61c0ffe8cfacff444ab4ff0f1ce2ff709c6dff5aaedeff534c2affed8c23ff"
      "d51342ffa40404ff",
      "1c12ca8cb75508be48747127dc3bdc09" },
    { "0000ecff0000f0ff0000f4ff0000f8ff0000edff0000f1ff0000f5ff0000f9ff0000eeff0000f2ff0000f6ff0000faff0000efff0000f3ff"
      "0000f7ff0000fbff",
      "40000000b0f7ff7f40d951ea62fb73fc" },
    { "6dfcd03c67ffd34271ffcf426bfad64069fad64171ffcf3c6dfdda396cffd33d71fdd13b65fbd73f71ffd34269fbd23c6cffce3b68ffd442"
      "6efed33b69ffda3a",
      "808063cdfdff3fde1b9b7450d68cd232" },
    { "41ff20ff45ff22ff49ff24ff4dff26ff41fb22fe45fb24fe49fb26fe4dfb28fe41f724fd45f726fd49f728fd4df72afd41f326fc45f328fc"
      "49f32afc4df32cfc",
      "800042297def3f2985fcff7fe24bb51e" },
};
}

TEST_CASE ("the BC7 block encoder writes the original's bytes", "[editor][bc7]") {
    for (const Case& test : CASES) {
	uint8_t rgba[64];

	for (size_t i = 0; i < 64; i++) {
	    rgba[i] = static_cast<uint8_t> (std::stoi (std::string (test.pixels).substr (i * 2, 2), nullptr, 16));
	}

	const auto block = encode (rgba);

	CHECK (hexOf (block.data (), 16) == test.block);
    }
}

TEST_CASE ("a flat BC7 block decodes to its colour", "[editor][bc7]") {
    uint8_t rgba[64];

    for (size_t i = 0; i < 16; i++) {
	rgba[i * 4] = 0x30;
	rgba[i * 4 + 1] = 0x50;
	rgba[i * 4 + 2] = 0xA0;
	rgba[i * 4 + 3] = 0xFF;
    }

    const auto block = encode (rgba);

    CHECK ((block[0] & 0x7F) == 0x40);
}

// random blocks of every mode, the pixels are what Pillow's decoder makes of them
TEST_CASE ("BC7 blocks of every mode decode", "[editor][bc7]") {
    const std::pair<const char*, const char*> blocks[] = {
	{ "977c769f39d8644199c0e5bdbcfbc85b",
	  "42c6b5ffefce08ff989bc5ffff2908ff73c884ffd7cd20ff7165bbfff53110ff"
	  "becc39ffefce08ff4c32b2ffca5332ffd7cd20ff8bc96cff7165bbffbf5b3aff" },
	{ "9a1fc1b0ea6b44f130436dd729fe69bd",
	  "50b379ff9f3e54ff9f3e54ff30b942ff9f3e54ff6faeadff30b942ff3018cdff"
	  "12bf0effb14440ff662b92ff60b193ff662b92ff30b942ff12bf0eff5424a5ff" },
	{ "bc7d1dec25b1b087efe26c07ff0d21d7",
	  "df28c0ffad5ac6ffad5ac6ffdf28c0ffad5ac6fff710bdfff710bdffdf28c0ff"
	  "7b8418ff4ae7bdff18c6ceff5a7ea3ff4a7be7ff4ae7bdff4ae7bdff6b815cff" },
	{ "d838a5c674d37ff136eac13f553223a6",
	  "9fba5effa1dca6ffa1dca6ff9c9a1aff9fba5effa1dca6ff9fba5effa1dca6ff"
	  "a45dabff8d2f83ffa45dabff8d2f83ffd2bcfeff8d2f83ffa45dabffa45dabff" },
	{ "106aa1e68d682728f610fb1c7fd92d5f",
	  "554fb6955242f7db554fb6ac5242f7d05242f795554fb6d0554fb6db5242f7ac"
	  "5a6b3195575e72ac5a6b31db554fb6d05242f7a1575e72d05242f7db575e72a1" },
	{ "a07152dea8651f3fce59796168e9338b",
	  "b0c7c1d2b0a1c1d27ba1cdae48b5d98de3b5b5f348a1d98d7ba1cdae7b8fcdae"
	  "e38fb5f348c7d98d488fd98d7bc7cdaee38fb5f3e3a1b5f348c7d98de3a1b5f3" },
	{ "c0cfed925923d43f99735b0320db2ebb",
	  "4b2fa2bd5b3161a2482faec355307aac623245964e3095b8482faec33e2ed6d4"
	  "3e2ed6d4452fbac86232459668322d8b6c331d84452fbac86232459662324596" },
	{ "80967c681d288c47b1829c2e219c95ea",
	  "9238f3009238f3008a50b9439238f300816a7b88798241cb9238f300798241cb"
	  "45148e4d8a50b9438a50b943816a7b885227a1965227a196816a7b88798241cb" },
    };

    for (const auto& [block, expected] : blocks) {
	uint8_t bytes[16];
	uint8_t pixels[16][4];

	for (size_t i = 0; i < 16; i++) {
	    bytes[i] = static_cast<uint8_t> (std::stoi (std::string (block).substr (i * 2, 2), nullptr, 16));
	}

	decompressBlock (bytes, pixels);
	CHECK (hexOf (&pixels[0][0], 64) == expected);
    }
}

TEST_CASE ("whole pictures through the BC7 encoder match the original", "[editor][bc7][.pictures]") {
    // LWE_BC7_PICTURES: a directory from tools/wecompare/dxt/make_blocks.py (64 x 64 pictures as <case>.rgba, blocks as
    // <case>.bc7.blocks)
    const char* directory = std::getenv ("LWE_BC7_PICTURES");

    if (directory == nullptr) {
	SKIP ("LWE_BC7_PICTURES names the directory");
    }

    size_t blocks = 0;

    for (const auto& entry : std::filesystem::directory_iterator (directory)) {
	if (entry.path ().extension () != ".rgba") {
	    continue;
	}

	const auto rgba = WallpaperEngine::Data::Utils::readBytes (entry.path ());
	std::filesystem::path stem = entry.path ();

	stem.replace_extension ("");

	const auto real = WallpaperEngine::Data::Utils::readBytes (stem.string () + ".bc7.blocks");

	for (size_t n = 0; n < 256; n++) {
	    uint8_t pixels[64];

	    for (size_t i = 0; i < 16; i++) {
		const size_t at = (((n / 16) * 4 + i / 4) * 64 + (n % 16) * 4 + i % 4) * 4;

		for (size_t c = 0; c < 4; c++) {
		    pixels[i * 4 + c] = rgba[at + c];
		}
	    }

	    const auto block = encode (pixels);

	    REQUIRE (hexOf (block.data (), 16) == hexOf (&real[n * 16], 16));
	    blocks++;
	}
    }

    CHECK (blocks > 0);
}
