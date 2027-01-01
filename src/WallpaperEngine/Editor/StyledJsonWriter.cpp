#include "StyledJsonWriter.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace WallpaperEngine::Editor {
namespace {
    constexpr size_t RIGHT_MARGIN = 74;

    void quote (const std::string& text, std::string& out) {
	out += '"';

	for (const unsigned char c : text) {
	    switch (c) {
		case '"':
		    out += "\\\"";
		    break;
		case '\\':
		    out += "\\\\";
		    break;
		case '\n':
		    out += "\\n";
		    break;
		case '\r':
		    out += "\\r";
		    break;
		case '\t':
		    out += "\\t";
		    break;
		case '\b':
		    out += "\\b";
		    break;
		case '\f':
		    out += "\\f";
		    break;
		default:
		    if (c < 0x20) {
			char buffer[8];

			std::snprintf (buffer, sizeof (buffer), "\\u%04x", c);
			out += buffer;
		    } else {
			out += static_cast<char> (c);
		    }
	    }
	}

	out += '"';
    }

    std::string number (double value, DoubleStyle style) {
	if (!std::isfinite (value)) {
	    return std::isnan (value) ? "null" : (value > 0 ? "1e+9999" : "-1e+9999");
	}

	char buffer[40];

	if (style == DoubleStyle::Digits17) {
	    std::snprintf (buffer, sizeof (buffer), "%.17g", value);
	} else if (style == DoubleStyle::Digits8) {
	    std::snprintf (buffer, sizeof (buffer), "%.8g", value);
	} else {
	    // %g's own default of 6 digits, as many more as it takes to read back (library: farz 1e+08 next to 0.01 and
	    // 100.0)
	    for (int digits = 6; digits <= 17; digits++) {
		std::snprintf (buffer, sizeof (buffer), "%.*g", digits, value);

		if (std::strtod (buffer, nullptr) == value) {
		    break;
		}
	    }
	}

	std::string text = buffer;

	if (text.find_first_of (".en") == std::string::npos) {
	    text += ".0";
	}

	return text;
    }

    bool isContainer (const nlohmann::json& value) { return value.is_object () || value.is_array (); }

    std::string plain (const nlohmann::json& value, DoubleStyle style) {
	std::string out;

	if (value.is_string ()) {
	    quote (value.get_ref<const std::string&> (), out);
	} else if (value.is_boolean ()) {
	    out = value.get<bool> () ? "true" : "false";
	} else if (value.is_number_unsigned ()) {
	    out = std::to_string (value.get<unsigned long long> ());
	} else if (value.is_number_integer ()) {
	    out = std::to_string (value.get<long long> ());
	} else if (value.is_number_float ()) {
	    out = number (value.get<double> (), style);
	} else if (value.is_object ()) {
	    out = "{}";
	} else if (value.is_array ()) {
	    out = "[]";
	} else {
	    out = "null";
	}

	return out;
    }

    bool fitsOnOneLine (const nlohmann::json& array, DoubleStyle style) {
	const size_t count = array.size ();

	if (count * 3 >= RIGHT_MARGIN) {
	    return false;
	}

	size_t width = 4 + (count - 1) * 2;

	for (const auto& element : array) {
	    if (isContainer (element) && !element.empty ()) {
		return false;
	    }

	    width += plain (element, style).size ();
	}

	return width < RIGHT_MARGIN;
    }

    void tabs (std::string& out, int depth) { out.append (static_cast<size_t> (depth), '\t'); }

    // placed: the caller already started a line at this depth (array elements), otherwise a container opens on a new
    // one
    void write (const nlohmann::json& value, int depth, bool placed, DoubleStyle style, std::string& out) {
	if (!isContainer (value) || value.empty ()) {
	    out += plain (value, style);
	    return;
	}

	if (value.is_array () && fitsOnOneLine (value, style)) {
	    out += "[ ";

	    bool first = true;

	    for (const auto& element : value) {
		if (!first) {
		    out += ", ";
		}

		first = false;
		out += plain (element, style);
	    }

	    out += " ]";
	    return;
	}

	if (!placed) {
	    out += '\n';
	    tabs (out, depth);
	}

	out += value.is_object () ? '{' : '[';

	size_t index = 0;

	if (value.is_object ()) {
	    for (const auto& [key, member] : value.items ()) {
		out += '\n';
		tabs (out, depth + 1);
		quote (key, out);
		out += " : ";
		write (member, depth + 1, false, style, out);

		if (++index < value.size ()) {
		    out += ',';
		}
	    }
	} else {
	    for (const auto& element : value) {
		out += '\n';
		tabs (out, depth + 1);
		write (element, depth + 1, true, style, out);

		if (++index < value.size ()) {
		    out += ',';
		}
	    }
	}

	out += '\n';
	tabs (out, depth);
	out += value.is_object () ? '}' : ']';
    }

    void writeCompact (const nlohmann::json& value, std::string& out) {
	if (!isContainer (value) || value.empty ()) {
	    out += plain (value, DoubleStyle::Digits8);
	    return;
	}

	char separator = value.is_object () ? '{' : '[';

	for (const auto& [key, member] : value.items ()) {
	    out += separator;
	    separator = ',';

	    if (value.is_object ()) {
		quote (key, out);
		out += ':';
	    }

	    writeCompact (member, out);
	}

	out += value.is_object () ? '}' : ']';
    }
}

std::string writeStyled (const nlohmann::json& document, DoubleStyle doubles, LineEnding lines) {
    std::string out;

    write (document, 0, true, doubles, out);

    if (lines == LineEnding::Lf) {
	return out;
    }

    // a line feed inside a string is always escaped, so every raw one is a line end
    std::string converted;

    converted.reserve (out.size () + out.size () / 16);

    for (const char c : out) {
	if (c == '\n') {
	    converted += '\r';
	}

	converted += c;
    }

    return converted;
}

std::string writeCompact (const nlohmann::json& document) {
    std::string out;

    writeCompact (document, out);

    return out;
}
}
