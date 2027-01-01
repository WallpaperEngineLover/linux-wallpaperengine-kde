#include "SheetPuppet.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace WallpaperEngine::Editor {
namespace {
    // the alpha of the sheet under a source point of a placement (`sub_1801A6690`)
    uint8_t alphaAt (const TextureImage& sheet, const SheetPlacement& p, double x, double y) {
	const double u = x - p.source.x, v = y - p.source.y;

	if (u < 0.0 || v < 0.0 || u >= p.source.width || v >= p.source.height) {
	    return 0;
	}

	const auto column = static_cast<size_t> (p.destination.x) + static_cast<size_t> (u);
	const auto row = static_cast<size_t> (p.destination.y) + static_cast<size_t> (v);

	return sheet.rgba[(row * static_cast<size_t> (sheet.width) + column) * 4 + 3];
    }
}

std::optional<std::array<float, 2>> SheetMove::moved (const std::string& limb, float x, float y) const {
    const auto found = limbs.find (limb);

    if (found == limbs.end ()) {
	return std::array<float, 2> { x, y };
    }

    const auto& [from, to] = found->second;
    const float dx = x - oldCorner[0], dy = oldCorner[1] - y;
    const auto edge = static_cast<float> (margin);

    if (static_cast<float> (from.x) - edge > dx || dx > static_cast<float> (from.width + from.x) + edge
	|| static_cast<float> (from.y) - edge > dy || dy > static_cast<float> (from.height + from.y) + edge) {
	return std::nullopt;
    }

    return std::array<float, 2> {
	(dx - static_cast<float> (from.x)) / static_cast<float> (from.width) * static_cast<float> (to.width)
	    + (static_cast<float> (to.x) + newCorner[0]),
	(newCorner[1] - static_cast<float> (to.y))
	    - (dy - static_cast<float> (from.y)) / static_cast<float> (from.height) * static_cast<float> (to.height)
    };
}

