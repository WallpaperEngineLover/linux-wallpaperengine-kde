#include "PsdImport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>

#include <QCryptographicHash>

#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/AutoWeights.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

using nlohmann::json;

namespace Editor::PsdImport {
using WallpaperEngine::Editor::intField;
using WallpaperEngine::Editor::listField;
using WallpaperEngine::Editor::numbersField;
using WallpaperEngine::Editor::SheetRect;
using WallpaperEngine::Editor::stringField;
using WallpaperEngine::Editor::PsdPuppet::Puppet;
using WallpaperEngine::Editor::PsdPuppet::Rig;
using Settings = PuppetWarpDialog::Settings;

namespace {
    template <typename Value> Value at (const std::vector<Value>& list, size_t index, Value fallback) {
	return index < list.size () ? list[index] : fallback;
    }

    const json& objectOf (const json& node, const char* key) {
	static const json none = json::object ();

	return node.is_object () && node.contains (key) && node[key].is_object () ? node[key] : none;
    }

    int jointOf (const Settings& settings, uint32_t source) {
	const auto found = std::ranges::find (settings.placed, source, &Settings::Placed::source);

	return source != 0 && found != settings.placed.end () ? static_cast<int> (found - settings.placed.begin ())
							      : -1;
    }

    void addJoint (Settings& to, const Settings* from, size_t index) {
	const auto keep = [&] (auto& list, const auto& old, auto fallback) {
	    list.push_back (from != nullptr ? at (old, index, fallback) : fallback);
	};
	const Settings none;
	const Settings& old = from != nullptr ? *from : none;

	keep (to.physics, old.physics, std::string ());
	keep (to.responsiveness, old.responsiveness, 67);
	keep (to.angles, old.angles, std::array<double, 3> { 0.0, 0.0, 0.0 });
	keep (to.constraintKeys, old.constraintKeys, json (json::object ()));
	keep (to.blendRules, old.blendRules, json (json::array ()));
	keep (to.boneIds, old.boneIds, 0);
    }

    void keepOwnJoints (Settings& made, const Settings& before, std::vector<int>& places) {
	for (size_t i = 0; i < before.placed.size (); i++) {
	    const int parent = at (before.parents, i, -1);

	    if (before.placed[i].source != 0 || parent < 0 || places[static_cast<size_t> (parent)] < 0) {
		continue;
	    }

	    const auto above = static_cast<size_t> (places[static_cast<size_t> (parent)]);
	    const auto [x, y] = before.joints[i];
	    const auto [fromX, fromY] = before.joints[static_cast<size_t> (parent)];
	    const auto [toX, toY] = made.joints[above];

	    places[i] = static_cast<int> (made.joints.size ());
	    made.joints.emplace_back (x - fromX + toX, y - fromY + toY);
	    made.parents.push_back (static_cast<int> (above));
	    made.names.push_back (at (before.names, i, std::string ()));
	    made.placed.push_back ({ .shift = made.placed[above].shift, .priority = made.placed[above].priority });
	    addJoint (made, &before, i);
	}
    }

    // blend rules name joints by their place in the list
    void renumberRules (Settings& made, const std::vector<int>& places) {
	for (json& rules : made.blendRules) {
	    json kept = json::array ();

	    for (json rule : rules) {
		const int target = rule.value ("target", -1);

		if (target >= 0 && static_cast<size_t> (target) < places.size ()
		    && places[static_cast<size_t> (target)] >= 0) {
		    rule["target"] = places[static_cast<size_t> (target)];
		    kept.push_back (std::move (rule));
		}
	    }

	    rules = std::move (kept);
	}
    }

    std::string limbOf (const WallpaperEngine::Editor::SheetMove& move, uint32_t source) {
	const auto found = std::ranges::find_if (move.limbs, [source] (const auto& limb) {
	    return WallpaperEngine::Editor::sheetLimbNumber (limb.first) == source;
	});

	return source != 0 && found != move.limbs.end () ? found->first : std::string ("sheet_body");
    }

