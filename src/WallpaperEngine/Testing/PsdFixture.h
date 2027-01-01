#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace WallpaperEngine::Testing {
class PsdFixture {
public:
    struct Options {
	std::string blend = "norm";
	uint8_t opacity = 255;
	bool visible = true;
	// 0 raw, 1 run lengths
	int compression = 1;
	std::string extraKey;
    };

    PsdFixture (int width, int height) : m_width (width), m_height (height) { }

    // what is added later lies above, also inside a group
    void begin () { record ({}, "</Layer group>", 0, 3, {}, {}); }

    void end (const std::string& name, uint32_t id) { end (name, id, Options {}); }
    void end (const std::string& name, uint32_t id, const Options& options) { record ({}, name, id, 1, {}, options); }

    void paint (const std::string& name, uint32_t id, std::array<int, 4> box, std::array<uint8_t, 4> colour) {
	paint (name, id, box, colour, Options {});
    }
    void paint (
	const std::string& name, uint32_t id, std::array<int, 4> box, std::array<uint8_t, 4> colour,
	const Options& options
    ) {
	record (box, name, id, 0, colour, options);
    }

    [[nodiscard]] std::vector<uint8_t> bytes () const {
	std::vector<uint8_t> info, section, file;

	number (info, 2, static_cast<uint32_t> (m_count));
	append (info, m_records);
	append (info, m_pixels);

	if (info.size () % 2 != 0) {
	    info.push_back (0);
	}

	number (section, 4, static_cast<uint32_t> (info.size ()));
	append (section, info);
	number (section, 4, 0);
	text (file, "8BPS");
	number (file, 2, 1);
	file.resize (file.size () + 6);
	number (file, 2, 4);
	number (file, 4, static_cast<uint32_t> (m_height));
	number (file, 4, static_cast<uint32_t> (m_width));
	number (file, 2, 8);
	number (file, 2, 3);
	number (file, 4, 0);
	number (file, 4, 0);
	number (file, 4, static_cast<uint32_t> (section.size ()));
	append (file, section);
	number (file, 2, 0);

	return file;
    }

    // a body with a head and an arm nobody marked; the head has eyes with two drawings
    static PsdFixture character (int headUp = 0, bool withArm = true) {
	PsdFixture made (200, 240);

	made.begin ();
	made.begin ();

	if (withArm) {
	    made.begin ();
	    made.paint ("paint", 11, { 30, 100, 64, 130 }, { 60, 90, 180, 255 });
	    made.end ("Arm", 10);
	}

	made.paint ("shirt", 3, { 60, 90, 140, 200 }, { 70, 110, 210, 255 });
	made.paint ("Joint root", 4, { 95, 190, 105, 200 }, { 255, 0, 0, 255 });
	made.begin ();
	made.paint ("face", 21, { 70, 30 - headUp, 130, 95 - headUp }, { 235, 195, 165, 255 });
	made.begin ();
	made.begin ();
	made.paint ("closed", 32, { 85, 56 - headUp, 115, 64 - headUp }, { 40, 30, 30, 255 });
	made.paint ("open", 33, { 85, 52 - headUp, 115, 68 - headUp }, { 90, 160, 90, 255 });
	made.end ("Appearances", 31);
	made.end ("Eyes", 30);
	made.end ("Head", 20);
	made.end ("Body", 2);
	made.end ("Rig", 1);

	return made;
    }

private:
    static void number (std::vector<uint8_t>& to, int size, uint32_t value) {
	for (int i = size - 1; i >= 0; i--) {
	    to.push_back (static_cast<uint8_t> (value >> (8 * i)));
	}
    }

    static void text (std::vector<uint8_t>& to, const std::string& value) {
	to.insert (to.end (), value.begin (), value.end ());
    }

    static void append (std::vector<uint8_t>& to, const std::vector<uint8_t>& from) {
	to.insert (to.end (), from.begin (), from.end ());
    }

    static std::vector<uint8_t> plane (int width, int height, uint8_t value, int compression) {
	std::vector<uint8_t> made;

	number (made, 2, static_cast<uint32_t> (compression));

	if (compression == 0) {
	    made.resize (made.size () + static_cast<size_t> (width) * static_cast<size_t> (height), value);

	    return made;
	}

	std::vector<uint8_t> row;

	for (int left = width; left > 0; left -= 128) {
	    const int run = std::min (left, 128);

	    row.push_back (static_cast<uint8_t> (1 - run));
	    row.push_back (value);
	}

	for (int y = 0; y < height; y++) {
	    number (made, 2, static_cast<uint32_t> (row.size ()));
	}

	for (int y = 0; y < height; y++) {
	    append (made, row);
	}

	return made;
    }

    void record (
	std::array<int, 4> box, const std::string& name, uint32_t id, uint32_t divider, std::array<uint8_t, 4> colour,
	const Options& options
    ) {
	const int width = box[2] - box[0], height = box[3] - box[1];
	std::vector<uint8_t> extra;

	for (const int side : { box[1], box[0], box[3], box[2] }) {
	    number (m_records, 4, static_cast<uint32_t> (side));
	}

	number (m_records, 2, 4);

	for (const int channel : { -1, 0, 1, 2 }) {
	    std::vector<uint8_t> pixels
		= plane (width, height, colour[static_cast<size_t> ((channel + 4) % 4)], options.compression);

	    number (m_records, 2, static_cast<uint32_t> (channel));
	    number (m_records, 4, static_cast<uint32_t> (pixels.size ()));
	    append (m_pixels, pixels);
	}

	text (m_records, "8BIM" + options.blend);
	m_records.push_back (options.opacity);
	m_records.push_back (0);
	m_records.push_back (options.visible ? 0 : 2);
	m_records.push_back (0);
	number (extra, 4, 0);
	number (extra, 4, 0);
	extra.push_back (static_cast<uint8_t> (name.size ()));
	text (extra, name);

	while (extra.size () % 4 != 0) {
	    extra.push_back (0);
	}

	if (id != 0) {
	    text (extra, "8BIMlyid");
	    number (extra, 4, 4);
	    number (extra, 4, id);
	}

	if (divider != 0) {
	    text (extra, "8BIMlsct");
	    number (extra, 4, 4);
	    number (extra, 4, divider);
	}

	if (!options.extraKey.empty ()) {
	    text (extra, "8BIM" + options.extraKey);
	    number (extra, 4, 4);
	    number (extra, 4, 0);
	}

	number (m_records, 4, static_cast<uint32_t> (extra.size ()));
	append (m_records, extra);
	m_count++;
    }

    int m_width;
    int m_height;
    int m_count = 0;
    std::vector<uint8_t> m_records;
    std::vector<uint8_t> m_pixels;
};
}
