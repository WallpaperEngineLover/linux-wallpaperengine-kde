#include "ConditionalDirectives.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace WallpaperEngine::Render::Shaders {
namespace {
    enum Token {
	End = 0,
	Number = 1,
	Identifier = 2,
	OpenParen = 3,
	CloseParen = 4,
	Not = 5,
	Equal = 6,
	NotEqual = 7,
	Less = 8,
	LessEqual = 9,
	Greater = 10,
	GreaterEqual = 11,
	LogicalAnd = 12,
	LogicalOr = 13,
	Plus = 14,
	Minus = 15,
	Multiply = 16,
	Divide = 17,
	Modulo = 18,
	BitAnd = 19,
	BitOr = 20,
	BitXor = 21,
	Tilde = 22,
	ShiftLeft = 23,
	ShiftRight = 24,
	Other = 25,
    };

    constexpr int MAX_MACRO_DEPTH = 99;
    // a macro that names itself twice (`#define A A A`) doubles at every level, the depth limit alone does not stop it
    constexpr int MAX_MACRO_EXPANSIONS = 20000;
    // `!!!!...` or `((((...` of a hostile shader would otherwise recurse until the stack is gone
    constexpr int MAX_NESTING = 256;

    bool isDigit (const char c) { return c >= '0' && c <= '9'; }
    bool isAlpha (const char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
    bool isSpace (const char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
    bool isHexDigit (const char c) { return isDigit (c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
    char lower (const char c) { return c >= 'A' && c <= 'Z' ? static_cast<char> (c + 32) : c; }

    int32_t wrap (const uint32_t value) { return static_cast<int32_t> (value); }
    uint32_t bits (const int32_t value) { return static_cast<uint32_t> (value); }

    /** sub_140166A90 */
    class Lexer {
    public:
	Lexer (const std::string_view text, const MacroTable& macros) : m_text (text), m_macros (macros) {
	    this->next ();
	}

	void next () {
	    for (;;) {
		this->skipBlanks ();

		if (this->m_position >= this->m_text.size ()) {
		    if (this->m_returns.empty ()) {
			this->token = End;

			return;
		    }

		    this->m_text = this->m_returns.back ().text;
		    this->m_position = this->m_returns.back ().position;
		    this->m_returns.pop_back ();

		    continue;
		}

		const char c = this->m_text[this->m_position];

		if (isDigit (c)) {
		    this->readNumber ();

		    return;
		}

		if (!isAlpha (c) && c != '_') {
		    this->readOperator ();

		    return;
		}

		if (this->readIdentifier ()) {
		    return;
		}
	    }
	}

	Token token = End;
	int32_t number = 0;
	std::string identifier;
	bool rawIdentifier = false;

    private:
	struct Return {
	    std::string_view text;
	    size_t position;
	};

	[[nodiscard]] char at (const size_t offset) const {
	    return this->m_position + offset < this->m_text.size () ? this->m_text[this->m_position + offset] : '\0';
	}

	void skipBlanks () {
	    while (this->m_position < this->m_text.size ()) {
		const char c = this->m_text[this->m_position];

		if (isSpace (c)) {
		    this->m_position++;
		} else if (c == '/' && this->at (1) == '/') {
		    while (this->m_position < this->m_text.size () && this->m_text[this->m_position] != '\n'
			   && this->m_text[this->m_position] != '\r') {
			this->m_position++;
		    }
		} else if (c == '/' && this->at (1) == '*') {
		    const size_t close = this->m_text.find ("*/", this->m_position + 2);

		    this->m_position = close == std::string_view::npos ? this->m_text.size () : close + 2;
		} else {
		    return;
		}
	    }
	}

	void readNumber () {
	    uint32_t value = 0;

	    if (this->at (0) == '0' && (this->at (1) == 'x' || this->at (1) == 'X')) {
		this->m_position += 2;

		while (this->m_position < this->m_text.size () && isHexDigit (this->m_text[this->m_position])) {
		    const char digit = lower (this->m_text[this->m_position]);

		    value = value * 16 + static_cast<uint32_t> (digit - (isDigit (digit) ? '0' : 'a' - 10));
		    this->m_position++;
		}
	    } else {
		while (this->m_position < this->m_text.size () && isDigit (this->m_text[this->m_position])) {
		    value = value * 10 + static_cast<uint32_t> (this->m_text[this->m_position] - '0');
		    this->m_position++;
		}
	    }

	    if (this->at (0) == '.') {
		this->m_position++;

		while (this->m_position < this->m_text.size () && isDigit (this->m_text[this->m_position])) {
		    this->m_position++;
		}
	    }

	    while (this->m_position < this->m_text.size ()) {
		const char suffix = lower (this->m_text[this->m_position]);

		if (suffix != 'u' && suffix != 'f' && suffix != 'l') {
		    break;
		}

		this->m_position++;
	    }

	    this->number = wrap (value);
	    this->token = Number;
	}

	void readOperator () {
	    const char c = this->m_text[this->m_position];
	    const char following = this->at (1);

	    this->m_position++;

	    switch (c) {
		case '(':
		    this->token = OpenParen;
		    return;
		case ')':
		    this->token = CloseParen;
		    return;
		case '+':
		    this->token = Plus;
		    return;
		case '-':
		    this->token = Minus;
		    return;
		case '*':
		    this->token = Multiply;
		    return;
		case '/':
		    this->token = Divide;
		    return;
		case '%':
		    this->token = Modulo;
		    return;
		case '~':
		    this->token = Tilde;
		    return;
		case '^':
		    this->token = BitXor;
		    return;
		default:
		    break;
	    }

	    const auto pair = [&] (const char second, const Token twice, const Token once) {
		if (following == second) {
		    this->m_position++;
		    this->token = twice;
		} else {
		    this->token = once;
		}
	    };

	    switch (c) {
		case '!':
		    pair ('=', NotEqual, Not);
		    return;
		case '=':
		    pair ('=', Equal, Other);
		    return;
		case '&':
		    pair ('&', LogicalAnd, BitAnd);
		    return;
		case '|':
		    pair ('|', LogicalOr, BitOr);
		    return;
		case '<':
		    if (following == '<') {
			this->m_position++;
			this->token = ShiftLeft;
		    } else {
			pair ('=', LessEqual, Less);
		    }

		    return;
		case '>':
		    if (following == '>') {
			this->m_position++;
			this->token = ShiftRight;
		    } else {
			pair ('=', GreaterEqual, Greater);
		    }

		    return;
		default:
		    this->token = Other;
		    return;
	    }
	}

	bool readIdentifier () {
	    const size_t start = this->m_position;

	    while (this->m_position < this->m_text.size ()
		   && (isAlpha (this->m_text[this->m_position]) || isDigit (this->m_text[this->m_position])
		       || this->m_text[this->m_position] == '_')) {
		this->m_position++;
	    }

	    this->identifier = std::string (this->m_text.substr (start, this->m_position - start));
	    this->token = Identifier;

	    if (this->rawIdentifier || this->identifier == "defined") {
		return true;
	    }

	    const auto macro = this->m_macros.find (this->identifier);

	    if (macro == this->m_macros.end () || this->m_returns.size () >= MAX_MACRO_DEPTH
		|| ++this->m_expansions > MAX_MACRO_EXPANSIONS) {
		return true;
	    }

	    this->m_returns.push_back ({ this->m_text, this->m_position });
	    this->m_text = macro->second;
	    this->m_position = 0;

	    return false;
	}

	std::string_view m_text;
	size_t m_position = 0;
	const MacroTable& m_macros;
	std::vector<Return> m_returns;
	int m_expansions = 0;
    };

    // NOLINTBEGIN (misc-no-recursion)
    /** sub_140167C00 and the levels over it, sub_140167B80 up to sub_1401670D0 */
    class Parser {
    public:
	Parser (const std::string_view expression, const MacroTable& macros) :
	    m_lexer (expression, macros), m_macros (macros) { }

	int32_t parse () { return this->logicalOr (); }

    private:
	Lexer m_lexer;
	const MacroTable& m_macros;

	Token token () const { return this->m_lexer.token; }
	void next () { this->m_lexer.next (); }

	struct Nesting {
	    explicit Nesting (int& depth) : m_depth (depth) { m_depth++; }
	    ~Nesting () { m_depth--; }
	    Nesting (const Nesting&) = delete;
	    Nesting& operator= (const Nesting&) = delete;

	    int& m_depth;
	};

	int m_nesting = 0;

	int32_t unary () {
	    const Nesting nesting (this->m_nesting);

	    if (this->m_nesting > MAX_NESTING) {
		return 0;
	    }

	    for (;;) {
		switch (this->token ()) {
		    case Not:
			this->next ();
			return this->unary () == 0;
		    case Tilde:
			this->next ();
			return ~this->unary ();
		    case Minus:
			this->next ();
			return wrap (0u - bits (this->unary ()));
		    case Plus:
			this->next ();
			continue;
		    default:
			break;
		}

		break;
	    }

	    switch (this->token ()) {
		case Number:
		    {
			const int32_t value = this->m_lexer.number;

			this->next ();

			return value;
		    }
		case Identifier:
		    if (this->m_lexer.identifier == "defined") {
			return this->defined ();
		    }

		    this->next ();

		    return 0;
		case OpenParen:
		    {
			this->next ();

			const int32_t value = this->logicalOr ();

			if (this->token () == CloseParen) {
			    this->next ();
			}

			return value;
		    }
		case Other:
		    this->next ();
		    return 0;
		default:
		    return 0;
	    }
	}

	int32_t defined () {
	    this->m_lexer.rawIdentifier = true;
	    this->next ();

	    bool parenthesis = false;

	    if (this->token () == OpenParen) {
		this->next ();
		parenthesis = true;
	    }

	    int32_t value = 0;

	    if (this->token () == Identifier) {
		value = this->m_macros.contains (this->m_lexer.identifier) ? 1 : 0;
		this->m_lexer.rawIdentifier = false;
		this->next ();
	    } else {
		this->m_lexer.rawIdentifier = false;
	    }

	    if (parenthesis && this->token () == CloseParen) {
		this->next ();
	    }

	    return value;
	}

	int32_t multiplicative () {
	    int32_t value = this->unary ();

	    for (;;) {
		const Token op = this->token ();

		if (op != Multiply && op != Divide && op != Modulo) {
		    return value;
		}

		this->next ();

		const int32_t right = this->unary ();

		if (op == Multiply) {
		    value = wrap (bits (value) * bits (right));
		} else if (right == 0) {
		    value = 0;
		} else if (right == -1) {
		    // INT_MIN / -1 traps on x86, the original would die there; 0 for the remainder
		    value = op == Divide ? wrap (0u - bits (value)) : 0;
		} else {
		    value = op == Divide ? value / right : value % right;
		}
	    }
	}

	int32_t additive () {
	    int32_t value = this->multiplicative ();

	    while (this->token () == Plus || this->token () == Minus) {
		const bool plus = this->token () == Plus;

		this->next ();

		const int32_t right = this->multiplicative ();

		value = wrap (plus ? bits (value) + bits (right) : bits (value) - bits (right));
	    }

	    return value;
	}

	int32_t shift () {
	    int32_t value = this->additive ();

	    while (this->token () == ShiftLeft || this->token () == ShiftRight) {
		const bool left = this->token () == ShiftLeft;

		this->next ();

		const uint32_t count = bits (this->additive ());

		if (count > 31) {
		    value = 0;
		} else if (left) {
		    value = wrap (bits (value) << count);
		} else {
		    value = value >> count;
		}
	    }

	    return value;
	}

	int32_t relational () {
	    int32_t value = this->shift ();

	    while (this->token () >= Less && this->token () <= GreaterEqual) {
		const Token op = this->token ();

		this->next ();

		const int32_t right = this->shift ();

		switch (op) {
		    case Less:
			value = value < right;
			break;
		    case LessEqual:
			value = value <= right;
			break;
		    case Greater:
			value = value > right;
			break;
		    default:
			value = value >= right;
			break;
		}
	    }

	    return value;
	}

	int32_t equality () {
	    int32_t value = this->relational ();

	    while (this->token () == Equal || this->token () == NotEqual) {
		const bool equal = this->token () == Equal;

		this->next ();

		const int32_t right = this->relational ();

		value = equal ? value == right : value != right;
	    }

	    return value;
	}

	int32_t bitAnd () {
	    int32_t value = this->equality ();

	    while (this->token () == BitAnd) {
		this->next ();
		value &= this->equality ();
	    }

	    return value;
	}

	int32_t bitXor () {
	    int32_t value = this->bitAnd ();

	    while (this->token () == BitXor) {
		this->next ();
		value ^= this->bitAnd ();
	    }

	    return value;
	}

	int32_t bitOr () {
	    int32_t value = this->bitXor ();

	    while (this->token () == BitOr) {
		this->next ();
		value |= this->bitXor ();
	    }

	    return value;
	}

	int32_t logicalAnd () {
	    int32_t value = this->bitOr ();

	    while (this->token () == LogicalAnd) {
		this->next ();

		const int32_t right = this->bitOr ();

		value = value != 0 && right != 0;
	    }

	    return value;
	}

	int32_t logicalOr () {
	    int32_t value = this->logicalAnd ();

	    while (this->token () == LogicalOr) {
		this->next ();

		const int32_t right = this->logicalAnd ();

		value = value != 0 || right != 0;
	    }

	    return value;
	}
    };

    // NOLINTEND (misc-no-recursion)

    struct Branch {
	bool active;
	bool taken;
    };

    bool allActive (const std::vector<Branch>& branches, const size_t count) {
	for (size_t i = 0; i < count; i++) {
	    if (!branches[i].active) {
		return false;
	    }
	}

	return true;
    }

    std::string_view trimEnd (const std::string_view text) {
	size_t end = text.size ();

	while (end > 0
	       && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' || text[end - 1] == '\n')) {
	    end--;
	}

	return text.substr (0, end);
    }

    struct Directive {
	std::string_view name;
	std::string_view rest;
    };

    bool parseDirective (const std::string_view line, Directive& directive) {
	size_t at = 1;

	while (at < line.size () && isSpace (line[at])) {
	    at++;
	}

	const size_t nameStart = at;

	while (at < line.size () && line[at] >= 'a' && line[at] <= 'z') {
	    at++;
	}

	if (at == nameStart) {
	    return false;
	}

	if (at < line.size () && (isAlpha (line[at]) || isDigit (line[at]) || line[at] == '_')) {
	    return false;
	}

	directive.name = line.substr (nameStart, at - nameStart);

	while (at < line.size () && isSpace (line[at])) {
	    at++;
	}

	std::string_view rest = line.substr (at);

	if (const size_t comment = rest.find ("//"); comment != std::string_view::npos) {
	    rest = rest.substr (0, comment);
	}

	directive.rest = trimEnd (rest);

	return true;
    }

    void define (MacroTable& macros, const std::string_view rest) {
	const size_t nameEnd = rest.find_first_of (" \t");

	if (nameEnd == std::string_view::npos) {
	    macros[std::string (rest)].assign (1, '1');

	    return;
	}

	const size_t valueStart = rest.find_first_not_of (" \t", nameEnd);

	macros[std::string (rest.substr (0, nameEnd))]
	    = valueStart == std::string_view::npos ? "1" : std::string (rest.substr (valueStart));
    }
}

int evaluateCondition (const std::string_view expression, const MacroTable& macros) {
    return Parser (expression, macros).parse () != 0;
}

namespace {
    class DirectiveResolver {
    public:
	DirectiveResolver (std::string source, MacroTable& macros) : out (std::move (source)), macros (macros) { }

	std::string run () {
	    size_t lineStart = 0;

	    while (lineStart < out.size ()) {
		size_t lineEnd = lineStart;

		while (lineEnd < out.size () && out[lineEnd] != '\r' && out[lineEnd] != '\n') {
		    lineEnd++;
		}

		blankComments (lineStart, lineEnd);
		resolveLine (lineStart, lineEnd);
		lineStart = lineEnd;

		while (lineStart < out.size () && (out[lineStart] == '\r' || out[lineStart] == '\n')) {
		    lineStart++;
		}
	    }

	    return std::move (out);
	}

    private:
	std::string out;
	MacroTable& macros;
	std::vector<Branch> branches;
	bool active = true;
	bool inBlockComment = false;

	void blankComments (size_t lineStart, size_t lineEnd) {
	    for (size_t j = lineStart; j < lineEnd;) {
		if (inBlockComment) {
		    if (out[j] == '*' && j + 1 < lineEnd && out[j + 1] == '/') {
			out[j] = out[j + 1] = ' ';
			inBlockComment = false;
			j += 2;
		    } else {
			out[j++] = ' ';
		    }
		} else if (out[j] == '/' && j + 1 < lineEnd && out[j + 1] == '/') {
		    break;
		} else if (out[j] == '/' && j + 1 < lineEnd && out[j + 1] == '*') {
		    out[j] = out[j + 1] = ' ';
		    inBlockComment = true;
		    j += 2;
		} else {
		    j++;
		}
	    }
	}

	void resolveLine (size_t lineStart, size_t lineEnd) {
	    size_t codeStart = lineStart;

	    while (codeStart < lineEnd && (out[codeStart] == ' ' || out[codeStart] == '\t')) {
		codeStart++;
	    }

	    bool blank = !active;
	    Directive directive;

	    if (codeStart < lineEnd && out[codeStart] == '#'
		&& parseDirective (std::string_view (out).substr (codeStart, lineEnd - codeStart), directive)) {
		blank = carryOut (directive.name, std::string (directive.rest)) || blank;
	    }

	    if (blank) {
		for (size_t j = codeStart; j < lineEnd; j++) {
		    out[j] = ' ';
		}
	    }
	}

	bool carryOut (std::string_view name, const std::string& rest) {
	    if (name == "define") {
		if (active) {
		    define (macros, rest);
		}

		return false;
	    }

	    if (name == "undef") {
		if (active) {
		    macros.erase (rest);
		}

		return false;
	    }

	    if (name == "ifdef" || name == "ifndef" || name == "if") {
		openBranch (name, rest);
	    } else if (name == "elif") {
		continueBranch (rest);
	    } else if (name == "else") {
		elseBranch ();
	    } else if (name == "endif") {
		closeBranch ();
	    } else {
		return false;
	    }

	    return true;
	}

	void openBranch (std::string_view name, const std::string& rest) {
	    bool taken = false;

	    if (active) {
		taken = name == "if" ? evaluateCondition (rest, macros) != 0
				     : macros.contains (rest) == (name == "ifdef");
	    }

	    branches.push_back ({ taken, taken });
	    active = active && taken;
	}

	void continueBranch (const std::string& rest) {
	    if (branches.empty ()) {
		return;
	    }

	    Branch& top = branches.back ();

	    if (allActive (branches, branches.size () - 1) && !top.taken && evaluateCondition (rest, macros) != 0) {
		top = { true, true };
	    } else {
		top.active = false;
	    }

	    active = allActive (branches, branches.size ());
	}

	void elseBranch () {
	    if (branches.empty ()) {
		return;
	    }

	    Branch& top = branches.back ();

	    top.active = allActive (branches, branches.size () - 1) && !top.taken;
	    active = allActive (branches, branches.size ());
	}

	void closeBranch () {
	    if (!branches.empty ()) {
		branches.pop_back ();
	    }

	    active = allActive (branches, branches.size ());
	}
    };
}

std::string resolveDirectives (std::string source, MacroTable& macros) {
    return DirectiveResolver (std::move (source), macros).run ();
}
}
