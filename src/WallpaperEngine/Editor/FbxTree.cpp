#include "FbxTree.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>

#include <zlib.h>

#include "WallpaperEngine/Data/Utils/WordChar.h"

namespace WallpaperEngine::Editor::Fbx {
float fastAtof (const char* c) {
    float f = 0.0f;
    const bool inv = *c == '-';

    if (inv || *c == '+') {
	++c;
    }

    const auto digits = [] (const char*& at, unsigned limit, unsigned& count) {
	uint64_t value = 0;
	const char* start = at;

	count = 0;

	while (*at >= '0' && *at <= '9') {
	    const uint64_t next = value * 10 + static_cast<uint64_t> (*at - '0');

	    // an overflow gives 0 and leaves the position where it was, like Assimp's strtoul10_64
	    if (next < value) {
		at = start;

		return static_cast<uint64_t> (0);
	    }

	    value = next;
	    ++at;
	    ++count;

	    if (limit != 0 && count == limit) {
		while (*at >= '0' && *at <= '9') {
		    ++at;
		}

		break;
	    }
	}

	return value;
    };
    unsigned count = 0;

    if (*c != '.') {
	f = static_cast<float> (digits (c, 0, count));
    }

    if (*c == '.' && c[1] >= '0' && c[1] <= '9') {
	++c;

	unsigned diff = 15;
	const uint64_t fraction = digits (c, 15, count);

	// the count is only reported when the digits ended before the limit
	if (count < 15) {
	    diff = count;
	}

	static const double table[16] = { 0.0,  0.1,  0.01,  0.001, 0.0001, 0.00001, 0.000001, 0.0000001,
					  1e-8, 1e-9, 1e-10, 1e-11, 1e-12,  1e-13,   1e-14,    1e-15 };
	auto pl = static_cast<double> (fraction);

	pl *= table[diff];
	f += static_cast<float> (pl);
    } else if (*c == '.') {
	++c;
    }

    if (*c == 'e' || *c == 'E') {
	++c;

	const bool negative = *c == '-';

	if (negative || *c == '+') {
	    ++c;
	}

	auto exponent = static_cast<float> (digits (c, 0, count));

	if (negative) {
	    exponent = -exponent;
	}

	f *= std::pow (10.0f, exponent);
    }

    return inv ? -f : f;
}

namespace {
    int64_t integerOf (double number) {
	return std::fabs (number) < 0x1p63 ? static_cast<int64_t> (number) : std::numeric_limits<int64_t>::min ();
    }

    struct Reader {
	const std::string& data;
	size_t at = 0;
	uint32_t version = 0;
	int depth = 0;

	template <typename T> T take () {
	    if (at + sizeof (T) > data.size ()) {
		throw std::runtime_error ("the FBX file ends in the middle of a record");
	    }

	    T value;

	    std::memcpy (&value, data.data () + at, sizeof (T));
	    at += sizeof (T);

	    return value;
	}

	std::string bytes (size_t count) {
	    if (at + count > data.size ()) {
		throw std::runtime_error ("the FBX file ends in the middle of a record");
	    }

	    std::string out = data.substr (at, count);

	    at += count;

	    return out;
	}

	template <typename T> void numbers (Property& property, uint32_t count, uint32_t encoding, uint32_t packed) {
	    std::string raw = bytes (packed);

	    if (encoding == 1) {
		// zlib cannot make more than about 1000 bytes of one: a count beyond that is a damaged (or hostile)
		// file, not a reason to allocate
		if (static_cast<uint64_t> (count) * sizeof (T) > static_cast<uint64_t> (raw.size ()) * 1100 + 64) {
		    throw std::runtime_error ("an FBX array claims more than it can hold");
		}

		std::string inflated (static_cast<size_t> (count) * sizeof (T), '\0');
		auto size = static_cast<uLongf> (inflated.size ());

		if (uncompress (
			reinterpret_cast<Bytef*> (inflated.data ()), &size,
			reinterpret_cast<const Bytef*> (raw.data ()), static_cast<uLong> (raw.size ())
		    ) != Z_OK
		    || size != inflated.size ()) {
		    throw std::runtime_error ("an FBX array does not unpack");
		}

		raw = std::move (inflated);
	    } else if (raw.size () < static_cast<size_t> (count) * sizeof (T)) {
		throw std::runtime_error ("an FBX array is shorter than it says");
	    }

	    property.kind = 'A';
	    property.array.resize (count);

	    for (uint32_t i = 0; i < count; i++) {
		T value;

		std::memcpy (&value, raw.data () + static_cast<size_t> (i) * sizeof (T), sizeof (T));
		property.array[i] = static_cast<double> (value);
	    }
	}

