#include "PsdPuppet.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>

#include "AppearanceEdit.h"
#include "AssetJson.h"
#include "CharacterSheet.h"
#include "PuppetCompiler.h"

namespace WallpaperEngine::Editor::PsdPuppet {
using nlohmann::json;
using Layer = PsdDocument::Layer;

namespace {
    constexpr int64_t MaxPixels = 0x4000000;
    constexpr size_t MaxArtwork = 0x20000000;
    constexpr int MaxSheet = 0x8000;
    // what a shape of the sheet is made of, see PuppetAppearances::shapesOf
    constexpr uint8_t Painted = 8;

    bool isCalled (const std::string& name, std::string_view wanted) {
	return name.size () == wanted.size () && std::ranges::equal (name, wanted, [] (char a, char b) {
		   return std::tolower (static_cast<unsigned char> (a)) == b;
	       });
    }

    bool isMarker (const Layer& layer) { return !layer.group && isCalled (layer.name.substr (0, 5), "joint"); }

    [[noreturn]] void refuse (const Layer& layer, const std::string& why) {
	throw std::runtime_error ("PSD layer '" + layer.name + "': " + why);
    }

    struct Piece {
	int x = 0;
	int y = 0;
	TextureImage image;

	[[nodiscard]] bool empty () const { return image.rgba.empty (); }
	[[nodiscard]] uint8_t alpha (int column, int row) const {
	    return image.rgba
		[(static_cast<size_t> (row) * static_cast<size_t> (image.width) + static_cast<size_t> (column)) * 4
		 + 3];
	}
    };

    Piece trimmed (Piece piece) {
	int left = piece.image.width, top = piece.image.height, right = 0, bottom = 0;

	for (int y = 0; y < piece.image.height; y++) {
	    for (int x = 0; x < piece.image.width; x++) {
		if (piece.alpha (x, y) != 0) {
		    left = std::min (left, x);
		    right = std::max (right, x + 1);
		    top = std::min (top, y);
		    bottom = y + 1;
		}
	    }
	}

	if (right <= left) {
	    return {};
	}

	Piece made { piece.x + left, piece.y + top, { right - left, bottom - top, {} } };

	for (int y = top; y < bottom; y++) {
	    const auto row
		= piece.image.rgba.begin () + (static_cast<std::ptrdiff_t> (y) * piece.image.width + left) * 4;

	    made.image.rgba.insert (made.image.rgba.end (), row, row + std::ptrdiff_t { made.image.width } * 4);
	}

	return made;
    }

    void layOver (const Layer& layer, Piece& below, Piece above) {
	if (above.empty ()) {
	    return;
	}

	if (below.empty ()) {
	    below = std::move (above);

	    return;
	}

	const int left = std::min (below.x, above.x), top = std::min (below.y, above.y);
	const int64_t width = std::max (below.x + below.image.width, above.x + above.image.width) - int64_t { left };
	const int64_t height = std::max (below.y + below.image.height, above.y + above.image.height) - int64_t { top };

	if (width > MaxPixels || height > MaxPixels / width) {
	    refuse (layer, "the composited artwork exceeds the supported puppet image size");
	}

	Piece made { left,
		     top,
		     { static_cast<int> (width), static_cast<int> (height),
		       std::vector<uint8_t> (static_cast<size_t> (width * height * 4)) } };
	const auto rowOf = [&made] (const Piece& piece, int y) {
	    return made.image.rgba.begin ()
		+ ((int64_t { piece.y } - made.y + y) * made.image.width + piece.x - made.x) * 4;
	};

	for (int y = 0; y < below.image.height; y++) {
	    std::copy_n (
		below.image.rgba.begin () + std::ptrdiff_t { y } * below.image.width * 4,
		std::ptrdiff_t { below.image.width } * 4, rowOf (below, y)
	    );
	}

	for (int y = 0; y < above.image.height; y++) {
	    auto to = rowOf (above, y);
	    auto from = above.image.rgba.begin () + std::ptrdiff_t { y } * above.image.width * 4;

	    for (int x = 0; x < above.image.width; x++, to += 4, from += 4) {
		const uint32_t alpha = from[3];

		if (alpha == 0) {
		    continue;
		}

		const uint32_t rest = (255 - alpha) * to[3], whole = 255 * alpha + rest;

		for (int c = 0; c < 3; c++) {
		    to[c] = static_cast<uint8_t> ((whole / 2 + rest * to[c] + 255 * alpha * from[c]) / whole);
		}

		to[3] = static_cast<uint8_t> ((whole + 127) / 255);
	    }
	}

	below = std::move (made);
    }