    // the old weight samples of a joint added by hand to a puppet sheet, moved with the limb of the nearest sheet joint
    // above it (`sub_18029A330`: when no sample lies near the limb's old picture all of them stay where they were)
    std::vector<WallpaperEngine::Editor::AutoWeightCarry> carriedJoints (
	const Puppet& puppet, const Settings& before, const std::vector<int>& places, int oldRoot,
	const WallpaperEngine::Editor::SheetMove* move
    ) {
	struct Sample {
	    float x = 0.0f, y = 0.0f;
	    std::array<int, 4> bones {};
	    std::array<float, 4> weights {};
	};

	std::vector<Sample> samples;

	for (const json& entry : before.weights.is_array () ? before.weights : json::array ()) {
	    Sample sample;
	    std::istringstream at (entry.value ("localpos", std::string ()));
	    std::istringstream ids (entry.value ("indices", std::string ()));
	    std::istringstream amounts (entry.value ("weights", std::string ()));

	    at >> sample.x >> sample.y;

	    for (int k = 0; k < 4; k++) {
		ids >> sample.bones[k];
		amounts >> sample.weights[k];
	    }

	    const float sum = ((sample.weights[1] + sample.weights[0]) + sample.weights[2]) + sample.weights[3];

	    if (sum <= 1.1920929e-07f) {
		sample.weights = { 1.0f, 0.0f, 0.0f, 0.0f };
	    } else {
		for (auto& w : sample.weights) {
		    w /= sum;
		}
	    }

	    samples.push_back (sample);
	}

	const auto sheetJoint = [&before, &places, oldRoot] (int joint) {
	    return places[static_cast<size_t> (joint)] >= 0
		&& (joint == oldRoot || before.placed[static_cast<size_t> (joint)].source != 0);
	};
	std::vector<WallpaperEngine::Editor::AutoWeightCarry> carried;

	for (size_t i = 0; i < before.placed.size () && !samples.empty (); i++) {
	    if (places[i] < 0 || sheetJoint (static_cast<int> (i))) {
		continue;
	    }

	    int above = at (before.parents, i, -1);

	    for (size_t steps = 0; above >= 0 && !sheetJoint (above) && steps < before.parents.size (); steps++) {
		above = at (before.parents, static_cast<size_t> (above), -1);
	    }

	    if (above < 0 || !sheetJoint (above)) {
		continue;
	    }

	    const auto owner = static_cast<size_t> (places[static_cast<size_t> (above)]);
	    const uint32_t source = puppet.bones[owner].source;
	    WallpaperEngine::Editor::AutoWeightCarry carry { static_cast<size_t> (places[i]), owner, {} };
	    const auto weightOf = [i] (const Sample& sample) {
		float w = 0.0f;

		for (int k = 0; k < 4; k++) {
		    w += sample.bones[k] == static_cast<int> (i) ? sample.weights[k] : 0.0f;
		}

		return w;
	    };

	    for (const auto& sample : samples) {
		const auto to = move != nullptr
		    ? move->moved (limbOf (*move, owner == 0 ? 0 : source), sample.x, sample.y)
		    : std::optional<std::array<float, 2>> ({ sample.x, sample.y });

		if (to) {
		    carry.points.push_back ({ (*to)[0], (*to)[1], weightOf (sample) });
		}
	    }

	    if (carry.points.empty ()) {
		for (const auto& sample : samples) {
		    carry.points.push_back ({ sample.x, sample.y, weightOf (sample) });
		}
	    }

	    carried.push_back (std::move (carry));
	}

	return carried;
    }

    // WE's `weightshash`: SHA-1 of the samples as compact JSON; another one says they were painted since the import
    std::string hashOf (const json& weights) {
	const std::string text = weights.is_array () ? weights.dump () : std::string ();

	return QCryptographicHash::hash (QByteArray::fromStdString (text), QCryptographicHash::Sha1)
	    .toHex ()
	    .toStdString ();
    }