	Property property () {
	    Property property;
	    const char type = static_cast<char> (take<uint8_t> ());

	    switch (type) {
		case 'Y':
		    property.integer = take<int16_t> ();
		    property.number = static_cast<double> (property.integer);
		    break;
		case 'C':
		    property.integer = take<uint8_t> ();
		    property.number = static_cast<double> (property.integer);
		    break;
		case 'I':
		    property.integer = take<int32_t> ();
		    property.number = static_cast<double> (property.integer);
		    break;
		case 'L':
		    property.integer = take<int64_t> ();
		    property.number = static_cast<double> (property.integer);
		    break;
		case 'F':
		    property.number = take<float> ();
		    property.integer = integerOf (property.number);
		    break;
		case 'D':
		    property.number = take<double> ();
		    property.integer = integerOf (property.number);
		    break;
		case 'S':
		case 'R':
		    {
			property.kind = type;
			property.text = bytes (take<uint32_t> ());
			break;
		    }
		case 'f':
		case 'd':
		case 'l':
		case 'i':
		case 'b':
		case 'c':
		    {
			const auto length = take<uint32_t> ();
			const auto encoding = take<uint32_t> ();
			const auto packed = take<uint32_t> ();

			if (type == 'f') {
			    numbers<float> (property, length, encoding, packed);
			} else if (type == 'd') {
			    numbers<double> (property, length, encoding, packed);
			} else if (type == 'l') {
			    numbers<int64_t> (property, length, encoding, packed);
			} else if (type == 'i') {
			    numbers<int32_t> (property, length, encoding, packed);
			} else {
			    numbers<uint8_t> (property, length, encoding, packed);
			}

			break;
		    }
		default:
		    throw std::runtime_error ("an FBX property has an unknown type");
	    }

	    return property;
	}

	bool node (Node& out, size_t end) {
	    if (depth > 64) {
		throw std::runtime_error ("the FBX file nests its records too deep");
	    }

	    struct Level {
		int& depth;
		explicit Level (int& d) : depth (d) { depth++; }
		~Level () { depth--; }
	    } level (depth);
	    const bool wide = version >= 7500;
	    const uint64_t endOffset = wide ? take<uint64_t> () : take<uint32_t> ();
	    const uint64_t count = wide ? take<uint64_t> () : take<uint32_t> ();
	    const uint64_t listLength = wide ? take<uint64_t> () : take<uint32_t> ();
	    const auto nameLength = take<uint8_t> ();

	    if (endOffset == 0) {
		return false;
	    }

	    // a record that reaches past the one around it would be read again behind that one, twice as often a level
	    if (endOffset > end || endOffset < at) {
		throw std::runtime_error ("a record of the FBX file points outside it");
	    }

	    out.name = bytes (nameLength);

	    if (at > endOffset || listLength > endOffset - at) {
		throw std::runtime_error ("a record of the FBX file points outside it");
	    }

	    const size_t listEnd = at + static_cast<size_t> (listLength);

	    for (uint64_t i = 0; i < count; i++) {
		out.properties.push_back (property ());

		if (at > listEnd) {
		    throw std::runtime_error ("a record of the FBX file is longer than it says");
		}
	    }

	    at = listEnd;

	    while (at < endOffset) {
		Node child;

		if (!node (child, static_cast<size_t> (endOffset))) {
		    break;
		}

		out.children.push_back (std::move (child));
	    }

	    at = static_cast<size_t> (endOffset);

	    return true;
	}
    };

    std::vector<Node> parseBinary (const std::string& data) {
	static const char MAGIC[] = "Kaydara FBX Binary  ";
	Reader reader { data };
	std::vector<Node> roots;

	reader.at = 23;
	reader.version = reader.take<uint32_t> ();

	while (reader.at + 13 < data.size ()) {
	    Node root;

	    if (!reader.node (root, data.size ())) {
		break;
	    }

	    roots.push_back (std::move (root));
	}

	(void)MAGIC;

	return roots;
    }

    struct Ascii {
	const std::string& text;
	size_t at = 0;
	int depth = 0;

	void blank () {
	    while (at < text.size ()) {
		if (text[at] == ';') {
		    while (at < text.size () && text[at] != '\n') {
			at++;
		    }
		} else if (std::isspace (static_cast<unsigned char> (text[at]))) {
		    at++;
		} else {
		    break;
		}
	    }
	}

	std::string word () {
	    std::string out;

	    while (at < text.size () && Data::Utils::isWordChar (text[at])) {
		out += text[at++];
	    }

	    return out;
	}

	bool nodes (std::vector<Node>& out) {
	    if (depth > 64) {
		throw std::runtime_error ("the FBX file nests its records too deep");
	    }

	    struct Level {
		int& depth;
		explicit Level (int& d) : depth (d) { depth++; }
		~Level () { depth--; }
	    } level (depth);

	    for (;;) {
		blank ();

		if (at >= text.size ()) {
		    return true;
		}

		if (text[at] == '}') {
		    at++;

		    return false;
		}

		Node node;

		node.name = word ();

		if (node.name.empty () || at >= text.size () || text[at] != ':') {
		    throw std::runtime_error ("an ASCII FBX record is not 'Name:'");
		}

		at++;
		values (node);
		out.push_back (std::move (node));
	    }
	}

