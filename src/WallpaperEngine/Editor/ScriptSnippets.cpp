#include "ScriptSnippets.h"
#include "ShaderAnnotations.h"

#include <algorithm>
#include <map>
#include <string_view>

namespace WallpaperEngine::Editor::ScriptSnippets {
namespace {
    constexpr std::string_view IMPORT = "import * as";
    constexpr std::string_view PROPERTIES = "export var scriptProperties = createScriptProperties()";
    constexpr std::string_view FINISH = "\t.finish();";

    std::string comment (const std::string& text) { return "/**\n * " + text + "\n */\n"; }

    std::string valueComment (const std::string& type, const std::string& property, const std::string& more = {}) {
	return comment (
	    "@param {" + type + "} value - for property '" + property + "'" + more + "\n * @return {" + type
	    + "} - update current property value"
	);
    }

    std::vector<std::string> linesOf (const std::string& text) {
	std::vector<std::string> lines (1);

	for (const char c : text) {
	    if (c == '\n') {
		lines.emplace_back ();
	    } else if (c != '\r') {
		lines.back () += c;
	    }
	}

	return lines;
    }

    size_t lineWith (const std::vector<std::string>& lines, std::string_view text, size_t from = 0) {
	return static_cast<size_t> (
	    std::find_if (
		lines.begin () + static_cast<std::ptrdiff_t> (std::min (from, lines.size ())), lines.end (),
		[text] (const std::string& line) { return line.find (text) != std::string::npos; }
	    )
	    - lines.begin ()
	);
    }

    size_t afterImports (const std::vector<std::string>& lines, size_t line) {
	while (line < lines.size () && lines[line].find (IMPORT) != std::string::npos) {
	    line++;
	}

	return line;
    }

    // below the empty lines at the top and 'use strict'
    size_t afterHead (const std::vector<std::string>& lines) {
	size_t line = 0;

	while (line + 1 < lines.size () && lines[line].empty ()) {
	    line++;
	}

	return lines[line] == "'use strict';" ? line + 1 : line;
    }
}

const std::vector<Function>& functions () {
    static const std::vector<Function> all { { "init" },
					     { "update" },
					     { "resizeScreen" },
					     { "applyUserProperties" },
					     { "applyGeneralSettings" },
					     { "destroy" },
					     { "animationEvent" },
					     { "cameraEvent", false, true },
					     { "cursorEnter", true },
					     { "cursorLeave" },
					     { "cursorMove" },
					     { "cursorClick" },
					     { "cursorDown" },
					     { "cursorUp" },
					     { "editorDraw", true },
					     { "mediaStatusChanged", true },
					     { "mediaPlaybackChanged" },
					     { "mediaPropertiesChanged" },
					     { "mediaThumbnailChanged" },
					     { "mediaTimelineChanged" } };

    return all;
}

std::string start (const std::string& type, const std::string& property) {
    return "'use strict';\n\n" + valueComment (type, property)
	+ "export function update(value) {\n\t\n\treturn value;\n}\n";
}

std::string
addFunction (const std::string& script, const std::string& name, const std::string& type, const std::string& property) {
    static const std::map<std::string, std::pair<std::string, std::string>, std::less<>> arguments {
	{ "resizeScreen", { "{Vec2} size", "size" } },
	{ "applyUserProperties",
	  { "{Object} changedUserProperties - only includes user properties that were recently changed!",
	    "changedUserProperties" } },
	{ "applyGeneralSettings", { "{Object} generalSettings", "generalSettings" } },
	{ "editorDraw", { "{IEditorDrawContext} draw", "draw" } },
	{ "mediaStatusChanged", { "{MediaStatusEvent} event", "event" } },
	{ "mediaPlaybackChanged", { "{MediaPlaybackEvent} event", "event" } },
	{ "mediaPropertiesChanged", { "{MediaPropertiesEvent} event", "event" } },
	{ "mediaThumbnailChanged", { "{MediaThumbnailEvent} event", "event" } },
	{ "mediaTimelineChanged", { "{MediaTimelineEvent} event", "event" } }
    };
    std::string head;
    std::string argument;
    std::string body = "\t\n";

    if (name == "init" || name == "update") {
	head = valueComment (type, property);
	argument = "value";
	body = "\treturn value;\n";
    } else if (name == "animationEvent") {
	head = valueComment (type, property, "\n * @param {AnimationEvent} event - info about the event");
	argument = "event, value";
    } else if (name == "cameraEvent") {
	head = valueComment (type, property, "\n * @param {CameraEvent} event - info about the camera lifecycle event");
	argument = "event, value";
	body = "\treturn value;\n";
    } else if (const auto known = arguments.find (name); known != arguments.end ()) {
	head = comment ("@param " + known->second.first);
	argument = known->second.second;
    } else if (name.starts_with ("cursor")) {
	head = comment ("@param {CursorEvent} event");
	argument = "event";
    }

    return script + "\n" + head + "export function " + name + "(" + argument + ") {\n" + body + "}\n";
}

std::string addImport (const std::string& script, const std::string& module) {
    const std::string import = "import * as " + module + " from '" + module + "';";

    if (script.find (import) != std::string::npos) {
	return script;
    }

    const auto lines = linesOf (script);
    const size_t first = lineWith (lines, IMPORT);

    if (first < lines.size ()) {
	return insertAt (lines, afterImports (lines, first), import + "\n");
    }

    return insertAt (lines, afterHead (lines), "\n" + import + "\n");
}

std::string addProperty (const std::string& script, const std::string& property) {
    const auto lines = linesOf (script);
    std::string added;

    for (const auto& line : linesOf (property)) {
	added += line + "\n";
    }

    while (added.ends_with ("\n\n")) {
	added.pop_back ();
    }

    const size_t begin = lineWith (lines, PROPERTIES);

    if (const size_t end = lineWith (lines, FINISH, begin); end < lines.size ()) {
	return insertAt (lines, end, added);
    }

    size_t line = afterHead (lines);

    if (const size_t imports = lineWith (lines, IMPORT); imports < lines.size ()) {
	line = afterImports (lines, imports);
    }

    return insertAt (lines, line, "\n" + std::string (PROPERTIES) + "\n" + added + std::string (FINISH) + "\n");
}
}