    struct Part {
	std::string layer;
	QRect sheet;
	QPoint moved;
    };

    std::vector<Part> partsOf (const json& psd) {
	std::vector<Part> parts;

	for (const auto& [layer, box] : objectOf (psd, "parts").items ()) {
	    if (box.is_array () && box.size () == 6
		&& std::ranges::all_of (box, [] (const json& one) { return one.is_number_integer (); })) {
		const auto at = [&box] (size_t index) { return box[index].get<int> (); };

		parts.push_back (
		    { layer, QRect (at (2), at (3), at (4), at (5)), QPoint (at (2) - at (0), at (3) - at (1)) }
		);
	    }
	}

	return parts;
    }

    // Moves places on the old sheet to the new one, the nearest painting of the old sheet decides. Painted samples keep
    // their place in the document (`sub_1801A0770`), a locked mesh stays on its painting while that has its size: WE
    // keeps such a painting where it was on the sheet
    class SheetShift {
    public:
	SheetShift (const json& before, const json& after, bool locked) : m_from (partsOf (before)) {
	    for (auto& part : partsOf (after)) {
		m_to.emplace (part.layer, part);
	    }

	    for (const Part& part : m_from) {
		if (const auto now = m_to.find (part.layer); now != m_to.end ()) {
		    m_by[part.layer] = locked && now->second.sheet.size () == part.sheet.size ()
			? now->second.sheet.topLeft () - part.sheet.topLeft ()
			: now->second.moved - part.moved;
		}
	    }

	    m_oldSize = sizeOf (before);
	    m_newSize = sizeOf (after);
	}

	[[nodiscard]] bool known () const { return !m_from.empty () && !m_oldSize.isEmpty () && !m_newSize.isEmpty (); }

	[[nodiscard]] const Part* partAt (float x, float y) const {
	    return nearest (m_from, x + m_oldSize.width () * 0.5f, m_oldSize.height () * 0.5f - y);
	}

	[[nodiscard]] bool stays (const std::string& layer) const { return m_to.contains (layer); }

	[[nodiscard]] std::array<float, 2> moved (const Part& part, float x, float y) const {
	    const QPoint by = m_by.at (part.layer);

	    return { x + m_oldSize.width () * 0.5f + by.x () - m_newSize.width () * 0.5f,
		     m_newSize.height () * 0.5f - (m_oldSize.height () * 0.5f - y + by.y ()) };
	}

	[[nodiscard]] std::string layerAt (float x, float y) const {
	    std::vector<Part> parts;

	    parts.reserve (m_to.size ());
	    for (const auto& [layer, part] : m_to) {
		parts.push_back (part);
	    }

	    const Part* found = nearest (parts, x + m_newSize.width () * 0.5f, m_newSize.height () * 0.5f - y);

	    return found != nullptr ? found->layer : std::string ();
	}

