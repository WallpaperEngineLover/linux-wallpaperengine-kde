#include "PuppetAppearances.h"

#include "ImageOps.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>

#include "AssetJson.h"
#include "PuppetCompiler.h"

namespace WallpaperEngine::Editor::PuppetAppearances {
using nlohmann::json;

namespace {
    constexpr uint8_t OPAQUE = 8;
    constexpr size_t MOST_ANCHORS = 8;
    constexpr int ANCHOR_REACH = 2;

    [[noreturn]] void refuse (const std::string& what) { throw std::runtime_error ("puppet compiler: " + what); }

    const json& member (const json& object, const char* key) {
	static const json none;
	const auto found = object.is_object () ? object.find (key) : object.end ();

	return object.is_object () && found != object.end () ? *found : none;
    }

    uint64_t idOf (const json& value) { return wholeNumber (value).value_or (0); }

    // a whole number of 32 bits, 3.0 is one too
    std::optional<int> wholeOf (const json& value) {
	if (!value.is_number ()) {
	    return std::nullopt;
	}

	const auto number = value.get<double> ();

	if (number < -2147483648.0 || number > 2147483647.0 || number != std::trunc (number)) {
	    return std::nullopt;
	}

	return static_cast<int> (number);
    }

    bool named (const json& value) {
	return value.is_string () && value.get<std::string> ().find_first_not_of (" \t\r\n") != std::string::npos;
    }

    std::optional<std::array<float, 2>> pointOf (const json& value) {
	if (!value.is_string ()) {
	    return std::nullopt;
	}

	std::istringstream in (value.get<std::string> ());
	std::array<float, 2> point { 0.0f, 0.0f };

	in.imbue (std::locale::classic ());
	in >> point[0] >> point[1];

	return std::isfinite (point[0]) && std::isfinite (point[1]) ? std::optional (point) : std::nullopt;
    }

    std::vector<uint64_t> islandsOf (const json& list, const char* complaint) {
	std::vector<uint64_t> ids;

	if (list.is_null ()) {
	    return ids;
	}

	if (!list.is_array ()) {
	    refuse (complaint);
	}

	for (const auto& entry : list) {
	    ids.push_back (idOf (entry));

	    if (ids.back () == 0) {
		refuse (complaint);
	    }
	}

	return ids;
    }

    Option readOption (const json& entry, const Sheet& sheet, std::set<uint32_t>& taken) {
	Option option;
	const auto offset = pointOf (member (entry, "offset"));

	option.id = idOf (member (entry, "id"));

	if (option.id == 0 || !offset) {
	    refuse ("Invalid puppet appearance identities or alignment.");
	}

	if (!named (member (entry, "name"))) {
	    refuse ("An appearance needs a name.");
	}

	option.name = entry["name"].get<std::string> ();
	option.x = (*offset)[0];
	option.y = (*offset)[1];

	const json& shapes = member (entry, "shapes");

	if (!shapes.is_array () || shapes.empty ()) {
	    refuse ("Select at least one source shape for each appearance.");
	}

	for (const auto& shape : shapes) {
	    const uint32_t label = find (shape, sheet);

	    if (label == 0) {
		refuse ("An appearance source shape changed or is ambiguous. Reselect its current artwork.");
	    }

	    if (!taken.insert (label).second) {
		refuse ("A source shape is assigned more than once. Resolve the overlapping assignments.");
	    }

	    const Shape& box = sheet.shapes[label - 1];

	    if (static_cast<float> (box.x) - option.x < 0.0f || static_cast<float> (box.y) - option.y < 0.0f
		|| static_cast<float> (box.x + box.width - 1) - option.x > static_cast<float> (sheet.width) - 1.0f
		|| static_cast<float> (box.y + box.height - 1) - option.y > static_cast<float> (sheet.height) - 1.0f) {
		refuse ("An aligned appearance extends outside the puppet geometry canvas.");
	    }

	    option.labels.push_back (label);
	}

	return option;
    }