std::optional<PsdPuppet::Puppet::JointBlend> sheetJoint (
    const TextureImage& sheet, const SheetPlacement& child, const SheetPlacement& parent, std::array<float, 2> pivot,
    int sourceWidth, int sourceHeight, std::array<float, 2> origin, int padding, bool background
) {
    constexpr float Tiny = 1.1920929e-07f;
    const float px = pivot[0], py = pivot[1];
    const uint8_t atPivot = alphaAt (sheet, child, std::floor (px), std::floor (py));
    const int x0 = std::max (child.source.x, parent.source.x), y0 = std::max (child.source.y, parent.source.y);
    const int x1 = std::min (child.source.x + child.source.width, parent.source.x + parent.source.width);
    const int y1 = std::min (child.source.y + child.source.height, parent.source.y + parent.source.height);

    if (x0 >= x1 || y0 >= y1) {
	return std::nullopt;
    }

    std::vector<std::pair<int, int>> seam;

    for (int y = y0; y < y1; y++) {
	for (int x = x0; x < x1; x++) {
	    if (alphaAt (sheet, child, x, y) <= 8 || alphaAt (sheet, parent, x, y) <= 8) {
		continue;
	    }

	    bool edge = false;

	    for (int dy = -1; dy <= 1 && !edge; dy++) {
		for (int dx = -1; dx <= 1 && !edge; dx++) {
		    if (dx == 0 && dy == 0) {
			continue;
		    }

		    const uint8_t c = alphaAt (sheet, child, x + dx, y + dy);
		    const uint8_t p = alphaAt (sheet, parent, x + dx, y + dy);

		    edge = background ? (c > 8 && p <= 8) : (p > 8 && c <= 8);
		}
	    }

	    if (edge) {
		seam.emplace_back (x, y);
	    }
	}
    }

    if (seam.empty ()) {
	return std::nullopt;
    }

    const auto distanceOf = [px, py] (const std::pair<int, int>& at) {
	const float dy = (static_cast<float> (at.second) + 0.5f) - py;
	const float dx = (static_cast<float> (at.first) + 0.5f) - px;

	return std::sqrt (dy * dy + dx * dx);
    };
    float nearest = 3.4028235e38f;
    std::pair<int, int> start = seam.front ();

    for (const auto& at : seam) {
	const float d = distanceOf (at);

	if (nearest > d) {
	    nearest = d;
	    start = at;
	}
    }

    const float fraction = static_cast<float> (std::min (sourceWidth, sourceHeight)) * 0.029999999f;
    const float reach = std::max (3.0f, fraction);
    const bool limited = !background || atPivot <= 8;
    const int gridWidth = x1 - x0;
    std::vector<uint8_t> grid (static_cast<size_t> (gridWidth) * static_cast<size_t> (y1 - y0), 0);
    const auto cell = [&] (int x, int y) -> uint8_t& {
	return grid[static_cast<size_t> (y - y0) * static_cast<size_t> (gridWidth) + static_cast<size_t> (x - x0)];
    };

    for (const auto& at : seam) {
	if (!limited || !(reach + nearest < distanceOf (at))) {
	    cell (at.first, at.second) = 1;
	}
    }

    std::vector<std::pair<int, int>> stack { start }, piece;

    cell (start.first, start.second) = 2;

    while (!stack.empty ()) {
	const auto at = stack.back ();

	stack.pop_back ();
	piece.push_back (at);

	for (int dy = -1; dy <= 1; dy++) {
	    for (int dx = -1; dx <= 1; dx++) {
		const int x = at.first + dx, y = at.second + dy;

		if ((dx != 0 || dy != 0) && x >= x0 && y >= y0 && x < x1 && y < y1 && cell (x, y) == 1) {
		    cell (x, y) = 2;
		    stack.emplace_back (x, y);
		}
	    }
	}
    }

    PsdPuppet::Puppet::JointBlend joint;
    const float band = static_cast<float> (std::max (padding, 0)) + 2.0f;
    const float most = std::max (fraction, band) <= 3.0f ? 3.0f : std::max (fraction, band);
    const float side = std::max (band * 0.5f, 1.0f);
    const float diagonal = std::sqrt (
	static_cast<float> (child.source.height) * static_cast<float> (child.source.height)
	+ static_cast<float> (child.source.width) * static_cast<float> (child.source.width)
    );

    joint.x = static_cast<float> (child.destination.x) + origin[0] + px - static_cast<float> (child.source.x);
    joint.y = origin[1] - static_cast<float> (child.destination.y) - py + static_cast<float> (child.source.y);
    joint.outside = atPivot <= 8;

    for (const auto& at : piece) {
	const float ry = (static_cast<float> (at.second) + 0.5f) - py;
	const float rx = (static_cast<float> (at.first) + 0.5f) - px;
	const float r = std::sqrt (ry * ry + rx * rx);

	if (r <= Tiny) {
	    continue;
	}

	const float dirY = ry / r, dirX = rx / r;
	PsdPuppet::Puppet::JointBlend::Segment s;

	s.dx = dirX;
	s.dy = -dirY;
	s.start = -band;
	s.low = r * 0.5f;
	s.mid = r;
	s.midWeight = 0.9f;
	s.width = 1.0f;

	if (atPivot > 8) {
	    float inside = r;
	    int misses = 0;

	    for (float t = r + 0.5f; r + diagonal >= t;) {
		const float next = t + 0.5f;

		if (next <= t) {
		    break;
		}

		const uint8_t a = alphaAt (sheet, child, std::floor (dirX * t + px), std::floor (dirY * t + py));

		if (a <= 8) {
		    if (misses + 1 >= 2) {
			break;
		    }

		    misses++;
		} else {
		    inside = t;
		}

		t = next;
	    }

	    const float half = (inside + band - r) * 0.5f;

	    s.end = inside + band;
	    s.high = r + std::max (1.0f, std::min (std::max (1.0f, half), r * 0.1f));
	    s.spread = side;
	} else {
	    s.high = r + most;
	    s.end = r + most;
	    s.spread = band * 10.0f > side ? band * 10.0f : side;
	}

	joint.segments.push_back (s);
    }

    if (joint.segments.empty ()) {
	return std::nullopt;
    }

    return joint;
}

std::optional<uint32_t> sheetLimbNumber (const std::string& id) {
    // `limb_<n>`: what this editor named limbs before it took WE's names
    for (const std::string prefix : { "sheet_limb_", "limb_" }) {
	if (id.starts_with (prefix)) {
	    try {
		return static_cast<uint32_t> (std::stoul (id.substr (prefix.size ())));
	    } catch (const std::exception&) {
		return std::nullopt;
	    }
	}
    }

    return std::nullopt;
}