	[[nodiscard]] QImage moved (const QImage& picture) const {
	    // a mask lies over the whole sheet, whatever its own size
	    const QImage mask = picture.size () == m_oldSize
		? picture
		: picture.scaled (m_oldSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

	    QImage out (m_newSize, mask.format ());

	    out.setColorTable (mask.colorTable ());
	    out.fill (0);

	    for (const Part& part : m_from) {
		const QPoint by = m_by.at (part.layer);

		for (int y = part.sheet.top (); y <= part.sheet.bottom (); y++) {
		    for (int x = part.sheet.left (); x <= part.sheet.right (); x++) {
			if (mask.valid (x, y) && out.valid (x + by.x (), y + by.y ())) {
			    out.setPixel (x + by.x (), y + by.y (), mask.pixel (x, y));
			}
		    }
		}
	    }

	    return out;
	}

    private:
	static QSize sizeOf (const json& psd) {
	    const json size = psd.value ("sheet", json::array ());

	    return size.is_array () && size.size () == 2 && size[0].is_number_integer () && size[1].is_number_integer ()
		? QSize (size[0].get<int> (), size[1].get<int> ())
		: QSize ();
	}

	static const Part* nearest (const std::vector<Part>& parts, float x, float y) {
	    const Part* found = nullptr;
	    float best = std::numeric_limits<float>::max ();

	    for (const Part& part : parts) {
		const float dx = x
		    - std::clamp (x, static_cast<float> (part.sheet.x ()),
				  static_cast<float> (part.sheet.x () + part.sheet.width ()));
		const float dy = y
		    - std::clamp (y, static_cast<float> (part.sheet.y ()),
				  static_cast<float> (part.sheet.y () + part.sheet.height ()));

		if (dx * dx + dy * dy < best) {
		    best = dx * dx + dy * dy;
		    found = &part;
		}
	    }

	    return found;
	}

	std::vector<Part> m_from;
	std::map<std::string, Part> m_to;
	std::map<std::string, QPoint> m_by;
	QSize m_oldSize;
	QSize m_newSize;
    };

    // painted samples go with their painting and its joints' new places; what they say about a joint that is gone goes
    // to the one above it. Paintings without samples of their own keep the automatic ones
    json carriedWeights (
	const json& automatic, const Settings& before, const std::vector<int>& places, const SheetShift& shift
    ) {
	json kept = json::array ();
	std::set<std::string> covered;

	for (json sample : before.weights) {
	    const auto spot = numbersField<float> (sample, "localpos");
	    const Part* part = spot.size () >= 2 ? shift.partAt (spot[0], spot[1]) : nullptr;

	    if (part == nullptr || !shift.stays (part->layer)) {
		continue;
	    }

	    std::string indices;

	    for (const float named : numbersField<float> (sample, "indices")) {
		int joint = static_cast<int> (named);

		while (joint > 0 && at (places, static_cast<size_t> (joint), -1) < 0) {
		    joint = at (before.parents, static_cast<size_t> (joint), -1);
		}

		indices += (indices.empty () ? "" : " ")
		    + std::to_string (joint >= 0 ? std::max (0, at (places, static_cast<size_t> (joint), 0)) : 0);
	    }

	    const auto [x, y] = shift.moved (*part, spot[0], spot[1]);

	    sample["localpos"] = WallpaperEngine::Editor::ObjectTemplates::vector3 (x, y, 0.0f);
	    sample["indices"] = indices;
	    kept.push_back (std::move (sample));
	    covered.insert (part->layer);
	}

	for (const json& sample : automatic) {
	    const auto spot = numbersField<float> (sample, "localpos");

	    if (spot.size () >= 2 && !covered.contains (shift.layerAt (spot[0], spot[1]))) {
		kept.push_back (sample);
	    }
	}

	return kept;
    }

    void carryMesh (Settings& made, const Settings& before, const SheetShift& shift) {
	const auto carry = [&shift] (std::vector<std::array<float, 2>> points) {
	    for (auto& point : points) {
		if (const Part* part = shift.partAt (point[0], point[1])) {
		    point = shift.moved (*part, point[0], point[1]);
		}
	    }

	    return points;
	};

	made.mesh = before.mesh;
	made.mesh.points = carry (before.mesh.points);
	made.extrusion = before.extrusion;
	made.extrusionScale = before.extrusionScale;
	made.depth = before.depth;
	made.depthSubdivision = before.depthSubdivision;
	made.depthPositions = carry (before.depthPositions);
	made.clipMasks = before.clipMasks;
	made.islands = before.islands;

	for (auto& mask : made.clipMasks) {
	    if (mask.picture.isNull ()) {
		continue;
	    }

	    mask.picture = shift.moved (mask.picture);

	    if (mask.picture.isNull ()) {
		made.clipMasks.clear ();
		made.islands.clear ();

		break;
	    }
	}
    }

