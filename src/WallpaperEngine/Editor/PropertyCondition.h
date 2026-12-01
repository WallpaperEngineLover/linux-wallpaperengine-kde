#pragma once

#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace WallpaperEngine::Editor::PropertyCondition {
// A user property's `condition` is a JavaScript expression over the other properties (`mode.value == 2 && show.value`,
// `[1, 2, 3].includes(count.value)`): the property list of the original shows a row only while it holds. This reads
// the part of the language the library's conditions use: literals, arrays with `includes`, member access
// (`name.value`),
// `! - +`, `* / %`, `+ -`, `< <= > >=`, `== != === !==`, `&& ||` and `?:`.
struct Value;
using List = std::vector<Value>;

struct Value {
    std::variant<std::monostate, bool, double, std::string, List> data;

    Value () = default;
    Value (bool v) : data (v) { }
    Value (double v) : data (v) { }
    Value (const char* v) : data (std::string (v)) { }
    Value (std::string v) : data (std::move (v)) { }
    Value (List v) : data (std::move (v)) { }

    [[nodiscard]] bool undefined () const { return std::holds_alternative<std::monostate> (data); }
};

using Lookup = std::function<std::optional<Value> (const std::string& name)>;

// the expression's truth, JavaScript's rules; an empty expression holds, one that does not parse holds too (a row is
// never hidden by a condition nobody can read)
bool holds (const std::string& expression, const Lookup& lookup);

std::optional<Value> evaluate (const std::string& expression, const Lookup& lookup);

bool truthy (const Value& value);
}