    void fade (Piece& piece, uint8_t opacity) {
	for (size_t i = 3; opacity != 255 && i < piece.image.rgba.size (); i += 4) {
	    piece.image.rgba[i] = static_cast<uint8_t> ((piece.image.rgba[i] * opacity + 127) / 255);
	}
    }

    // where the painting of a joint meets its parent's: the middle of what both cover, else between their closest
    // pixels
    std::array<float, 2> meeting (const Component& child, const Component* parent) {
	const auto painted = [] (const Component& part, int x, int y) {
	    x -= part.x;
	    y -= part.y;

	    return x >= 0 && y >= 0 && x < part.image.width && y < part.image.height && part.alpha (x, y) != 0;
	};
	const auto each = [&painted] (const Component& part, const auto& visit) {
	    for (int y = part.y; y < part.y + part.image.height; y++) {
		for (int x = part.x; x < part.x + part.image.width; x++) {
		    if (painted (part, x, y)) {
			visit (x, y);
		    }
		}
	    }
	};
	double x = 0.0, y = 0.0, count = 0.0;

	each (child, [&] (int px, int py) {
	    if (parent == nullptr || painted (*parent, px, py)) {
		x += px;
		y += py;
		count++;
	    }
	});

	if (count > 0.0) {
	    return { static_cast<float> (x / count + 0.5), static_cast<float> (y / count + 0.5) };
	}

	const auto nearest = [&each] (const Component& part, std::array<double, 2> to) {
	    std::array<double, 2> found = to;
	    double least = std::numeric_limits<double>::max ();

	    each (part, [&] (int px, int py) {
		const double dx = px + 0.5 - to[0], dy = py + 0.5 - to[1];

		if (dx * dx + dy * dy < least) {
		    least = dx * dx + dy * dy;
		    found = { px + 0.5, py + 0.5 };
		}
	    });

	    return found;
	};
	const auto middle = [] (const Component& part) {
	    return std::array { part.x + part.image.width * 0.5, part.y + part.image.height * 0.5 };
	};
	const auto a = middle (child), b = middle (*parent);
	auto here = nearest (child, { (a[0] + b[0]) * 0.5, (a[1] + b[1]) * 0.5 });
	const auto there = nearest (*parent, here);

	here = nearest (child, there);

	return { static_cast<float> ((here[0] + there[0]) * 0.5), static_cast<float> ((here[1] + there[1]) * 0.5) };
    }

    class RigReader {
    public:
	explicit RigReader (const PsdDocument& document) : m_document (document) {
	    std::set<uint32_t> seen;

	    for (const auto& layer : document.layers) {
		if (layer.id && !seen.insert (*layer.id).second) {
		    m_repeated.insert (*layer.id);
		}
	    }
	}

	Rig read (size_t top) {
	    const Layer& rig = layerAt (top);

	    checkFrame (rig);
	    m_rig.width = m_document.width;
	    m_rig.height = m_document.height;

	    size_t root = top;

	    // a single group in it is the root joint, else the Rig itself is
	    if (rig.children.size () == 1) {
		const Layer& only = layerAt (rig.children.front ());

		if (only.group && !isCalled (only.name, "artwork") && !isCalled (only.name, "appearances")) {
		    root = rig.children.front ();
		}
	    }

	    joint (root, -1);

	    if (m_rig.limbs.empty ()) {
		refuse (rig, "the rig contains no artwork");
	    }

	    place ();
	    share ();

	    return std::move (m_rig);
	}