    // the sheet of a locked mesh is one part that stays where it is, from the top left
    SheetShift grownSheet (const WallpaperEngine::Editor::SheetMove& move) {
	const auto sheetOf = [] (const std::array<float, 2>& corner, const json& parts) {
	    return json { { "parts", parts },
			  { "sheet",
			    { static_cast<int> (std::lround (corner[0] * -2.0f)),
			      static_cast<int> (std::lround (corner[1] * 2.0f)) } } };
	};
	const json size = sheetOf (move.oldCorner, json::object ())["sheet"];
	const json parts { { "sheet", { 0, 0, 0, 0, size[0], size[1] } } };

	return { sheetOf (move.oldCorner, parts), sheetOf (move.newCorner, parts), true };
    }

    // wallpaperui 2.9.74 `sub_1801D8F20`: a limb that is new on a locked sheet gets the automatic mesh of its own
    // piece of the sheet, which moves with the limb's bone and at the joint with the parent's
    void addLimbMeshes (Settings& made, const Puppet& puppet, const std::vector<SheetRect>& limbs) {
	const auto sheetAlpha = WallpaperEngine::Editor::sheetAlpha (puppet.sheet);
	const bool weighted = made.weights.is_array () && made.weights.size () == made.mesh.points.size ();
	const bool deep = !made.depth.empty () && made.depth.size () == made.mesh.points.size ();
	const bool placedDepth = deep && made.depthPositions.size () == made.depth.size ();
	json source = WallpaperEngine::Editor::ObjectTemplates::skeletonPuppet (
	    made.joints, made.parents, made.subdivision, 0.0, 0
	);

	source["puppet"]["padding"] = std::clamp (made.padding, 0, 200);
	source["puppet"]["holes"] = made.holes;

	for (const SheetRect& rect : limbs) {
	    std::vector<uint8_t> alpha;
	    uint16_t owner = 0;

	    for (int y = rect.y; y < rect.y + rect.height; y++) {
		for (int x = rect.x; x < rect.x + rect.width; x++) {
		    alpha.push_back (sheetAlpha[puppet.at (x, y)]);
		    owner = owner != 0 ? owner : puppet.owner[puppet.at (x, y)];
		}
	    }

	    if (owner == 0) {
		throw std::runtime_error ("A new character sheet limb has no valid bone for its geometry.");
	    }

	    const size_t bone = puppet.owners[owner - 1].front ();
	    const auto joint = std::ranges::find (puppet.joints, bone, &Puppet::JointBlend::child);
	    const auto own
		= WallpaperEngine::Editor::PuppetMesh::lock (source, { rect.width, rect.height, alpha.data () });

	    if (own.empty ()) {
		throw std::runtime_error ("Failed generating geometry for a new character sheet limb.");
	    }

	    const auto first = static_cast<uint32_t> (made.mesh.points.size ());
	    const int lastId = *std::ranges::max_element (made.mesh.ids);
	    const float right
		= static_cast<float> (rect.x) + static_cast<float> (rect.width - puppet.sheet.width) * 0.5f;
	    const float up
		= static_cast<float> (puppet.sheet.height - rect.height) * 0.5f - static_cast<float> (rect.y);

	    for (size_t i = 0; i < own.points.size (); i++) {
		const std::array<float, 2> point { own.points[i][0] + right, own.points[i][1] + up };

		made.mesh.points.push_back (point);
		made.mesh.ids.push_back (lastId + own.ids[i]);

		if (deep) {
		    made.depth.push_back (0.0f);
		}

		if (placedDepth) {
		    made.depthPositions.push_back (point);
		}

		if (weighted) {
		    std::array<int, 4> bones { static_cast<int> (bone), 0, 0, 0 };
		    std::array<float, 4> weights { 1.0f, 0.0f, 0.0f, 0.0f };

		    if (joint != puppet.joints.end ()) {
			WallpaperEngine::Editor::blendJoint (
			    *joint, joint->outside, point[0], point[1], bones, weights
			);
		    }

		    std::string indices, values;

		    for (size_t k = 0; k < bones.size (); k++) {
			indices += (k > 0 ? " " : "") + std::to_string (bones[k]);
			values += (k > 0 ? " " : "")
			    + WallpaperEngine::Editor::ObjectTemplates::compactNumber (weights[k]);
		    }

		    made.weights.push_back (
			{ { "indices", indices },
			  { "localpos", WallpaperEngine::Editor::ObjectTemplates::vector3 (point[0], point[1], 0.0f) },
			  { "weights", values } }
		    );
		}
	    }

	    for (auto face : own.faces) {
		for (uint32_t& point : face) {
		    point += first;
		}

		made.mesh.faces.push_back (std::move (face));
	    }
	}

	if (!made.islands.empty ()) {
	    made.islands.resize (static_cast<size_t> (WallpaperEngine::Editor::PuppetMesh::pieces (made.mesh).second));
	}
    }