    // a pixel's alpha at a place between pixels reaches all it touches
    void drawShape (
	std::vector<uint8_t>& plane, const PuppetPicture& picture, const Sheet& sheet, uint32_t label, float moveX,
	float moveY
    ) {
	const Shape& shape = sheet.shapes[label - 1];
	const auto width = static_cast<size_t> (sheet.width);

	for (int y = shape.y; y < shape.y + shape.height; y++) {
	    for (int x = shape.x; x < shape.x + shape.width; x++) {
		const size_t from = static_cast<size_t> (y) * width + static_cast<size_t> (x);

		if (sheet.labels[from] != label) {
		    continue;
		}

		const float toX = static_cast<float> (x) - moveX;
		const float toY = static_cast<float> (y) - moveY;

		for (int row = static_cast<int> (std::floor (toY)); row <= static_cast<int> (std::ceil (toY)); row++) {
		    for (int column = static_cast<int> (std::floor (toX)); column <= static_cast<int> (std::ceil (toX));
			 column++) {
			uint8_t& alpha = plane[static_cast<size_t> (row) * width + static_cast<size_t> (column)];

			alpha = std::max (alpha, picture.alpha[from]);
		    }
		}
	    }
	}
    }
}

bool Groups::hasMeshGroup () const {
    return std::ranges::any_of (list, [] (const Group& group) { return group.mesh; });
}

std::array<float, 2> Groups::moveOf (const Owner& owner) const {
    if (owner.group < 0 || owner.option < 0) {
	return { 0.0f, 0.0f };
    }

    const Option& option = list[static_cast<size_t> (owner.group)].options[static_cast<size_t> (owner.option)];

    return { -option.x, option.y };
}

Sheet shapesOf (const PuppetPicture& picture) {
    Sheet sheet { picture.width, picture.height, {}, {} };

    if (picture.alpha == nullptr || picture.width <= 0 || picture.height <= 0) {
	return { 0, 0, {}, {} };
    }

    const int width = picture.width;
    const int height = picture.height;
    const size_t count = static_cast<size_t> (width) * static_cast<size_t> (height);
    ImageOps::Gray solid (width, height);
    ImageOps::Plane<int32_t> labels;

    for (size_t i = 0; i < count; i++) {
	solid.at[i] = picture.alpha[i] > OPAQUE;
    }

    const auto labelled = static_cast<size_t> (ImageOps::components (solid, labels));
    std::vector<size_t> sizes (labelled), seen (labelled);
    std::vector<std::array<int, 2>> ends (labelled);

    sheet.labels.assign (labels.at.begin (), labels.at.end ());
    sheet.shapes.assign (std::max<size_t> (labelled, 1) - 1, { width, height, 0, 0, {} });

    const auto eachPixel = [&sheet, width] (const auto& visit) {
	for (size_t i = 0; i < sheet.labels.size (); i++) {
	    if (const size_t label = sheet.labels[i]; label != 0) {
		visit (
		    label, sheet.shapes[label - 1],
		    std::array<int, 2> { static_cast<int> (i % static_cast<size_t> (width)),
					 static_cast<int> (i / static_cast<size_t> (width)) }
		);
	    }
	}
    };

    eachPixel ([&] (size_t label, Shape& shape, const std::array<int, 2>& at) {
	shape.x = std::min (shape.x, at[0]);
	shape.y = std::min (shape.y, at[1]);
	ends[label] = { std::max (ends[label][0], at[0]), std::max (ends[label][1], at[1]) };
	sizes[label]++;
    });

    // the first, the middle and the last pixel of a shape
    eachPixel ([&] (size_t label, Shape& shape, const std::array<int, 2>& at) {
	const size_t place = seen[label]++;
	const bool wanted = place == 0 || place == sizes[label] / 2 || place == sizes[label] - 1;

	if (wanted) {
	    shape.anchors.push_back (at);
	}
    });

    for (size_t label = 1; label < labelled; label++) {
	Shape& shape = sheet.shapes[label - 1];

	shape.width = ends[label][0] - shape.x + 1;
	shape.height = ends[label][1] - shape.y + 1;
    }

    return sheet;
}

json describe (const Shape& shape) {
    json anchors = json::array ();

    for (const auto& [x, y] : shape.anchors) {
	anchors.push_back ({ x, y });
    }

    return { { "anchors", anchors },
	     { "bounds",
	       { { "x", shape.x }, { "y", shape.y }, { "width", shape.width }, { "height", shape.height } } } };
}

uint32_t find (const json& shape, const Sheet& sheet) {
    const json& anchors = member (shape, "anchors");
    const json& bounds = member (shape, "bounds");

    if (!anchors.is_array () || anchors.empty () || anchors.size () > MOST_ANCHORS) {
	return 0;
    }

    std::array<int, 4> box {};
    size_t next = 0;

    for (const char* key : { "x", "y", "width", "height" }) {
	const auto side = wholeOf (member (bounds, key));

	if (!side || *side < (next < 2 ? 0 : 1)) {
	    return 0;
	}

	box[next++] = *side;
    }

    if (box[0] > std::numeric_limits<int>::max () - box[2] || box[1] > std::numeric_limits<int>::max () - box[3]) {
	return 0;
    }

    uint32_t found = 0;
    std::vector<std::array<int, 2>> points;
    const auto see = [&found] (uint32_t label) {
	if (label != 0 && found != 0 && found != label) {
	    return false;
	}

	found = label != 0 ? label : found;

	return true;
    };
    const auto labelAt = [&sheet] (int x, int y) {
	return sheet.labels[static_cast<size_t> (y) * static_cast<size_t> (sheet.width) + static_cast<size_t> (x)];
    };

    for (const auto& anchor : anchors) {
	const auto column = anchor.is_array () && anchor.size () == 2 ? wholeOf (anchor[0]) : std::nullopt;
	const auto row = column ? wholeOf (anchor[1]) : std::nullopt;

	if (!row || *column < 0 || *row < 0) {
	    return 0;
	}

	const int x = *column;
	const int y = *row;

	points.push_back ({ x, y });

	if (x < sheet.width && y < sheet.height && !see (labelAt (x, y))) {
	    return 0;
	}
    }

    if (found != 0) {
	return found;
    }

    for (const auto& [x, y] : points) {
	if (x - ANCHOR_REACH >= sheet.width || y - ANCHOR_REACH >= sheet.height) {
	    continue;
	}

	for (int row = std::max (0, y - ANCHOR_REACH); row <= std::min (sheet.height - 1, y + ANCHOR_REACH); row++) {
	    for (int column = std::max (0, x - ANCHOR_REACH); column <= std::min (sheet.width - 1, x + ANCHOR_REACH);
		 column++) {
		const uint32_t label = labelAt (column, row);

		if (label == 0) {
		    continue;
		}

		const Shape& other = sheet.shapes[label - 1];

		if (other.x < box[0] + box[2] && box[0] < other.x + other.width && other.y < box[1] + box[3]
		    && box[1] < other.y + other.height && !see (label)) {
		    return 0;
		}
	    }
	}
    }

    return found;
}

Groups read (const json& groups, const Sheet& sheet) {
    Groups result;

    if (groups.is_null ()) {
	return result;
    }

    if (!groups.is_array ()) {
	refuse ("Invalid puppet appearance groups.");
    }

    if (sheet.width <= 0 || sheet.height <= 0) {
	refuse ("The puppet source sheet could not be loaded.");
    }

    std::set<uint64_t> ids;
    std::set<uint32_t> taken;
    const auto own = [&result] (uint64_t island, Owner owner) {
	if (!result.owners.emplace (island, owner).second) {
	    refuse ("A geometry island is assigned more than once.");
	}
    };

    for (const auto& entry : groups) {
	Group group;
	const uint64_t choice = idOf (member (entry, "default"));
	const uint64_t reference = idOf (member (entry, "reference"));
	const json& type = member (entry, "type");
	const json& appearances = member (entry, "appearances");
	const int place = static_cast<int> (result.list.size ());

	group.id = idOf (member (entry, "id"));

	if (group.id == 0 || choice == 0 || reference == 0 || !ids.insert (group.id).second) {
	    refuse ("Invalid puppet appearance group identities.");
	}

	if (!named (member (entry, "name"))) {
	    refuse ("An appearance part needs a name.");
	}

	if (type != "uv" && type != "mesh") {
	    refuse ("Invalid puppet appearance geometry mode.");
	}

	if (!appearances.is_array () || appearances.empty () || appearances.size () > 0xFFFF) {
	    refuse ("A puppet appearance group needs at least one appearance.");
	}

	group.name = entry["name"].get<std::string> ();
	group.mesh = type == "mesh";

	bool referenceFound = false;
	bool choiceFound = false;

	for (const auto& appearance : appearances) {
	    Option option = readOption (appearance, sheet, taken);
	    const auto at = static_cast<uint16_t> (group.options.size ()); //-V1029

	    if (!ids.insert (option.id).second) {
		refuse ("Invalid puppet appearance identities or alignment.");
	    }

	    if (option.id == reference) {
		if (option.x != 0.0f || option.y != 0.0f) {
		    refuse ("The reference appearance must retain zero alignment offset.");
		}

		referenceFound = true;
		group.reference = at;
	    }

	    if (option.id == choice) {
		choiceFound = true;
		group.choice = at;
	    }

	    if (group.mesh) {
		for (const uint64_t island :
		     islandsOf (member (appearance, "vertexislands"), "Invalid puppet appearance geometry identity.")) {
		    own (island, { place, at });
		}
	    }

	    group.options.push_back (std::move (option));
	}

	if (!referenceFound || !choiceFound) {
	    refuse ("The reference or default appearance no longer exists.");
	}

	if (!group.mesh) {
	    for (const uint64_t island :
		 islandsOf (member (entry, "vertexislands"), "Invalid puppet appearance geometry assignments.")) {
		own (island, { place, -1 });
	    }

	    for (const uint64_t island :
		 islandsOf (member (entry, "sourceislands"), "Invalid source-only geometry assignments.")) {
		if (!result.sourceOnly.insert (island).second) {
		    refuse ("A source-only geometry island is assigned more than once.");
		}
	    }
	}

	result.list.push_back (std::move (group));
    }

    for (const uint64_t island : result.sourceOnly) {
	if (result.owners.contains (island)) {
	    refuse ("Shared geometry cannot also be source-only geometry.");
	}
    }

    return result;
}

std::vector<Triangle>
automaticMesh (const PuppetPicture& picture, const AutoMeshOptions& options, const Groups& groups, const Sheet& sheet) {
    const size_t size = static_cast<size_t> (picture.width) * static_cast<size_t> (picture.height);
    std::vector<uint8_t> plane (picture.alpha, picture.alpha + size);
    std::vector<Triangle> mesh;
    const auto cover = [&] (Owner owner) {
	for (const auto& triangle : autoMeshTriangles (plane.data (), picture.width, picture.height, options)) {
	    mesh.push_back ({ triangle, owner });
	}
    };

    if (!groups.list.empty ()) {
	std::vector<bool> used (sheet.shapes.size () + 1, false);

	for (const Group& group : groups.list) {
	    for (const Option& option : group.options) {
		for (const uint32_t label : option.labels) {
		    used[label] = true;
		}
	    }
	}

	for (size_t pixel = 0; pixel < size; pixel++) {
	    if (used[sheet.labels[pixel]]) {
		plane[pixel] = 0;
	    }
	}
    }

    cover ({});

    for (size_t place = 0; place < groups.list.size (); place++) {
	const Group& group = groups.list[place];

	std::fill (plane.begin (), plane.end (), uint8_t { 0 });

	for (size_t at = 0; at < group.options.size (); at++) {
	    const Option& option = group.options[at];

	    for (const uint32_t label : option.labels) {
		drawShape (plane, picture, sheet, label, group.mesh ? 0.0f : option.x, group.mesh ? 0.0f : option.y);
	    }

	    if (group.mesh) {
		cover ({ static_cast<int> (place), static_cast<int> (at) });
		std::fill (plane.begin (), plane.end (), uint8_t { 0 });
	    }
	}

	if (!group.mesh) {
	    cover ({ static_cast<int> (place), -1 });
	}
    }

    return mesh;
}

std::vector<Selection> readSelections (const json& list, const Groups& groups, uint32_t samples) {
    static const char* const COMPLAINT = "Invalid puppet appearance selection track or missing appearance identity.";
    std::vector<Selection> selections;

    if (list.is_null ()) {
	return selections;
    }

    if (!list.is_array ()) {
	refuse (COMPLAINT);
    }

    std::set<uint64_t> seen;

    for (const auto& entry : list) {
	const uint64_t id = idOf (member (entry, "id"));
	const auto group = std::ranges::find (groups.list, id, &Group::id);
	const json& keys = member (entry, "animation");

	if (id == 0 || !seen.insert (id).second || !keys.is_array () || group == groups.list.end ()) {
	    refuse (COMPLAINT);
	}

	std::map<uint32_t, uint16_t> options;

	for (const auto& key : keys) {
	    const auto frame = wholeNumber (member (key, "frame"));
	    const auto option = std::ranges::find (group->options, idOf (member (key, "value")), &Option::id);

	    if (!frame || *frame > UINT32_MAX || option == group->options.end ()) {
		refuse ("An appearance key has an invalid frame or refers to a missing appearance.");
	    }

	    options[static_cast<uint32_t> (*frame)] = static_cast<uint16_t> (option - group->options.begin ());
	}

	if (options.empty ()) {
	    continue;
	}

	Selection selection;
	auto next = options.begin ();
	uint16_t now = group->choice;

	selection.group = static_cast<uint32_t> (group - groups.list.begin ());

	for (uint32_t sample = 0; sample < samples; sample++) {
	    for (; next != options.end () && next->first <= sample; ++next) {
		now = next->second;
	    }

	    selection.options.push_back (now);
	}

	selections.push_back (std::move (selection));
    }

    return selections;
}
}