    private:
	[[nodiscard]] const Layer& layerAt (size_t index) const { return m_document.layers[index]; }

	uint32_t idOf (const Layer& layer) const {
	    if (!layer.id || m_repeated.contains (*layer.id)) {
		refuse (layer, "a unique native Photoshop layer ID is required; resave this document in Photoshop");
	    }

	    return *layer.id;
	}

	static void check (const Layer& layer) {
	    const std::string_view blend (layer.blend.data (), layer.blend.size ());

	    if (layer.mask || layer.vector) {
		refuse (layer, "masks and vector content must be rasterized before puppet import");
	    }

	    if (layer.live) {
		refuse (
		    layer,
		    "text, adjustment layers, Smart Objects and layer effects must be rasterized before puppet import"
		);
	    }

	    if (layer.clipping || layer.mixing) {
		refuse (
		    layer, "clipping, Blend If, fill opacity and knockout settings are not supported by puppet import"
		);
	    }

	    if (blend != "norm" && !(layer.group && blend == "pass")) {
		refuse (layer, "puppet import supports Normal blending and Pass Through groups");
	    }

	    if (layer.group && blend == "pass" && layer.opacity != 255) {
		refuse (layer, "Pass Through groups must have 100% opacity, or use Normal blending");
	    }
	}

	void checkFrame (const Layer& layer) const {
	    idOf (layer);
	    check (layer);

	    if (layer.opacity != 255) {
		refuse (
		    layer, "Rig and joint groups must have 100% opacity; set opacity on their artwork layers instead"
		);
	    }
	}

	void refuseMarkers (const Layer& layer) const {
	    if (isMarker (layer)) {
		refuse (
		    layer,
		    "joint marker layers must be direct children of their joint group, outside Artwork and Appearances"
		);
	    }

	    for (const size_t child : layer.children) {
		refuseMarkers (layerAt (child));
	    }
	}

	[[nodiscard]] Piece raster (const Layer& layer) const {
	    return trimmed ({ layer.left, layer.top, m_document.pixels (layer) });
	}

	// `shown`: the group counts although its eye is off
	Piece paint (const Layer& layer, bool shown) const {
	    if (!shown && !layer.visible) {
		return {};
	    }

	    check (layer);

	    Piece made;

	    if (layer.group) {
		for (auto child = layer.children.rbegin (); child != layer.children.rend (); ++child) {
		    layOver (layer, made, paint (layerAt (*child), false));
		}
	    } else if (layer.hasPixels ()) {
		made = raster (layer);
	    }

	    fade (made, layer.opacity);

	    return trimmed (std::move (made));
	}

	Component component (const Layer& layer, std::string name, Piece piece) {
	    const uint32_t id = idOf (layer);

	    if (piece.empty ()) {
		refuse (layer, "the artwork is empty; each appearance must contain visible painted pixels");
	    }

	    m_artwork += piece.image.rgba.size ();

	    if (m_artwork > MaxArtwork) {
		refuse (layer, "the puppet exceeds the supported total artwork size");
	    }

	    return { id, std::move (name), piece.x, piece.y, std::move (piece.image) };
	}

	const Layer* appearancesIn (const std::vector<size_t>& paintings) const {
	    const Layer* found = nullptr;
	    const auto take = [&found] (const Layer& layer) {
		if (found != nullptr) {
		    refuse (layer, "a joint can own only one Appearances group");
		}

		found = &layer;
	    };

	    for (const size_t index : paintings) {
		const Layer& layer = layerAt (index);

		refuseMarkers (layer);

		if (!layer.group) {
		    continue;
		}

		if (isCalled (layer.name, "appearances")) {
		    take (layer);

		    continue;
		}

		idOf (layer);
		check (layer);

		for (const size_t child : layer.children) {
		    const Layer& inner = layerAt (child);

		    if (!inner.group || !isCalled (inner.name, "appearances")) {
			continue;
		    }

		    if (layer.children.size () != 1) {
			refuse (
			    layer,
			    "Artwork containing Appearances must contain only that group; move shared painting into "
			    "each "
			    "alternative"
			);
		    }

		    take (inner);
		    m_inArtwork = layer.opacity;
		}
	    }

	    if (found != nullptr && paintings.size () != 1) {
		refuse (
		    *found,
		    "artwork with Appearances cannot contain shared painting; move shared painting into each "
		    "alternative"
		);
	    }

	    return found;
	}

