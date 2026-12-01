#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Scripting/ScriptEngine.h"

using WallpaperEngine::Scripting::enumPropertyValue;

// live WE (tools/wecompare/probes/api_cases.py group enumjson): the JSON text of an enum property goes through the
// table, so another spelling reads as the table's default entry
TEST_CASE ("An enum property reads as a table entry") {
    CHECK (enumPropertyValue ("horizontalalign", "center") == "center");
    CHECK (enumPropertyValue ("horizontalalign", "CENTER") == "left");
    CHECK (enumPropertyValue ("horizontalalign", "bogus") == "left");
    CHECK (enumPropertyValue ("verticalalign", "Top") == "center");
    CHECK (enumPropertyValue ("depthtest", "enabled") == "enabled");
    CHECK (enumPropertyValue ("depthtest", "Enabled") == "disabled");
    CHECK (enumPropertyValue ("alignment", "TopLeft") == "center");
    CHECK (enumPropertyValue ("alignment", "topleft") == "topleft");
    CHECK (enumPropertyValue ("anchor", "x") == "none");
    CHECK (enumPropertyValue ("light", "bogus") == "point");
}

TEST_CASE ("Other string properties are left alone") {
    CHECK (enumPropertyValue ("text", "bogus") == "bogus");
    CHECK (enumPropertyValue ("name", "") == "");
}
