#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

namespace WallpaperEngine::Render::Shaders {
using MacroTable = std::unordered_map<std::string, std::string>;

/**
 * The #if / #elif expression evaluator of wallpaper64.exe 2.8.42 (lexer sub_140166A90, parser sub_140167E10 and the
 * levels under it). It is C's grammar on 32 bit ints with a few differences from a real preprocessor: whatever it
 * cannot read is skipped and the rest of the expression is ignored ("(1 ? 2 : 0) == 2" is true because it stops at
 * the '?'), a literal's fraction and u/f/l suffixes are dropped, an undefined name is 0, division and modulo by zero
 * give 0, a shift by more than 31 gives 0, and macros expand to their text up to 99 levels deep.
 */
int evaluateCondition (std::string_view expression, const MacroTable& macros);

/**
 * WE's directive pass over a shader (sub_14016B0E0): block comments become blanks, #ifdef / #ifndef / #if / #elif /
 * #else / #endif are resolved with the macros defined so far (#define and #undef lines edit the table and stay in the
 * text, the conditional lines and every line of an inactive branch become blanks), so what the shader compiler gets
 * has no conditionals left. Line numbers do not change.
 */
std::string resolveDirectives (std::string source, MacroTable& macros);
}