	Limb limb (const Layer& owner, size_t joint, const std::vector<size_t>& paintings) {
	    Limb made { .id = idOf (owner), .name = owner.name, .joint = joint, .joints = {}, .components = {} };

	    m_inArtwork = 255;

	    if (const Layer* group = appearancesIn (paintings)) {
		made.id = idOf (*group);
		made.appearances = true;
		check (*group);

		if (group->children.empty ()) {
		    refuse (*group, "the appearance group has no alternatives");
		}

		// the topmost is the reference. WE 2.9.74 means that too but reads a PSD's layers upside down
		for (const size_t child : group->children) {
		    const Layer& drawing = layerAt (child);
		    Piece piece = paint (drawing, true);

		    fade (piece, group->opacity);
		    fade (piece, m_inArtwork);
		    made.components.push_back (component (drawing, drawing.name, trimmed (std::move (piece))));
		}

		return made;
	    }

	    Piece whole;

	    for (auto index = paintings.rbegin (); index != paintings.rend (); ++index) {
		layOver (owner, whole, paint (layerAt (*index), layerAt (*index).group));
	    }

	    made.components.push_back (component (owner, owner.name, std::move (whole)));

	    return made;
	}

	void joint (size_t index, int parent) {
	    const Layer& layer = layerAt (index);
	    const size_t number = m_rig.joints.size ();
	    const Layer* marker = nullptr;
	    bool artwork = false;
	    std::vector<size_t> paintings;

	    checkFrame (layer);

	    for (const size_t child : layer.children) {
		const Layer& inner = layerAt (child);

		if (isMarker (inner)) {
		    if (marker != nullptr) {
			refuse (
			    layer, "each joint group may contain at most one pixel layer whose name starts with joint"
			);
		    }

		    marker = &inner;
		} else if (inner.group && isCalled (inner.name, "artwork")) {
		    if (artwork) {
			refuse (layer, "a joint can own only one Artwork group");
		    }

		    artwork = true;
		    paintings.push_back (child);
		} else if (!inner.group || isCalled (inner.name, "appearances")) {
		    paintings.push_back (child);
		}
	    }

	    m_rig.joints.push_back ({ .id = idOf (layer), .name = layer.name, .parent = parent });
	    m_marked.push_back (marker != nullptr);
	    m_layers.push_back (index);

	    if (marker != nullptr) {
		check (*marker);

		if (!marker->hasPixels ()) {
		    refuse (*marker, "the joint marker must be a nonempty raster layer");
		}

		const Piece spot = raster (*marker);

		if (spot.empty ()) {
		    refuse (*marker, "the joint marker has no painted pixels");
		}

		m_rig.joints[number].x = static_cast<float> (spot.x + spot.image.width * 0.5);
		m_rig.joints[number].y = static_cast<float> (spot.y + spot.image.height * 0.5);
	    }

	    std::optional<Limb> own;

	    if (!paintings.empty ()) {
		own = limb (layer, number, paintings);
	    }

	    size_t painted = 0;
	    bool split = false;

	    for (const size_t child : layer.children) {
		if (std::ranges::find (paintings, child) != paintings.end ()) {
		    if (split) {
			refuse (
			    layer,
			    "artwork is split around a child element; place this joint's painting together in the "
			    "layer "
			    "stack"
			);
		    }

		    if (painted++ == 0) {
			m_rig.joints[number].limb = static_cast<int> (m_rig.limbs.size ());
			m_rig.limbs.push_back (std::move (*own));
		    }
		} else if (layerAt (child).group) {
		    const size_t before = m_rig.limbs.size ();

		    joint (child, static_cast<int> (number));
		    split |= painted > 0 && m_rig.limbs.size () != before;
		}
	    }
	}