	Property quotedValue () {
	    const size_t end = text.find ('"', at + 1);

	    if (end == std::string::npos) {
		throw std::runtime_error ("an ASCII FBX string does not end");
	    }

	    Property property;

	    property.kind = 'S';
	    property.text = text.substr (at + 1, end - at - 1);
	    at = end + 1;

	    return property;
	}

	Property arrayValue () {
	    Property property;

	    at++;
	    word ();

	    while (at < text.size () && std::isdigit (static_cast<unsigned char> (text[at]))) {
		at++;
	    }

	    blank ();

	    if (at < text.size () && text[at] == '{') {
		at++;
		std::vector<Node> inner;

		nodes (inner);
		property.kind = 'A';

		for (const Node& block : inner) {
		    if (block.name == "a") {
			for (const Property& number : block.properties) {
			    property.array.push_back (number.number);
			}
		    }
		}
	    }

	    return property;
	}

	Property numberValue () {
	    Property property;
	    size_t end = at;

	    while (end < text.size ()
		   && std::string_view ("0123456789+-.eE").find (text[end]) != std::string_view::npos) {
		end++;
	    }

	    // std::stod throws for a number too small for a double
	    const std::string written = text.substr (at, end - at);
	    char* rest = nullptr;

	    property.number = std::strtod (written.c_str (), &rest);
	    property.integer = integerOf (property.number);

	    const auto used = static_cast<size_t> (rest - written.c_str ());

	    if (used == 0) {
		throw std::runtime_error ("an ASCII FBX value is not understood");
	    }

	    // a number with a fraction or an exponent is a float of the importer's own reading
	    if (std::string_view (text).substr (at, used).find_first_of (".eE") != std::string_view::npos) {
		property.number = static_cast<double> (fastAtof (text.c_str () + at));
	    }

	    try {
		size_t usedInteger = 0;
		const int64_t exact = std::stoll (text.substr (at, 24), &usedInteger);

		if (usedInteger == used) {
		    property.integer = exact;
		}
	    } catch (const std::exception&) { }

	    at += used;

	    return property;
	}

	// a letter value (T / Y / N / C) or the next record's name: a name is followed by ':'
	std::optional<Property> letterValue () {
	    const size_t start = at;
	    const std::string symbol = word ();

	    if (at < text.size () && text[at] == ':') {
		at = start;

		return std::nullopt;
	    }

	    Property property;

	    property.kind = 'S';
	    property.text = symbol;

	    return property;
	}

	void values (Node& node) {
	    for (;;) {
		blank ();

		if (at >= text.size ()) {
		    return;
		}

		const char c = text[at];

		if (c == '{') {
		    at++;
		    nodes (node.children);

		    return;
		}

		if (c == '}') {
		    return;
		}

		if (c == ',') {
		    at++;

		    continue;
		}

		if (c == '"') {
		    node.properties.push_back (quotedValue ());
		} else if (c == '*') {
		    node.properties.push_back (arrayValue ());
		} else if (c == '-' || c == '+' || c == '.' || std::isdigit (static_cast<unsigned char> (c))) {
		    node.properties.push_back (numberValue ());
		} else if (std::isalpha (static_cast<unsigned char> (c))) {
		    auto property = letterValue ();

		    if (!property) {
			return;
		    }

		    node.properties.push_back (std::move (*property));
		} else {
		    throw std::runtime_error ("an ASCII FBX value is not understood");
		}
	    }
	}
    };
}

std::vector<Node> parseTree (const std::string& data) {
    std::vector<Node> roots;

    if (data.starts_with ("Kaydara FBX Binary")) {
	roots = parseBinary (data);
    } else {
	Ascii ascii { data };

	ascii.nodes (roots);
    }

    return roots;
}

ObjectIndex indexObjects (const std::vector<Node>& roots) {
    ObjectIndex index;

    for (const Node& root : roots) {
	if (root.name == "Objects") {
	    index.objects = &root;
	} else if (root.name == "Connections") {
	    index.connections = &root;
	} else if (root.name == "GlobalSettings") {
	    index.settings = &root;
	}
    }

    if (index.objects == nullptr) {
	throw std::runtime_error ("this is not an FBX file: no Objects");
    }

    for (const Node& object : index.objects->children) {
	if (!object.properties.empty ()) {
	    index.byId[object.properties[0].integer] = &object;
	}
    }

    if (index.connections != nullptr) {
	for (const Node& link : index.connections->children) {
	    if (link.name == "C" && link.properties.size () >= 3) {
		index.links.push_back (
		    { link.properties[1].integer, link.properties[2].integer,
		      link.properties.size () > 3 ? link.properties[3].text : std::string () }
		);
		index.linksInto[index.links.back ().destination].push_back (index.links.back ());
	    }
	}
    }

    return index;
}
}
