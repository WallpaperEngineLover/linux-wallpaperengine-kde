#include "PropertyCondition.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

#include "ScriptNumber.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperEngine/Data/Utils/WordChar.h"

namespace WallpaperEngine::Editor::PropertyCondition {
namespace {
    struct Failure : std::runtime_error {
	using std::runtime_error::runtime_error;
    };

    double numberOf (const Value& value) {
	if (const auto* number = std::get_if<double> (&value.data)) {
	    return *number;
	}

	if (const auto* flag = std::get_if<bool> (&value.data)) {
	    return *flag ? 1.0 : 0.0;
	}

	if (const auto* text = std::get_if<std::string> (&value.data)) {
	    if (text->find_first_not_of (" \t\r\n") == std::string::npos) {
		return 0.0;
	    }

	    char* end = nullptr;
	    const double parsed = std::strtod (text->c_str (), &end);

	    while (end != nullptr && *end != '\0' && std::isspace (static_cast<unsigned char> (*end))) {
		end++;
	    }

	    return end != nullptr && *end == '\0' ? parsed : std::nan ("");
	}

	return std::nan ("");
    }

    std::string textOf (const Value& value) {
	if (const auto* text = std::get_if<std::string> (&value.data)) {
	    return *text;
	}

	if (const auto* flag = std::get_if<bool> (&value.data)) {
	    return *flag ? "true" : "false";
	}

	if (const auto* number = std::get_if<double> (&value.data)) {
	    return scriptNumber (*number);
	}

	if (const auto* list = std::get_if<List> (&value.data)) {
	    std::string out;

	    for (size_t i = 0; i < list->size (); i++) {
		out += (i > 0 ? "," : "") + textOf ((*list)[i]);
	    }

	    return out;
	}

	return "undefined";
    }

    bool strictEqual (const Value& a, const Value& b) {
	if (a.data.index () != b.data.index ()) {
	    return false;
	}

	if (a.undefined ()) {
	    return true;
	}

	if (const auto* x = std::get_if<double> (&a.data)) {
	    return *x == std::get<double> (b.data);
	}

	if (const auto* x = std::get_if<bool> (&a.data)) {
	    return *x == std::get<bool> (b.data);
	}

	if (const auto* x = std::get_if<std::string> (&a.data)) {
	    return *x == std::get<std::string> (b.data);
	}

	return false;
    }

    bool looseEqual (const Value& a, const Value& b) {
	if (a.data.index () == b.data.index ()) {
	    return strictEqual (a, b);
	}

	if (a.undefined () || b.undefined ()) {
	    return false;
	}

	if (std::holds_alternative<List> (a.data) || std::holds_alternative<List> (b.data)) {
	    return textOf (a) == textOf (b);
	}

	return numberOf (a) == numberOf (b);
    }

    class Parser {
    public:
	Parser (const std::string& text, const Lookup& lookup) : m_text (text), m_lookup (lookup) { }

	Value run () {
	    Value value = conditional ();

	    skip ();

	    while (peek () == ';') {
		m_at++;
		skip ();
	    }

	    if (m_at != m_text.size ()) {
		throw Failure ("unexpected text");
	    }

	    return value;
	}

    private:
	// brackets, signs and ?: are read with a few calls each: a downloaded wallpaper's condition could use up the
	// stack
	class Level {
	public:
	    explicit Level (int& depth) : m_depth (depth) {
		if (depth >= DEEPEST) {
		    throw Failure ("nested too deep");
		}

		depth++;
	    }
	    ~Level () { m_depth--; }

	    Level (const Level&) = delete;
	    Level& operator= (const Level&) = delete;

	private:
	    static constexpr int DEEPEST = 256;

	    int& m_depth;
	};

	const std::string& m_text;
	const Lookup& m_lookup;
	size_t m_at = 0;
	int m_depth = 0;

	[[nodiscard]] char peek () const { return m_at < m_text.size () ? m_text[m_at] : '\0'; }

	void skip () {
	    while (m_at < m_text.size () && std::isspace (static_cast<unsigned char> (m_text[m_at]))) {
		m_at++;
	    }
	}

	bool take (const char* token) {
	    skip ();

	    const size_t length = std::char_traits<char>::length (token);

	    if (m_text.compare (m_at, length, token) == 0) {
		m_at += length;

		return true;
	    }

	    return false;
	}

	bool takeOperator (const char* token, const char* notFollowedBy = "") {
	    skip ();

	    const size_t length = std::char_traits<char>::length (token);

	    if (m_text.compare (m_at, length, token) != 0) {
		return false;
	    }

	    const char next = m_at + length < m_text.size () ? m_text[m_at + length] : '\0';

	    if (next != '\0' && std::string (notFollowedBy).find (next) != std::string::npos) {
		return false;
	    }

	    m_at += length;

	    return true;
	}

