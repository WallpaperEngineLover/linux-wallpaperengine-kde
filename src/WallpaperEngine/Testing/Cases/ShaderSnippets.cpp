#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/ShaderSnippets.h"

using namespace WallpaperEngine::Editor;

TEST_CASE ("shader snippets have a block each", "[editor]") {
    std::string shader = "\nvoid main() {\n}\n";

    shader = ShaderSnippets::addUniform (shader, { "float", "g_Time", {} });
    CHECK (shader == "\nuniform float g_Time;\n\nvoid main() {\n}\n");
    shader = ShaderSnippets::addInclude (shader, "common.h");
    CHECK (shader == "\n#include \"common.h\"\n\nuniform float g_Time;\n\nvoid main() {\n}\n");
    CHECK (ShaderSnippets::addInclude (shader, "common.h") == shader);
    shader = ShaderSnippets::addCombo (shader, "{}");
    CHECK (shader == "\n// [COMBO] {}\n\n#include \"common.h\"\n\nuniform float g_Time;\n\nvoid main() {\n}\n");

    const auto sampled = ShaderSnippets::addSampler (shader, "{\"a\":1}");

    REQUIRE (sampled);
    CHECK (
	sampled->find ("uniform float g_Time;\nuniform sampler2D g_Texture0; // {\"a\":1}\n\nvoid") != std::string::npos
    );
    CHECK (ShaderSnippets::addSampler (*sampled, "{}")->find ("sampler2D g_Texture1;") != std::string::npos);
    CHECK_FALSE (ShaderSnippets::addSampler ("g_Texture9", "{}"));
    CHECK (ShaderSnippets::addUniform ("", { "float", "a", {} }) == "uniform float a;\n\n");
}
