#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstdio>
#include <filesystem>
#include <string>

#include "WallpaperEngine/Render/Objects/TextLayout.h"

using WallpaperEngine::Render::Objects::TextAlign;
using WallpaperEngine::Render::Objects::TextLayout;
using WallpaperEngine::Render::Objects::TextLayoutParams;
using WallpaperEngine::Render::Objects::TextLayoutResult;

namespace {
std::string systemFont () {
    FILE* pipe = popen ("fc-match -f '%{file}' 'DejaVu Sans' 2>/dev/null", "r");

    if (pipe == nullptr) {
	return {};
    }

    std::string path;
    char buffer[512];

    while (fgets (buffer, sizeof (buffer), pipe) != nullptr) {
	path += buffer;
    }

    pclose (pipe);
    return std::filesystem::exists (path) ? path : std::string ();
}

float width (const TextLayoutResult& result) { return result.maxX - result.minX; }
}

TEST_CASE ("Text layout follows wallpaper64.exe's line rules") {
    const std::string font = systemFont ();

    if (font.empty ()) {
	SKIP ("no system font to lay text out with");
    }

    TextLayout layout;
    REQUIRE (layout.setPrimaryFont ({}, font));

    TextLayoutParams params { .size = 12.0f, .align = TextAlign::Left };

    SECTION ("one line keeps the font's ascender as the top") {
	const auto result = layout.layout ("Plain", params);

	REQUIRE (result.valid);
	CHECK (result.lines == 1);
	CHECK (result.top >= result.ascender);
	CHECK (result.bottom <= result.ascender - result.pitch);
	CHECK (result.quads.size () == 5);
    }

    SECTION ("spacing widens every advance and the line pitch") {
	const auto plain = layout.layout ("Aa\nAa", params);
	params.spacing = { 10.0f, 20.0f };
	const auto spaced = layout.layout ("Aa\nAa", params);

	REQUIRE (plain.valid);
	REQUIRE (spaced.valid);
	CHECK_THAT (spaced.pitch, Catch::Matchers::WithinULP (plain.pitch + 20.0f, 0));
	CHECK_THAT (width (spaced), Catch::Matchers::WithinULP (width (plain) + 10.0f, 0));
    }

    // live WE 2.9.74, tools/wecompare/probes/clock_calls.py spaces
    SECTION ("spaces and tabs at the start of a line go, no-break spaces stay") {
	const auto plain = layout.layout ("Aa\nAa", params);
	const auto padded = layout.layout ("  Aa\n \tAa", params);
	const auto kept = layout.layout ("\u00a0Aa\nAa", params);

	REQUIRE (plain.valid);
	REQUIRE (padded.valid);
	REQUIRE (kept.valid);
	CHECK_THAT (width (padded), Catch::Matchers::WithinULP (width (plain), 0));
	CHECK (width (kept) > width (plain));
    }

    SECTION ("limitwidth breaks at the last space and blockalign fills maxwidth") {
	params.maxWidth = 300.0f;
	const auto wrapped = layout.layout ("the quick brown fox jumps over the lazy dog", params);

	REQUIRE (wrapped.valid);
	CHECK (wrapped.lines > 1);
	CHECK (width (wrapped) <= 300.0f);

	params.blockAlign = true;
	const auto justified = layout.layout ("the quick brown fox jumps over the lazy dog", params);

	REQUIRE (justified.valid);
	CHECK (justified.lines == wrapped.lines);
	CHECK (width (justified) >= 300.0f);
	CHECK (width (justified) <= 302.0f);
    }

    SECTION ("limitrows cuts the text and fits an ellipsis into maxwidth") {
	params.maxWidth = 300.0f;
	params.maxRows = 1;
	params.ellipsis = true;
	const auto result = layout.layout ("the quick brown fox jumps over the lazy dog", params);

	REQUIRE (result.valid);
	CHECK (result.lines == 1);
	CHECK (result.maxX <= 300.0f);
    }

    SECTION ("an ellipsis ends the line at every width, letter spacing included") {
	params.maxRows = 1;
	params.ellipsis = true;
	params.spacing = { 12.0f, 0.0f };

	for (int step = 40; step < 700; step += 7) {
	    const auto limit = static_cast<float> (step);

	    params.maxWidth = limit;
	    const auto result = layout.layout ("the quick brown fox", params);

	    REQUIRE (result.valid);
	    CHECK (result.lines == 1);
	    CHECK ((result.maxX <= limit || result.quads.size () == 1));
	}
    }

    SECTION ("right to left text wraps from its start and loses nothing") {
	// three words of four, three and five Hebrew letters
	const std::string text = "\u05e9\u05dc\u05d5\u05dd \u05d9\u05d5\u05dd \u05d7\u05d3\u05e9\u05d5\u05ea";
	const auto whole = layout.layout (text, params);

	if (!whole.valid || whole.quads.size () < 12) {
	    SKIP ("no font with Hebrew letters");
	}

	for (int step = 20; static_cast<float> (step) < width (whole) + 40.0f; step += 5) {
	    const auto limit = static_cast<float> (step);

	    params.maxWidth = limit;
	    const auto result = layout.layout (text, params);

	    REQUIRE (result.valid);
	    // the space a line is broken at goes
	    CHECK (result.quads.size () + static_cast<size_t> (result.lines) >= whole.quads.size () + 1);
	}

	params.maxWidth = 0.0f;
	const float word = width (layout.layout ("\u05e9\u05dc\u05d5\u05dd", params));
	params.maxWidth = word + 1.0f;
	const auto first = layout.layout (text, params);

	REQUIRE (first.lines >= 3);
	CHECK (first.quads.size () >= 12);
    }

    SECTION ("a row limit also drops whole lines") {
	params.maxRows = 2;
	const auto result = layout.layout ("one\ntwo\nthree", params);

	REQUIRE (result.valid);
	CHECK (result.lines == 2);
    }

    SECTION ("MSDF glyph quads carry 12 atlas pixels of range around the glyph") {
	const auto plain = layout.layout ("A", params);
	params.msdf = true;
	const auto msdf = layout.layout ("A", params);

	REQUIRE (plain.valid);
	REQUIRE (msdf.valid);
	REQUIRE (msdf.quads.size () == 1);
	CHECK (layout.getAtlasChannels () == 4);
	CHECK (msdf.quads[0].rect.x < plain.quads[0].rect.x);
	CHECK (msdf.quads[0].rect.w > plain.quads[0].rect.w);
	CHECK_THAT (msdf.maxX, Catch::Matchers::WithinULP (plain.maxX, 0));
    }
}