	Value conditional () {
	    const Level level (m_depth);
	    Value test = logicalOr ();

	    if (takeOperator ("?")) {
		Value yes = conditional ();

		if (!take (":")) {
		    throw Failure ("missing :");
		}

		Value no = conditional ();

		return truthy (test) ? yes : no;
	    }

	    return test;
	}

	Value logicalOr () {
	    Value left = logicalAnd ();

	    while (takeOperator ("||")) {
		Value right = logicalAnd ();

		left = truthy (left) ? left : right;
	    }

	    return left;
	}

	Value logicalAnd () {
	    Value left = equality ();

	    while (takeOperator ("&&")) {
		Value right = equality ();

		left = truthy (left) ? right : left;
	    }

	    return left;
	}

	Value equality () {
	    Value left = relational ();

	    for (;;) {
		if (takeOperator ("===")) {
		    left = strictEqual (left, relational ());
		} else if (takeOperator ("!==")) {
		    left = !strictEqual (left, relational ());
		} else if (takeOperator ("==")) {
		    left = looseEqual (left, relational ());
		} else if (takeOperator ("!=")) {
		    left = !looseEqual (left, relational ());
		} else {
		    return left;
		}
	    }
	}

	static bool compare (const Value& a, const Value& b, char kind, bool orEqual) {
	    if (std::holds_alternative<std::string> (a.data) && std::holds_alternative<std::string> (b.data)) {
		const int order = std::get<std::string> (a.data).compare (std::get<std::string> (b.data));

		return kind == '<' ? (orEqual ? order <= 0 : order < 0) : (orEqual ? order >= 0 : order > 0);
	    }

	    const double x = numberOf (a);
	    const double y = numberOf (b);

	    if (std::isnan (x) || std::isnan (y)) {
		return false;
	    }

	    return kind == '<' ? (orEqual ? x <= y : x < y) : (orEqual ? x >= y : x > y);
	}

	Value relational () {
	    Value left = additive ();

	    for (;;) {
		if (takeOperator ("<=")) {
		    left = compare (left, additive (), '<', true);
		} else if (takeOperator (">=")) {
		    left = compare (left, additive (), '>', true);
		} else if (takeOperator ("<")) {
		    left = compare (left, additive (), '<', false);
		} else if (takeOperator (">")) {
		    left = compare (left, additive (), '>', false);
		} else {
		    return left;
		}
	    }
	}

	Value additive () {
	    Value left = multiplicative ();

	    for (;;) {
		if (takeOperator ("+")) {
		    Value right = multiplicative ();

		    if (std::holds_alternative<std::string> (left.data)
			|| std::holds_alternative<std::string> (right.data)) {
			left = textOf (left) + textOf (right);
		    } else {
			left = numberOf (left) + numberOf (right);
		    }
		} else if (takeOperator ("-")) {
		    left = numberOf (left) - numberOf (multiplicative ());
		} else {
		    return left;
		}
	    }
	}

	Value multiplicative () {
	    Value left = unary ();

	    for (;;) {
		if (takeOperator ("*")) {
		    left = numberOf (left) * numberOf (unary ());
		} else if (takeOperator ("/")) {
		    left = numberOf (left) / numberOf (unary ());
		} else if (takeOperator ("%")) {
		    left = std::fmod (numberOf (left), numberOf (unary ()));
		} else {
		    return left;
		}
	    }
	}

	Value unary () {
	    const Level level (m_depth);

	    if (takeOperator ("!", "=")) {
		return !truthy (unary ());
	    }

	    if (takeOperator ("-")) {
		return -numberOf (unary ());
	    }

	    if (takeOperator ("+")) {
		return numberOf (unary ());
	    }

	    return postfix ();
	}

	Value postfix () {
	    Value value = primary ();

	    for (;;) {
		skip ();

		if (peek () != '.') {
		    return value;
		}

		m_at++;

		const std::string name = identifier ();

		if (name.empty ()) {
		    throw Failure ("missing member name");
		}

		skip ();

		if (peek () == '(') {
		    m_at++;

		    std::vector<Value> arguments;

		    skip ();

		    if (peek () != ')') {
			do {
			    arguments.push_back (conditional ());
			} while (take (","));
		    }

		    if (!take (")")) {
			throw Failure ("missing )");
		    }

		    value = call (value, name, arguments);
		} else {
		    value = member (value, name);
		}
	    }
	}

