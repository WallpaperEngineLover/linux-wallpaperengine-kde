#pragma once

#include <v8.h>

namespace WallpaperEngine::Scripting {
// the IEditorDrawContext an editorDraw export gets, its functions draw into ScriptEngine::editorDrawing ()
v8::Local<v8::Object> makeEditorDrawObject (v8::Local<v8::Context> context);
}
