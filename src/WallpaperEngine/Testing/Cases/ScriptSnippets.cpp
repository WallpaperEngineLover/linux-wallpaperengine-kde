#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/ScriptSnippets.h"

using namespace WallpaperEngine::Editor;

TEST_CASE ("script snippets go where the original puts them", "[editor]") {
    const std::string script = "'use strict';\n\nexport function update(value) {\n\treturn value;\n}\n";
    const std::string imported = ScriptSnippets::addImport (script, "WEMath");

    CHECK (imported == "'use strict';\n\nimport * as WEMath from 'WEMath';\n\n" + script.substr (15));
    CHECK (ScriptSnippets::addImport (imported, "WEMath") == imported);
    CHECK (
	ScriptSnippets::addImport (imported, "WEColor")
	== "'use strict';\n\nimport * as WEMath from 'WEMath';\nimport * as WEColor from 'WEColor';\n\n"
	    + script.substr (15)
    );

    const std::string one = ScriptSnippets::addProperty (imported, "\t.addSlider({\r\n\t})\r\n");

    CHECK (
	one
	== "'use strict';\n\nimport * as WEMath from 'WEMath';\n\nexport var scriptProperties = "
	   "createScriptProperties()\n\t.addSlider({\n\t})\n\t.finish();\n\n"
	    + script.substr (15)
    );
    CHECK (
	ScriptSnippets::addProperty (one, "\t.addText({})").find ("\t})\n\t.addText({})\n\t.finish();\n")
	!= std::string::npos
    );

    CHECK (
	ScriptSnippets::addFunction (script, "cursorMove", "Vec3", "origin")
	== script + "\n/**\n * @param {CursorEvent} event\n */\nexport function cursorMove(event) {\n\t\n}\n"
    );
    CHECK (ScriptSnippets::addFunction ("", "destroy", "Vec3", "origin") == "\nexport function destroy() {\n\t\n}\n");
    CHECK (
	ScriptSnippets::start ("Number", "alpha")
	== "'use strict';\n\n/**\n * @param {Number} value - for property 'alpha'\n * @return {Number} - update "
	   "current property value\n */\nexport function update(value) {\n\t\n\treturn value;\n}\n"
    );
}