	static Value member (const Value& value, const std::string& name) {
	    if (name == "length") {
		if (const auto* list = std::get_if<List> (&value.data)) {
		    return static_cast<double> (list->size ());
		}

		if (const auto* text = std::get_if<std::string> (&value.data)) {
		    return static_cast<double> (text->size ());
		}
	    }

	    return {};
	}

	static Value call (const Value& value, const std::string& name, const std::vector<Value>& arguments) {
	    if (name == "includes" && !arguments.empty ()) {
		if (const auto* list = std::get_if<List> (&value.data)) {
		    for (const Value& item : *list) {
			if (strictEqual (item, arguments[0])) {
			    return true;
			}
		    }

		    return false;
		}

		if (const auto* text = std::get_if<std::string> (&value.data)) {
		    return text->find (textOf (arguments[0])) != std::string::npos;
		}
	    }

	    if (name == "toString") {
		return textOf (value);
	    }

	    if (name == "toLowerCase" && std::holds_alternative<std::string> (value.data)) {
		return Data::Utils::lowerCase (std::get<std::string> (value.data));
	    }

	    return {};
	}

	std::string identifier () {
	    skip ();

	    const size_t start = m_at;

	    while (m_at < m_text.size () && (Data::Utils::isWordChar (m_text[m_at]) || m_text[m_at] == '$')) {
		m_at++;
	    }

	    return m_text.substr (start, m_at - start);
	}

	Value primary () {
	    skip ();

	    const char c = peek ();

	    if (c == '(') {
		m_at++;

		Value inner = conditional ();

		if (!take (")")) {
		    throw Failure ("missing )");
		}

		return inner;
	    }

	    if (c == '[') {
		m_at++;

		List items;

		skip ();

		if (peek () != ']') {
		    do {
			items.push_back (conditional ());
		    } while (take (","));
		}

		if (!take ("]")) {
		    throw Failure ("missing ]");
		}

		return items;
	    }

	    if (c == '\'' || c == '"') {
		m_at++;

		std::string out;

		while (m_at < m_text.size () && m_text[m_at] != c) {
		    if (m_text[m_at] == '\\' && m_at + 1 < m_text.size ()) {
			m_at++;
		    }

		    out += m_text[m_at++];
		}

		if (m_at >= m_text.size ()) {
		    throw Failure ("unterminated string");
		}

		m_at++;

		return out;
	    }

	    if (std::isdigit (static_cast<unsigned char> (c))
		|| (c == '.' && m_at + 1 < m_text.size ()
		    && std::isdigit (static_cast<unsigned char> (m_text[m_at + 1])))) {
		char* end = nullptr;
		const double number = std::strtod (m_text.c_str () + m_at, &end);

		m_at = static_cast<size_t> (end - m_text.c_str ());

		return number;
	    }

	    const std::string name = identifier ();

	    if (name.empty ()) {
		throw Failure ("unexpected character");
	    }

	    if (name == "true") {
		return true;
	    }

	    if (name == "false") {
		return false;
	    }

	    if (name == "null" || name == "undefined") {
		return {};
	    }

	    if (name == "NaN") {
		return std::nan ("");
	    }

	    return lookupProperty (name);
	}

	Value lookupProperty (const std::string& name) {
	    // `name.value` is the property's value, any other member of a property is undefined
	    const auto found = m_lookup ? m_lookup (name) : std::nullopt;

	    skip ();

	    if (peek () != '.') {
		return found.has_value () ? Value (true) : Value ();
	    }

	    const size_t before = m_at;

	    m_at++;

	    if (identifier () != "value") {
		m_at = before;

		return found.has_value () ? Value (true) : Value ();
	    }

	    return found.value_or (Value ());
	}
    };
}

bool truthy (const Value& value) {
    if (value.undefined ()) {
	return false;
    }

    if (const auto* flag = std::get_if<bool> (&value.data)) {
	return *flag;
    }

    if (const auto* number = std::get_if<double> (&value.data)) {
	return *number != 0.0 && !std::isnan (*number);
    }

    if (const auto* text = std::get_if<std::string> (&value.data)) {
	return !text->empty ();
    }

    return true;
}

std::optional<Value> evaluate (const std::string& expression, const Lookup& lookup) {
    try {
	return Parser (expression, lookup).run ();
    } catch (const Failure&) {
	return std::nullopt;
    }
}

bool holds (const std::string& expression, const Lookup& lookup) {
    if (expression.find_first_not_of (" \t\r\n;") == std::string::npos) {
	return true;
    }

    const auto value = evaluate (expression, lookup);

    return !value.has_value () || truthy (*value);
}
}