    uint32_t layerOf (const json& entry, const char* key, const std::string& prefix) {
	const std::string name = stringField (entry, key);

	return name.starts_with (prefix)
	    ? static_cast<uint32_t> (std::strtoul (name.c_str () + prefix.size (), nullptr, 10))
	    : 0;
    }
}

Settings settingsOf (
    const Puppet& puppet, const std::string& file, const Settings* before,
    const WallpaperEngine::Editor::SheetMove* move
) {
    Settings made;

    if (before != nullptr) {
	made.subdivision = before->subdivision;
	made.padding = before->padding;
	made.holes = before->holes;
	made.swayDegrees = before->swayDegrees;
	made.delayFrames = before->delayFrames;
	made.channels = before->channels;
	made.alphaWriting = before->alphaWriting;
	made.appearanceKeys = before->appearanceKeys;
	made.appearanceFrames = before->appearanceFrames;
    }

    made.sway = before != nullptr && before->sway;

    const bool lockedSheet = before != nullptr && move != nullptr && move->locked;

    std::vector<int> places (before != nullptr ? before->joints.size () : 0, -1);
    const bool sheet = !puppet.hints.empty ();
    // a puppet sheet's root stays the root (WE keeps its bone id)
    const int oldRoot = sheet && before != nullptr && !before->parents.empty () && before->parents.front () < 0
	    && at (before->placed, 0, Settings::Placed {}).source == 0
	? 0
	: -1;

    for (const auto& bone : puppet.bones) {
	int old = before != nullptr ? jointOf (*before, bone.source) : -1;

	if (old < 0 && bone.parent < 0 && &bone == &puppet.bones.front ()) {
	    old = oldRoot;
	}

	if (old >= 0) {
	    places[static_cast<size_t> (old)] = static_cast<int> (made.joints.size ());
	}

	made.joints.emplace_back (bone.x, bone.y);
	made.parents.push_back (bone.parent);
	made.names.push_back (bone.name);
	made.placed.push_back ({ bone.shift, bone.priority, bone.source, bone.priorityOffset });
	addJoint (made, old >= 0 ? before : nullptr, old >= 0 ? static_cast<size_t> (old) : 0);
    }

    made.appearances = puppet.groups;

    for (const auto& hint : puppet.hints) {
	made.islandHints.push_back ({ { "bone", hint.bone }, { "x", hint.x }, { "y", hint.y } });
    }

    made.psd = puppet.ids;
    made.psd["file"] = file;

    if (before != nullptr) {
	keepOwnJoints (made, *before, places);
	renumberRules (made, places);
	made.motion = before->motion;

	if (keepsMesh (puppet, *before)) {
	    carryMesh (made, *before, SheetShift (before->psd, puppet.ids, true));
	} else if (lockedSheet) {
	    carryMesh (made, *before, grownSheet (*move));
	} else {
	    WallpaperEngine::Editor::PuppetMotion::dropShapes (made.motion);
	}

	WallpaperEngine::Editor::PuppetMotion::renumberJoints (made.motion, places);
    }

    if (made.joints.size () == puppet.bones.size () || sheet) {
	json source = WallpaperEngine::Editor::ObjectTemplates::skeletonPuppet (
	    made.joints, made.parents, made.subdivision, 0.0, 0
	);

	source["puppet"]["padding"] = std::clamp (made.padding, 0, 200);
	source["puppet"]["holes"] = made.holes;

	if (!made.appearances.empty ()) {
	    source["puppet"]["appearancegroups"] = made.appearances;
	}

	made.weights = WallpaperEngine::Editor::PsdPuppet::weights (
	    source, puppet,
	    sheet && before != nullptr ? carriedJoints (puppet, *before, places, oldRoot, move)
				       : std::vector<WallpaperEngine::Editor::AutoWeightCarry> {}
	);
    }

    if (lockedSheet) {
	if (before->weights.is_array () && !before->weights.empty ()) {
	    made.weights = carriedWeights (json::array (), *before, places, grownSheet (*move));
	}

	addLimbMeshes (made, puppet, move->added);
    }

    if (!sheet) {
	if (before != nullptr && before->weights.is_array () && before->psd.is_object ()
	    && before->psd.contains ("weightshash") && before->psd["weightshash"] != json (hashOf (before->weights))) {
	    if (const SheetShift shift (before->psd, puppet.ids, !made.mesh.empty ()); shift.known ()) {
		made.weights
		    = carriedWeights (made.weights.is_array () ? made.weights : json::array (), *before, places, shift);
		made.psd["weightshash"] = "painted";

		return made;
	    }
	}

	made.psd["weightshash"] = hashOf (made.weights);
    }

    return made;
}

bool keepsMesh (const Puppet& puppet, const Settings& before) {
    if (before.mesh.empty () || !before.psd.is_object () || !SheetShift (before.psd, puppet.ids, true).known ()) {
	return false;
    }

    const auto layers = [] (const json& psd) {
	std::set<std::string> out;

	for (const Part& part : partsOf (psd)) {
	    out.insert (part.layer);
	}

	return out;
    };

    return layers (before.psd) == layers (puppet.ids);
}

bool takeSource (const json& sheetSettings, const json& weights, Settings& settings) {
    const json sheet = objectOf (objectOf (sheetSettings, "editor"), "charactersheet");
    const json source = objectOf (sheet, "psdsource");
    json psd { { "groups", json::object () },
	       { "drawings", json::object () },
	       { "parts", json::object () },
	       { "sheet", { intField (sheet, "sheetwidth"), intField (sheet, "sheetheight") } } };

    if (source.empty () || listField (source, "joints").empty ()) {
	return false;
    }

    const std::string path = stringField (source, "source");

    psd["file"] = path.substr (path.find_last_of ("/\\") + 1);
    settings.placed.resize (settings.joints.size ());

    for (const json& joint : listField (source, "joints")) {
	const auto bone = std::ranges::find (settings.boneIds, intField (joint, "boneid", -1));

	if (bone != settings.boneIds.end ()
	    && static_cast<size_t> (bone - settings.boneIds.begin ()) < settings.placed.size ()) {
	    settings.placed[static_cast<size_t> (bone - settings.boneIds.begin ())].source
		= layerOf (joint, "id", "psd_joint_");
	}
    }

    std::map<std::string, json> bounds;

    for (const json& limb : listField (source, "limbs")) {
	for (const json& drawing : listField (limb, "variants")) {
	    bounds[stringField (drawing, "id")] = objectOf (drawing, "bounds");
	}

	const int group = intField (limb, "groupid");

	if (group <= 0) {
	    continue;
	}

	psd["groups"][std::to_string (intField (limb, "sourcegroupid"))] = group;

	for (const json& drawing : listField (limb, "variants")) {
	    if (const int id = intField (drawing, "appearanceid"); id > 0) {
		psd["drawings"][std::to_string (layerOf (drawing, "id", "psd_variant_"))] = id;
	    }
	}
    }

    for (const json& part : listField (sheet, "limbs")) {
	const std::string id = stringField (part, "id");
	const json from = objectOf (objectOf (part, "packing"), "source");
	const json to = objectOf (objectOf (part, "packing"), "destination");
	// the packed rectangle has a border around the painting
	const json own = bounds[id].empty () ? from : bounds[id];
	const int x = intField (own, "x"), y = intField (own, "y");

	psd["parts"][std::to_string (layerOf (part, "id", "psd_variant_"))]
	    = { x,
		y,
		intField (to, "x") + x - intField (from, "x"),
		intField (to, "y") + y - intField (from, "y"),
		intField (own, "width"),
		intField (own, "height") };
    }

    // the samples name positions in the list of joints here, so the hash is another one
    psd["weightshash"] = json (hashOf (weights)) == source.value ("weightshash", json ()) ? hashOf (settings.weights)
											  : std::string ("painted");
    settings.psd = std::move (psd);

    return true;
}

std::vector<std::string> changes (const Rig& rig, const Puppet& puppet, const Settings& before) {
    std::vector<std::string> lines;
    const auto nameOf = [&before] (int joint) {
	return joint >= 0 ? at (before.names, static_cast<size_t> (joint), std::string ()) : std::string ();
    };

    for (const auto& bone : puppet.bones) {
	const int old = jointOf (before, bone.source);

	if (old < 0) {
	    lines.push_back ("Bone added: " + bone.name);

	    continue;
	}

	if (nameOf (old) != bone.name) {
	    lines.push_back ("Bone renamed: " + nameOf (old) + " -> " + bone.name);
	}

	const int oldParent = at (before.parents, static_cast<size_t> (old), -1);
	const uint32_t above = oldParent >= 0 ? at (before.placed, static_cast<size_t> (oldParent), {}).source : 0;
	const uint32_t now = bone.parent >= 0 ? puppet.bones[static_cast<size_t> (bone.parent)].source : 0;

	if (above != now) {
	    lines.push_back ("Bone has another parent: " + bone.name);
	}

	const auto [x, y] = before.joints[static_cast<size_t> (old)];
	const auto& shift = before.placed[static_cast<size_t> (old)].shift;

	if (std::abs (x + shift[0] - bone.x - bone.shift[0]) > 0.5f
	    || std::abs (y + shift[1] - bone.y - bone.shift[1]) > 0.5f) {
	    lines.push_back ("Bone moved: " + bone.name);
	}
    }

    for (size_t i = 0; i < before.placed.size (); i++) {
	const uint32_t source = before.placed[i].source;

	if (source != 0
	    && std::ranges::find (puppet.bones, source, &WallpaperEngine::Editor::PsdPuppet::Bone::source)
		== puppet.bones.end ()) {
	    lines.push_back ("Bone removed: " + nameOf (static_cast<int> (i)));
	}
    }

    if (keepsMesh (puppet, before)) {
	lines.push_back ("The locked geometry moves with its artwork");
    } else if (!before.mesh.empty ()) {
	lines.push_back ("Geometry unlocked: the mesh, its blend shapes and expressions are made new");
    }

    const json known = before.psd.is_object () ? before.psd : json::object ();
    const json drawings = known.value ("drawings", json::object ());

    for (const auto& limb : rig.limbs) {
	for (const auto& one : limb.components) {
	    if (limb.appearances && !drawings.contains (std::to_string (one.id))) {
		lines.push_back ("Appearance added: " + one.name);
	    }
	}
    }

    const size_t kept = static_cast<size_t> (
	std::ranges::count_if (drawings.items ().begin (), drawings.items ().end (), [&] (const auto& one) {
	    return puppet.ids["drawings"].contains (one.key ());
	})
    );

    if (kept < drawings.size ()) {
	lines.push_back ("Appearances removed: " + std::to_string (drawings.size () - kept));
    }

    return lines;
}
}