std::optional<PsdPuppet::Puppet> sheetPuppet (
    const std::vector<SheetLimb>& limbs, const CharacterSheet& sheet, int sourceWidth, int sourceHeight,
    std::string* error, int padding
) {
    const int width = sheet.image.width, height = sheet.image.height;

    if (width <= 0 || height <= 0 || sourceWidth <= 0 || sourceHeight <= 0) {
	fail (error, "Invalid character sheet dimensions.");

	return std::nullopt;
    }

    std::map<std::string, size_t> limbOf;

    for (size_t i = 0; i < limbs.size (); i++) {
	if (limbs[i].id.empty () || limbOf.count (limbs[i].id) != 0) {
	    fail (error, "Invalid character sheet limb IDs.");

	    return std::nullopt;
	}

	limbOf[limbs[i].id] = i;
    }

    if (limbs.empty () || limbs.front ().id != "sheet_body") {
	fail (error, "The character sheet body root is missing.");

	return std::nullopt;
    }

    if (!limbs.front ().parent.empty () || limbs.front ().background) {
	fail (error, "The character sheet body has an invalid parent.");

	return std::nullopt;
    }

    for (size_t i = 1; i < limbs.size (); i++) {
	if (limbs[i].parent.empty ()) {
	    fail (error, "The character sheet limb hierarchy has an additional root.");

	    return std::nullopt;
	}

	std::set<std::string> seen { limbs[i].id };

	for (std::string at = limbs[i].parent; !at.empty ();) {
	    const auto found = limbOf.find (at);

	    if (found == limbOf.end ()) {
		fail (error, "The character sheet limb hierarchy has a missing parent.");

		return std::nullopt;
	    }

	    if (!seen.insert (at).second) {
		fail (error, "The character sheet limb hierarchy contains a cycle.");

		return std::nullopt;
	    }

	    at = limbs[found->second].parent;
	}
    }

    std::map<std::string, const SheetPlacement*> placementOf;

    for (const auto& p : sheet.placements) {
	placementOf[p.id] = &p;
    }

    const auto sheetPoint = [&] (float u, float v) {
	return std::array<float, 2> { static_cast<float> (width) * u + static_cast<float> (width) * -0.5f,
				      static_cast<float> (height) * 0.5f - static_cast<float> (height) * v };
    };
    const auto sourcePoint = [&] (float u, float v) {
	return std::array<float, 2> {
	    static_cast<float> (sourceWidth) * u - static_cast<float> (sourceWidth) * 0.5f,
	    static_cast<float> (sourceHeight) * 0.5f - static_cast<float> (sourceHeight) * v,
	};
    };

    const auto body = placementOf.find ("sheet_body");

    if (body == placementOf.end () || !body->second->anchor) {
	fail (error, "The character sheet body does not contain an opaque root location.");

	return std::nullopt;
    }

    PsdPuppet::Puppet puppet;

    puppet.sheet = sheet.image;
    puppet.owner.assign (static_cast<size_t> (width) * static_cast<size_t> (height), 0);

    const auto& anchor = *body->second->anchor;
    const auto rootSheet = sheetPoint (anchor[2], anchor[3]);
    const auto rootSource = sourcePoint (anchor[0], anchor[1]);
    PsdPuppet::Bone root;

    root.source = 0;
    root.name = limbs.front ().name.empty () ? std::string ("Body") : limbs.front ().name;
    root.x = rootSheet[0];
    root.y = rootSheet[1];
    root.shift = { rootSource[0] - rootSheet[0], rootSource[1] - rootSheet[1] };
    puppet.bones.push_back (root);

    // the bone of every limb: its own, else the nearest one above it
    std::vector<int> boneOf (limbs.size (), 0);

    for (size_t i = 1; i < limbs.size (); i++) {
	const SheetLimb& limb = limbs[i];
	const size_t parent = limbOf.at (limb.parent);
	const int parentBone = boneOf[parent];

	if (!limb.pivot) {
	    boneOf[i] = parentBone;

	    continue;
	}

	const auto placed = placementOf.find (limb.id);

	if (placed == placementOf.end () || !placed->second->pivot) {
	    fail (error, "Missing character sheet pivot placement.");

	    return std::nullopt;
	}

	const auto at = sheetPoint ((*placed->second->pivot)[0], (*placed->second->pivot)[1]);
	const auto from = sourcePoint ((*limb.pivot)[0], (*limb.pivot)[1]);
	PsdPuppet::Bone bone;

	// the number of `sheet_limb_<n>` stays with the limb, so an update keeps the bone's animations
	bone.source = sheetLimbNumber (limb.id).value_or (static_cast<uint32_t> (i));

	bone.name = limb.name.empty () ? limb.id : limb.name;
	bone.parent = parentBone;
	bone.x = at[0];
	bone.y = at[1];
	bone.shift = { from[0] - at[0], from[1] - at[1] };

	// WE leaves `priority` at 0, so a bone is drawn by its place in the list (rank * 100) plus the offsets up its
	// chain; a background limb's offset puts it 100 under its parent (`sub_18029A330` with `sub_180190D80`)
	if (limb.background) {
	    bone.priorityOffset = (parentBone - static_cast<int> (puppet.bones.size ()) - 1) * 100;
	}

	boneOf[i] = static_cast<int> (puppet.bones.size ());
	puppet.bones.push_back (bone);
    }

    // `weightislandhints` (`sub_1801D8780`): every bone takes the island at its limb's anchor, the root the body's
    puppet.hints.push_back ({ 0, rootSheet[0], rootSheet[1] });

    for (size_t i = 1; i < limbs.size (); i++) {
	if (!limbs[i].pivot) {
	    continue;
	}

	const auto placed = placementOf.find (limbs[i].id);

	if (placed != placementOf.end () && placed->second->anchor) {
	    const auto& a = *placed->second->anchor;
	    const auto at = sheetPoint (a[2], a[3]);

	    puppet.hints.push_back ({ static_cast<size_t> (boneOf[i]), at[0], at[1] });
	}
    }

    // smooth joint weights (`sub_1801D8780`): every limb with its own bone and the setting on, against the limb above
    // it, the parent bone being the bone that limb moves with
    for (size_t i = 1; i < limbs.size (); i++) {
	const SheetLimb& limb = limbs[i];

	if (!limb.pivot || !limb.smoothJointWeights) {
	    continue;
	}

	const size_t parentLimb = limbOf.at (limb.parent);
	const int parentBone = boneOf[parentLimb];
	const auto own = placementOf.find (limb.id);
	const auto above = placementOf.find (limbs[parentLimb].id);

	if (parentBone == boneOf[i] || own == placementOf.end () || above == placementOf.end ()) {
	    continue;
	}

	auto joint = sheetJoint (
	    sheet.image, *own->second, *above->second,
	    { (*limb.pivot)[0] * static_cast<float> (sourceWidth),
	      (*limb.pivot)[1] * static_cast<float> (sourceHeight) },
	    sourceWidth, sourceHeight, { static_cast<float> (width) * -0.5f, static_cast<float> (height) * 0.5f },
	    padding, limb.background
	);

	if (joint) {
	    joint->parent = static_cast<size_t> (parentBone);
	    joint->child = static_cast<size_t> (boneOf[i]);
	    puppet.joints.push_back (std::move (*joint));
	}
    }

    // a skeleton has two bones at least
    if (puppet.bones.size () == 1) {
	PsdPuppet::Bone tip = puppet.bones.front ();

	tip.source = 0x7FFFFFFF;
	tip.parent = 0;
	tip.name += " tip";
	puppet.bones.push_back (tip);
    }

    std::map<int, uint16_t> ownerOfBone;

    for (const auto& p : sheet.placements) {
	const auto found = limbOf.find (p.id);
	// a parent's picture is what is left of it after its limbs were cut: it moves with the parent
	const int bone = found != limbOf.end () ? boneOf[found->second] : 0;
	auto [entry, fresh] = ownerOfBone.emplace (bone, static_cast<uint16_t> (puppet.owners.size () + 1));

	if (fresh) {
	    puppet.owners.push_back ({ static_cast<size_t> (bone) });
	}

	for (int y = p.destination.y; y < p.destination.y + p.destination.height; y++) {
	    for (int x = p.destination.x; x < p.destination.x + p.destination.width; x++) {
		if (puppet.sheet.rgba[puppet.at (x, y) * 4 + 3] != 0) {
		    puppet.owner[puppet.at (x, y)] = entry->second;
		}
	    }
	}
    }

    PsdPuppet::spreadOwners (puppet, std::max (1, sheet.border), false);

    return puppet;
}
}