	void place () {
	    for (size_t i = 0; i < m_rig.joints.size (); i++) {
		Joint& one = m_rig.joints[i];

		if (!m_marked[i]) {
		    if (one.limb < 0) {
			refuse (
			    layerAt (m_layers[i]),
			    "a joint without its own artwork needs a direct painted marker layer whose name starts "
			    "with "
			    "joint"
			);
		    }

		    const Component* above = nullptr;

		    for (int at = one.parent; at >= 0 && above == nullptr;
			 at = m_rig.joints[static_cast<size_t> (at)].parent) {
			if (const int limb = m_rig.joints[static_cast<size_t> (at)].limb; limb >= 0) {
			    above = &m_rig.limbs[static_cast<size_t> (limb)].components.front ();
			}
		    }

		    const auto [x, y]
			= meeting (m_rig.limbs[static_cast<size_t> (one.limb)].components.front (), above);

		    one.x = x;
		    one.y = y;
		}

		if (one.x < 0.0f || one.y < 0.0f || one.x > static_cast<float> (m_rig.width)
		    || one.y > static_cast<float> (m_rig.height)) {
		    m_rig.warnings.push_back ("Joint '" + one.name + "' is outside the PSD canvas.");
		}
	    }
	}

	// a joint without a painting bends the one above it
	void share () {
	    for (size_t i = 0; i < m_rig.joints.size (); i++) {
		Joint& one = m_rig.joints[i];

		if (one.limb < 0 && one.parent >= 0) {
		    one.limb = m_rig.joints[static_cast<size_t> (one.parent)].limb;
		}

		if (one.limb >= 0) {
		    m_rig.limbs[static_cast<size_t> (one.limb)].joints.push_back (i);
		}
	    }
	}

	const PsdDocument& m_document;
	Rig m_rig;
	std::set<uint32_t> m_repeated;
	std::vector<bool> m_marked;
	std::vector<size_t> m_layers;
	size_t m_artwork = 0;
	mutable uint8_t m_inArtwork = 255;
    };

    // the ids of groups and drawings count together; the ones of an earlier import stay
    class Ids {
    public:
	explicit Ids (const json& known) {
	    for (const char* kind : { "groups", "drawings" }) {
		const json list = known.value (kind, json::object ());

		for (const auto& [layer, id] : list.items ()) {
		    if (id.is_number_integer () && id.get<int64_t> () > 0) {
			m_known[kind][layer] = id.get<uint64_t> ();
			m_next = std::max (m_next, id.get<uint64_t> () + 1);
		    }
		}
	    }
	}

	uint64_t of (const char* kind, uint32_t layer) {
	    const std::string key = std::to_string (layer);
	    const auto [found, added] = m_known[kind].try_emplace (key, m_next);

	    if (added) {
		m_next++;
	    }

	    m_used[kind][key] = found->second;

	    return found->second;
	}

	[[nodiscard]] json used () const { return m_used; }

    private:
	std::map<std::string, std::map<std::string, uint64_t>> m_known;
	json m_used = { { "groups", json::object () }, { "drawings", json::object () } };
	uint64_t m_next = 1;
    };

    struct Spot {
	int x = 0;
	int y = 0;
    };

    void claim (Puppet& puppet, const Component& part, const Spot& at, uint16_t owner) {
	for (int y = 0; y < part.image.height; y++) {
	    for (int x = 0; x < part.image.width; x++) {
		if (part.alpha (x, y) != 0) {
		    puppet.owner[puppet.at (at.x + x, at.y + y)] = owner;
		}
	    }
	}
    }

    json groupOf (const Limb& limb, const std::vector<Spot>& spots, const PuppetAppearances::Sheet& sheet, Ids& ids) {
	const Component& reference = limb.components.front ();
	const uint64_t first = ids.of ("drawings", reference.id);
	const auto text = [] (int x, int y) { return std::to_string (x) + " " + std::to_string (y); };
	json drawings = json::array ();

	for (size_t i = 0; i < limb.components.size (); i++) {
	    const Component& one = limb.components[i];
	    std::set<uint32_t> labels;

	    for (int y = 0; y < one.image.height; y++) {
		for (int x = 0; x < one.image.width; x++) {
		    if (one.alpha (x, y) > Painted) {
			labels.insert (sheet.labels
					   [static_cast<size_t> (spots[i].y + y) * static_cast<size_t> (sheet.width)
					    + static_cast<size_t> (spots[i].x + x)]);
		    }
		}
	    }

	    labels.erase (0);

	    json made { { "id", ids.of ("drawings", one.id) },
			{ "name", one.name },
			{ "offset",
			  text (
			      spots[i].x - one.x - (spots[0].x - reference.x),
			      spots[i].y - one.y - (spots[0].y - reference.y)
			  ) } };

	    AppearanceEdit::replaceShapes (made, { labels.begin (), labels.end () }, sheet);
	    drawings.push_back (std::move (made));
	}

	return { { "id", ids.of ("groups", limb.id) },
		 { "name", limb.name },
		 { "type", "mesh" },
		 { "reference", first },
		 { "default", first },
		 { "origin", text (spots[0].x, spots[0].y) },
		 { "vertexislands", json::array () },
		 { "sourceislands", json::array () },
		 { "appearances", drawings } };
    }
}

Rig read (const PsdDocument& document) {
    std::optional<size_t> found;

    for (const size_t index : document.top) {
	if (document.layers[index].group && isCalled (document.layers[index].name, "rig")) {
	    if (found) {
		refuse (document.layers[index], "only one top-level Rig group is supported");
	    }

	    found = index;
	}
    }

    if (!found) {
	throw std::runtime_error ("The PSD has no Rig group.");
    }

    Rig rig = RigReader (document).read (*found);

    if (document.top.size () > 1) {
	rig.warnings.emplace_back ("Layers outside Rig are not included in the puppet.");
    }

    return rig;
}

void spreadOwners (Puppet& puppet, int steps, bool colours) {
    std::vector<size_t> edge, next;

    for (size_t i = 0; i < puppet.owner.size (); i++) {
	if (puppet.owner[i] != 0) {
	    edge.push_back (i);
	}
    }

    const auto width = static_cast<size_t> (puppet.sheet.width);

    for (; steps > 0 && !edge.empty (); steps--) {
	for (const size_t from : edge) {
	    const auto take = [&] (bool inside, size_t to) {
		if (inside && puppet.owner[to] == 0) {
		    puppet.owner[to] = puppet.owner[from];
		    // a see-through pixel mixes its colour into the edge when the picture is scaled
		    if (colours) {
			std::copy_n (
			    puppet.sheet.rgba.begin () + static_cast<std::ptrdiff_t> (from * 4), 3,
			    puppet.sheet.rgba.begin () + static_cast<std::ptrdiff_t> (to * 4)
			);
		    }

		    next.push_back (to);
		}
	    };

	    take (from % width != 0, from - 1);
	    take (from % width != width - 1, from + 1);
	    take (from >= width, from - width);
	    take (from + width < puppet.owner.size (), from + width);
	}

	edge.swap (next);
	next.clear ();
    }
}

Puppet build (const Rig& rig, const json& known) {
    std::vector<SheetSource> sources;
    std::vector<std::pair<size_t, size_t>> places;

    // every layer reserves its own rectangle, the reference drawing of a limb with appearances the union of the limb's
    // drawings; ids only have to be unique here
    for (size_t l = 0; l < rig.limbs.size (); l++) {
	const Limb& limb = rig.limbs[l];
	SheetRect all;

	for (size_t c = 0; c < limb.components.size (); c++) {
	    const Component& part = limb.components[c];
	    const SheetRect own { part.x, part.y, part.image.width, part.image.height };

	    if (c == 0) {
		all = own;
	    } else {
		const int right = std::max (all.x + all.width, own.x + own.width);
		const int bottom = std::max (all.y + all.height, own.y + own.height);

		all.x = std::min (all.x, own.x);
		all.y = std::min (all.y, own.y);
		all.width = right - all.x;
		all.height = bottom - all.y;
	    }
	}

	if (limb.appearances && (all.width > 0x8000 || all.height > 0x8000)) {
	    throw std::runtime_error ("The aligned PSD appearances exceed the supported sheet dimensions.");
	}

	for (size_t c = 0; c < limb.components.size (); c++) {
	    const Component& part = limb.components[c];
	    SheetSource source;

	    source.id = std::to_string (sources.size ());
	    source.image = part.image;
	    source.offsetX = part.x;
	    source.offsetY = part.y;
	    source.reservation
		= limb.appearances && c == 0 ? all : SheetRect { part.x, part.y, part.image.width, part.image.height };
	    sources.push_back (std::move (source));
	    places.emplace_back (l, c);
	}
    }

    std::string error;
    auto packed = packSheet (sources, &error);

    if (!packed) {
	throw std::runtime_error (error.empty () ? "Failed to pack texture sheet." : error);
    }

    if (packed->image.width > MaxSheet || packed->image.height > MaxSheet) {
	throw std::runtime_error ("The aligned PSD appearances exceed the supported sheet dimensions.");
    }

    Puppet puppet;
    std::vector<std::vector<Spot>> spots;

    puppet.sheet = std::move (packed->image);
    puppet.owner.resize (static_cast<size_t> (puppet.sheet.width) * static_cast<size_t> (puppet.sheet.height));

    for (const auto& limb : rig.limbs) {
	spots.emplace_back (limb.components.size ());
	puppet.owners.push_back (limb.joints);
    }

    for (const auto& placement : packed->placements) {
	const auto [l, c] = places[std::stoul (placement.id)];
	const Component& part = rig.limbs[l].components[c];

	spots[l][c] = { placement.destination.x - placement.source.x + part.x,
			placement.destination.y - placement.source.y + part.y };
    }

    for (size_t l = 0; l < rig.limbs.size (); l++) {
	for (size_t c = 0; c < rig.limbs[l].components.size (); c++) {
	    claim (puppet, rig.limbs[l].components[c], spots[l][c], static_cast<uint16_t> (l + 1));
	}
    }

    spreadOwners (puppet, packed->border, true);

    const auto right = static_cast<float> (puppet.sheet.width) * 0.5f;
    const auto up = static_cast<float> (puppet.sheet.height) * 0.5f;

    for (const Joint& joint : rig.joints) {
	// what lies on the picture's middle is in the middle of the sheet's frame
	const float x = joint.x - static_cast<float> (rig.width) * 0.5f;
	const float y = static_cast<float> (rig.height) * 0.5f - joint.y;
	Bone bone { .source = joint.id, .name = joint.name, .parent = joint.parent, .x = x, .y = y };

	if (joint.limb >= 0) {
	    const auto limb = static_cast<size_t> (joint.limb);
	    const Component& part = rig.limbs[limb].components.front ();

	    bone.x = static_cast<float> (spots[limb][0].x - part.x) + joint.x - right;
	    bone.y = up - (static_cast<float> (spots[limb][0].y - part.y) + joint.y);
	    bone.shift = { x - bone.x, y - bone.y };
	    // the topmost is drawn last
	    bone.priority = static_cast<int> (rig.limbs.size () - limb);
	}

	puppet.bones.push_back (std::move (bone));
    }

    // a skeleton has two bones at least
    if (puppet.bones.size () == 1) {
	Bone tip = puppet.bones.front ();

	tip.source = 0;
	tip.parent = 0;
	tip.name += " tip";
	puppet.bones.push_back (std::move (tip));
    }

    const std::vector<uint8_t> alpha = sheetAlpha (puppet.sheet);

    const auto shapes = PuppetAppearances::shapesOf ({ puppet.sheet.width, puppet.sheet.height, alpha.data () });
    Ids ids (known);

    for (size_t l = 0; l < rig.limbs.size (); l++) {
	if (rig.limbs[l].appearances) {
	    puppet.groups.push_back (groupOf (rig.limbs[l], spots[l], shapes, ids));
	}
    }

    puppet.ids = ids.used ();
    puppet.ids["sheet"] = { puppet.sheet.width, puppet.sheet.height };
    puppet.ids["parts"] = json::object ();

    for (size_t l = 0; l < rig.limbs.size (); l++) {
	for (size_t c = 0; c < rig.limbs[l].components.size (); c++) {
	    const Component& part = rig.limbs[l].components[c];

	    puppet.ids["parts"][std::to_string (part.id)]
		= { part.x, part.y, spots[l][c].x, spots[l][c].y, part.image.width, part.image.height };
	}
    }

    return puppet;
}

json referencePose (
    const std::vector<std::array<float, 2>>& shifts, const std::vector<int>& parents, const std::vector<double>& angles
) {
    json pose = json::array ();

    for (size_t i = 0; i < shifts.size (); i++) {
	const bool child = parents[i] >= 0;
	const double x = shifts[i][0] - (child ? shifts[static_cast<size_t> (parents[i])][0] : 0.0f);
	const double y = shifts[i][1] - (child ? shifts[static_cast<size_t> (parents[i])][1] : 0.0f);
	const double turn = i < angles.size () ? angles[i] : 0.0;

	if (x == 0.0 && y == 0.0) {
	    continue;
	}

	std::ostringstream text;

	text.imbue (std::locale::classic ());
	text << "1 0 0 0 0 1 0 0 0 0 1 0 " << std::cos (turn) * x + std::sin (turn) * y << " "
	     << std::cos (turn) * y - std::sin (turn) * x << " 0 1";
	pose.push_back ({ { "id", i }, { "alpha", 1.0 }, { "transform", text.str () } });
    }

    return pose;
}

json weights (const json& source, const Puppet& puppet, const std::vector<AutoWeightCarry>& carried) {
    const std::vector<uint8_t> alpha = sheetAlpha (puppet.sheet);

    const PuppetPicture picture { puppet.sheet.width, puppet.sheet.height, alpha.data () };

    if (!puppet.hints.empty () || !puppet.joints.empty ()) {
	return automaticPuppetWeights (source, picture, puppet.hints, puppet.joints, carried);
    }

    const json& bones = source["puppet"]["bones"];
    json made = automaticPuppetWeights (source, picture);
    std::vector<size_t> owner;

    for (const auto& sample : made) {
	std::istringstream place (sample["localpos"].get<std::string> ());
	float x = 0.0f, y = 0.0f;

	place >> x >> y;

	const int column
	    = std::clamp (static_cast<int> (x + static_cast<float> (picture.width) * 0.5f), 0, picture.width - 1);
	const int row
	    = std::clamp (static_cast<int> (static_cast<float> (picture.height) * 0.5f - y), 0, picture.height - 1);

	owner.push_back (puppet.owner[puppet.at (column, row)]);
    }

    for (size_t l = 0; l < puppet.owners.size (); l++) {
	const auto& joints = puppet.owners[l];
	json own = source;
	json list = json::array ();

	for (const size_t joint : joints) {
	    json bone = bones[joint];
	    const auto parent = std::ranges::find (joints, static_cast<size_t> (intField (bone, "parent", -1)));

	    bone["parent"] = parent != joints.end () ? static_cast<int> (parent - joints.begin ()) : -1;
	    list.push_back (std::move (bone));
	}

	own["puppet"]["bones"] = list;

	const json samples = joints.size () > 1 ? automaticPuppetWeights (own, picture) : json ();

	for (size_t i = 0; i < owner.size (); i++) {
	    if (owner[i] != l + 1) {
		continue;
	    }

	    made[i]["indices"] = joints.size () > 1
		? samples[i]["indices"]
		: json (std::to_string (intField (bones[joints.front ()], "id")) + " 0 0 0");
	    made[i]["weights"] = joints.size () > 1 ? samples[i]["weights"] : json ("1.00000 0.00000 0.00000 0.00000");
	}
    }

    return made;
}
}
