#include "ModelCompiler.h"

#include "ByteOut.h"
#include "FbxTree.h"
#include "ModelParts.h"
#include "PathSafety.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <glm/gtc/constants.hpp>
#include <limits>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <strings.h>
#include <tuple>

namespace WallpaperEngine::Editor {
namespace {
    struct Corner {
	int position = -1;
	int texture = -1;
	int normal = -1;
	// the second texture coordinate set (an FBX with two UV layers, written as the fourth number of a corner), only
	// the importer's join looks at it
	int texture2 = -1;
	// the file's tangent and bitangent of the corner (`vtan` / `vbit` lines, an FBX with tangent layers; fifth and
	// sixth number of a corner)
	int tangent = -1;
	int bitangent = -1;
	int color = -1;

	bool operator< (const Corner& other) const {
	    return std::tie (position, texture, normal, texture2, tangent, bitangent, color) < std::tie (
		       other.position, other.texture, other.normal, other.texture2, other.tangent, other.bitangent,
		       other.color
		   );
	}
    };

    int resolve (long index, size_t count) {
	if (index > 0) {
	    return static_cast<int> (index - 1);
	}

	if (index < 0) {
	    return static_cast<int> (static_cast<long> (count) + index);
	}

	return -1;
    }

    struct ListSizes {
	size_t positions = 0, textures = 0, normals = 0, textures2 = 0, tangents = 0, colors = 0;
    };

    long indexOf (const std::string& text) {
	char* end = nullptr;
	const long index = std::strtol (text.c_str (), &end, 10);

	if (end == text.c_str ()) {
	    throw std::runtime_error ("a face with an invalid index");
	}

	return index;
    }

    Corner corner (const std::string& token, const ListSizes& sizes) {
	Corner out;
	std::string parts[7];
	size_t part = 0;
	const auto [positions, textures, normals, textures2, tangents, colors] = sizes;

	for (const char c : token) {
	    if (c == '/') {
		if (++part > 6) {
		    break;
		}
	    } else {
		parts[part] += c;
	    }
	}

	out.position = parts[0].empty () ? -1 : resolve (indexOf (parts[0]), positions);
	out.texture = parts[1].empty () ? -1 : resolve (indexOf (parts[1]), textures);
	out.normal = parts[2].empty () ? -1 : resolve (indexOf (parts[2]), normals);
	out.texture2 = parts[3].empty () ? -1 : resolve (indexOf (parts[3]), textures2);
	out.tangent = parts[4].empty () ? -1 : resolve (indexOf (parts[4]), tangents);
	out.bitangent = parts[5].empty () ? -1 : resolve (indexOf (parts[5]), tangents);
	out.color = parts[6].empty () ? -1 : resolve (indexOf (parts[6]), colors);

	return out;
    }

    // a corner needs its vertex, what else the file does not have is left out
    void keepWithin (Corner& one, const ListSizes& sizes) {
	if (one.position < 0 || static_cast<size_t> (one.position) >= sizes.positions) {
	    throw std::runtime_error ("a face names a vertex the file does not have");
	}

	for (const auto& [index, count] :
	     { std::pair { &one.texture, sizes.textures }, std::pair { &one.normal, sizes.normals },
	       std::pair { &one.texture2, sizes.textures2 }, std::pair { &one.tangent, sizes.tangents },
	       std::pair { &one.bitangent, sizes.tangents }, std::pair { &one.color, sizes.colors } }) {
	    if (*index < 0 || static_cast<size_t> (*index) >= count) { //-V503
		*index = -1;
	    }
	}
    }

    void normalize3 (float* v) {
	const float length = std::sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (length > 1e-12f) {
	    v[0] /= length;
	    v[1] /= length;
	    v[2] /= length;
	}
    }

    // a material of a library as assimp's obj importer keeps it. It tells the lines apart by their first letters: "kd"
    // and "map_KD" count, "Map_Kd" does not
    class LibraryMaterial {
    public:
	ObjMaterial shown;

	void read (const std::string& line) {
	    const auto letter = [&line] (size_t at) { return at < line.size () ? line[at] : '\0'; };
	    const auto oneOf = [] (const char* letters, char c) { return c != '\0' && std::strchr (letters, c); };
	    const char first = letter (0), second = letter (1);

	    if (oneOf ("Kk", first)) {
		if (oneOf ("adse", second)) {
		    readNumbers (std::string ("K") + second, line.substr (2), 3);
		}
	    } else if (first == 'T' && second == 'f') {
		readNumbers ("Tf", line.substr (2), 3);
	    } else if (first == 'T' && second == 'r') {
		m_values["d"] = text (1.0f - numbers (line.substr (2), 1)[0]);
	    } else if (first == 'd' && !line.starts_with ("disp")) {
		readNumbers ("d", line.substr (1), 1);
	    } else if (oneOf ("Nn", first) && oneOf ("si", second)) {
		readNumbers (std::string ("N") + second, line.substr (2), 1);
	    } else if (line.starts_with ("Pcr")) {
		readNumbers ("Pcr", line.substr (3), 1); //-V666
	    } else if (first == 'P' && oneOf ("rmcs", second)) {
		readNumbers (std::string ("P") + second, line.substr (2), second == 's' ? 3 : 1);
	    } else if (first == 'a') {
		readNumbers ("a", line.substr (1), 1);
	    } else if (first == 'i') {
		std::istringstream words (line);
		std::string key;
		int model = 0;

		words >> key >> model;
		m_values["illum"] = std::to_string (model);
	    } else if (oneOf ("mbd", first) || (oneOf ("Nn", first) && second == 'o')) {
		readTexture (line);
	    }
	}

	// what the compiler compares: it makes one of the materials that are alike in it, the name counts only without
	// a diffuse or opacity texture
	[[nodiscard]] std::string content (const std::string& name) const {
	    const bool bumped = m_textures.contains ("map_bump") || m_textures.contains ("norm");
	    std::string out
		= m_textures.contains ("map_kd") || m_textures.contains ("map_d") ? std::string () : name + '\n';

	    for (const auto* list : { &m_values, &m_textures }) {
		for (const auto& [key, value] : *list) {
		    out += key + ' ' + value + '\n';
		}
	    }

	    return bumped && m_bump != 1.0f ? out + text (m_bump) : out;
	}

    private:
	std::map<std::string, std::string> m_values {
	    { "Ka", "0 0 0" }, { "Kd", text (0.6f) + ' ' + text (0.6f) + ' ' + text (0.6f) },
	    { "Ks", "0 0 0" }, { "Ke", "0 0 0" },
	    { "Tf", "1 1 1" }, { "d", "1" },
	    { "Ns", "0" },     { "Ni", "1" },
	    { "illum", "1" },  { "a", "0" }
	};
	std::map<std::string, std::string> m_textures;
	float m_bump = 1.0f;

	static std::string text (float value) {
	    char buffer[32];

	    std::snprintf (buffer, sizeof (buffer), "%.9g", static_cast<double> (value));

	    return buffer;
	}

	static std::array<float, 3> numbers (const std::string& rest, size_t count) {
	    std::istringstream words (rest);
	    std::array<float, 3> values { 0.0f, 0.0f, 0.0f };

	    for (size_t i = 0; i < count; i++) {
		if (std::string word; words >> word) {
		    values[i] = Fbx::fastAtof (word.c_str ());
		}
	    }

	    return values;
	}

	void readNumbers (const std::string& key, const std::string& rest, size_t count) {
	    const auto values = numbers (rest, count);

	    m_values[key] = text (values[0]) + (count > 1 ? ' ' + text (values[1]) + ' ' + text (values[2]) : "");

	    if (key == "Kd") {
		shown.diffuse = values;
	    }
	}

	using Prefixes = std::vector<std::pair<const char*, const char*>>;

	static const char* slotOf (const Prefixes& prefixes, const std::string& word) {
	    const auto known = std::ranges::find_if (prefixes, [&word] (const auto& prefix) {
		return strncasecmp (word.c_str (), prefix.first, std::strlen (prefix.first)) == 0;
	    });

	    return known != prefixes.end () ? known->second : nullptr;
	}

	// options and their values, then the file (a name may have spaces)
	void readTexture (const std::string& line) {
	    static const Prefixes KEYS { { "map_kd", "map_kd" },       { "map_ka", "map_ka" },
					 { "map_ks", "map_ks" },       { "map_disp", "disp" },
					 { "disp", "disp" },           { "map_d", "map_d" },
					 { "map_emissive", "map_ke" }, { "map_ke", "map_ke" },
					 { "map_bump", "map_bump" },   { "bump", "map_bump" },
					 { "map_kn", "norm" },         { "norm", "norm" },
					 { "map_ns", "map_ns" },       { "map_pr", "map_pr" },
					 { "map_pm", "map_pm" },       { "map_ps", "map_ps" } };
	    static const Prefixes REFLECTIONS { { "cube_top", "refl" },    { "cube_bottom", "refl1" },
						{ "cube_front", "refl2" }, { "cube_back", "refl3" },
						{ "cube_left", "refl4" },  { "cube_right", "refl5" },
						{ "sphere", "refl" } };
	    static const std::vector<std::pair<const char*, int>> OPTIONS {
		{ "-clamp", 1 },  { "-type", 1 },    { "-bm", 1 }, { "-blendu", 1 }, { "-blendv", 1 }, { "-boost", 1 },
		{ "-texres", 1 }, { "-imfchan", 1 }, { "-mm", 2 }, { "-o", 3 },      { "-s", 3 },      { "-t", 3 }
	    };
	    std::istringstream words (line);
	    std::string word, file;

	    words >> word;

	    const char* slot = slotOf (KEYS, word);
	    bool clamp = false;

	    if (slot == nullptr) {
		return;
	    }

	    while ((words >> std::ws).peek () == '-') {
		words >> word;

		const auto option = std::ranges::find_if (OPTIONS, [&word] (const auto& known) {
		    return strncasecmp (word.c_str (), known.first, std::strlen (known.first)) == 0;
		});
		std::string value;

		if (option == OPTIONS.end ()) {
		    continue;
		}

		for (int i = 0; i < option->second; i++) {
		    words >> value;
		}

		if (option == OPTIONS.begin ()) {
		    clamp = clamp || strncasecmp (value.c_str (), "on", 2) == 0;
		} else if (option == OPTIONS.begin () + 1) {
		    const char* side = slotOf (REFLECTIONS, value);

		    slot = side != nullptr ? side : slot;
		} else if (option == OPTIONS.begin () + 2) {
		    m_bump = Fbx::fastAtof (value.c_str ());
		}
	    }

	    std::getline (words, file);
	    file.resize (file.find_last_not_of (" \t") + 1);

	    // one without a file takes the one before away
	    if (file.empty ()) {
		m_textures.erase (slot);
	    } else {
		m_textures[slot] = file + (clamp && std::string_view (slot) != "map_ke" ? "\nclamp" : "");
	    }

	    if (std::string_view (slot) == "map_kd") {
		shown.texture = file;
	    }
	}
    };

    void parseMaterials (
	const std::string& text, std::vector<std::string>& order, std::map<std::string, LibraryMaterial>& materials
    ) {
	LibraryMaterial* current = nullptr;

	for (size_t at = 0; at < text.size ();) {
	    const size_t end = std::min (text.find_first_of ("\r\n", at), text.size ());
	    // spaces before the very first line hide it
	    const size_t start = at == 0 ? 0 : std::min (text.find_first_not_of (" \t", at), end);
	    const std::string line = text.substr (start, end - start);

	    at = end + 1;

	    if (line.starts_with ("ne") || line.starts_with ("Ne")) {
		const size_t space = std::min (line.find_first_of (" \t"), line.size ());
		const size_t first = std::min (line.find_first_not_of (" \t", space), line.size ());

		order.push_back (line.substr (first, line.find_last_not_of (" \t") + 1 - first));
		current = &materials[order.back ()];
	    } else if (current != nullptr) {
		current->read (line);
	    }
	}
    }

    // the compiler multiplies by the reciprocal length (one ulp from a division now and then)
    void normalize3r (float* v) {
	const float length = std::sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (length > 1e-12f) {
	    const float inverse = 1.0f / length;

	    v[0] *= inverse;
	    v[1] *= inverse;
	    v[2] *= inverse;
	}
    }

    // MSVC's std::sort (_Sort_unchecked: introsort with a median of three or a ninther, a three way partition and an
    // insertion sort for 32 elements or fewer), because Assimp's SpatialSort sorts positions with it and equal
    // distances come out in the order it leaves them in, which decides in what order the tangents of the corners at one
    // place are summed
    template <class T, class Less>
    void msvcInsertionSort (std::vector<T>& v, ptrdiff_t first, ptrdiff_t last, const Less& less) {
	for (ptrdiff_t next = first + 1; next < last; next++) {
	    T value = v[static_cast<size_t> (next)];
	    ptrdiff_t mid = next;

	    if (less (value, v[static_cast<size_t> (first)])) {
		for (ptrdiff_t i = next; i > first; i--) {
		    v[static_cast<size_t> (i)] = v[static_cast<size_t> (i - 1)];
		}

		v[static_cast<size_t> (first)] = value;
		continue;
	    }

	    for (ptrdiff_t prev = mid; less (value, v[static_cast<size_t> (--prev)]);) {
		v[static_cast<size_t> (mid)] = v[static_cast<size_t> (prev)];
		mid = prev;
	    }

	    v[static_cast<size_t> (mid)] = value;
	}
    }

    template <class T, class Less>
    void msvcMedian3 (std::vector<T>& v, ptrdiff_t first, ptrdiff_t mid, ptrdiff_t last, const Less& less) {
	if (less (v[static_cast<size_t> (mid)], v[static_cast<size_t> (first)])) {
	    std::swap (v[static_cast<size_t> (mid)], v[static_cast<size_t> (first)]);
	}

	if (less (v[static_cast<size_t> (last)], v[static_cast<size_t> (mid)])) {
	    std::swap (v[static_cast<size_t> (last)], v[static_cast<size_t> (mid)]);

	    if (less (v[static_cast<size_t> (mid)], v[static_cast<size_t> (first)])) {
		std::swap (v[static_cast<size_t> (mid)], v[static_cast<size_t> (first)]);
	    }
	}
    }

    template <class T, class Less>
    void msvcGuessMedian (std::vector<T>& v, ptrdiff_t first, ptrdiff_t last, const Less& less) {
	const ptrdiff_t count = last - first;
	const ptrdiff_t mid = first + (count >> 1);

	// _Guess_median_unchecked counts up to the last element, not past it
	if (count - 1 > 40) {
	    const ptrdiff_t step = count >> 3;
	    const ptrdiff_t twoStep = step << 1;

	    msvcMedian3 (v, first, first + step, first + twoStep, less);
	    msvcMedian3 (v, mid - step, mid, mid + step, less);
	    msvcMedian3 (v, last - 1 - twoStep, last - 1 - step, last - 1, less);
	    msvcMedian3 (v, first + step, mid, last - 1 - step, less);
	} else {
	    msvcMedian3 (v, first, mid, last - 1, less);
	}
    }

    struct MsvcPivotRun {
	ptrdiff_t first = 0;
	ptrdiff_t second = 0;
    };

    template <class T, class Less>
    MsvcPivotRun msvcPartition (std::vector<T>& v, ptrdiff_t first, ptrdiff_t last, const Less& less) {
	const auto at = [&v] (ptrdiff_t i) -> T& { return v[static_cast<size_t> (i)]; };

	ptrdiff_t pfirst = first + ((last - first) >> 1);
	ptrdiff_t plast = pfirst + 1;

	while (first < pfirst && !less (at (pfirst - 1), at (pfirst)) && !less (at (pfirst), at (pfirst - 1))) {
	    --pfirst;
	}

	while (plast < last && !less (at (plast), at (pfirst)) && !less (at (pfirst), at (plast))) {
	    ++plast;
	}

	ptrdiff_t gfirst = plast;
	ptrdiff_t glast = pfirst;

	for (;;) {
	    for (; gfirst < last; ++gfirst) {
		if (less (at (pfirst), at (gfirst))) {
		    continue;
		}

		if (less (at (gfirst), at (pfirst))) {
		    break;
		}

		if (plast != gfirst) {
		    std::swap (at (plast), at (gfirst));
		}

		++plast;
	    }

	    for (; first < glast; --glast) {
		if (less (at (glast - 1), at (pfirst))) {
		    continue;
		}

		if (less (at (pfirst), at (glast - 1))) {
		    break;
		}

		if (--pfirst != glast - 1) {
		    std::swap (at (pfirst), at (glast - 1));
		}
	    }

	    if (glast == first && gfirst == last) {
		return { pfirst, plast };
	    }

	    if (glast == first) {
		if (plast != gfirst) {
		    std::swap (at (pfirst), at (plast));
		}

		++plast;
		std::swap (at (pfirst), at (gfirst));
		++pfirst;
		++gfirst;
	    } else if (gfirst == last) {
		if (--glast != --pfirst) {
		    std::swap (at (glast), at (pfirst));
		}

		std::swap (at (pfirst), at (--plast));
	    } else {
		std::swap (at (gfirst), at (glast - 1));
		++gfirst;
		--glast;
	    }
	}
    }

    template <class T, class Less>
    void msvcSortRange (std::vector<T>& v, ptrdiff_t first, ptrdiff_t last, ptrdiff_t ideal, const Less& less) {
	for (;;) {
	    if (last - first <= 32) {
		msvcInsertionSort (v, first, last, less);

		return;
	    }

	    if (ideal <= 0) {
		std::make_heap (v.begin () + first, v.begin () + last, less);
		std::sort_heap (v.begin () + first, v.begin () + last, less);

		return;
	    }

	    msvcGuessMedian (v, first, last, less);

	    const MsvcPivotRun run = msvcPartition (v, first, last, less);

	    ideal = (ideal >> 1) + (ideal >> 2);

	    if (run.first - first < last - run.second) {
		msvcSortRange (v, first, run.first, ideal, less);
		first = run.second;
	    } else {
		msvcSortRange (v, run.second, last, ideal, less);
		last = run.first;
	    }
	}
    }

    template <class T, class Less> void msvcStdSort (std::vector<T>& v, const Less& less) {
	msvcSortRange (v, 0, static_cast<ptrdiff_t> (v.size ()), static_cast<ptrdiff_t> (v.size ()), less);
    }

    float dotOf (const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

    bool isSpecial (const std::array<float, 3>& v) {
	return !std::isfinite (v[0]) || !std::isfinite (v[1]) || !std::isfinite (v[2]);
    }

    void normalizeSafely (std::array<float, 3>& v) {
	const float length = std::sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (length > 0.0f) {
	    const float inverse = 1.0f / length;

	    v = { v[0] * inverse, v[1] * inverse, v[2] * inverse };
	}
    }

    // Assimp's SpatialSort over a mesh's vertices, with the radius of its ComputePositionEpsilon (1e-4 of the
    // diagonal); what it finds comes in the order of the distance to a plane, sums depend on it
    class PositionFinder {
    public:
	explicit PositionFinder (const ObjMesh& mesh) :
	    m_vertices (mesh.vertices), m_sorted (mesh.vertices.size () / 12) {
	    const size_t count = m_sorted.size ();
	    const float scale = 1.0f / static_cast<float> (count);
	    float low[3] = { 1e30f, 1e30f, 1e30f };
	    float high[3] = { -1e30f, -1e30f, -1e30f };

	    for (size_t v = 0; v < count; v++) {
		for (size_t axis = 0; axis < 3; axis++) {
		    low[axis] = std::min (low[axis], at (v)[axis]);
		    high[axis] = std::max (high[axis], at (v)[axis]);
		    m_centroid[axis] += scale * at (v)[axis];
		}
	    }

	    m_radius = std::sqrt (
			   (high[0] - low[0]) * (high[0] - low[0]) + (high[1] - low[1]) * (high[1] - low[1])
			   + (high[2] - low[2]) * (high[2] - low[2])
		       )
		* 1e-4f;

	    const float length
		= std::sqrt (m_plane[0] * m_plane[0] + m_plane[1] * m_plane[1] + m_plane[2] * m_plane[2]);

	    for (float& value : m_plane) {
		value = value / length;
	    }

	    for (size_t v = 0; v < count; v++) {
		m_sorted[v] = { distanceOf (v), static_cast<uint32_t> (v) };
	    }

	    msvcStdSort (m_sorted, [] (const Entry& a, const Entry& b) { return a.distance < b.distance; });
	}

	void around (size_t vertex, std::vector<uint32_t>& found) const {
	    const float* origin = at (vertex);
	    const float distance = distanceOf (vertex);
	    const float minDistance = distance - m_radius;
	    const float maxDistance = distance + m_radius;

	    found.clear ();

	    const auto first = std::lower_bound (
		m_sorted.begin (), m_sorted.end (), minDistance,
		[] (const Entry& entry, float value) { return entry.distance < value; }
	    );

	    for (auto it = first; it != m_sorted.end () && it->distance < maxDistance; ++it) {
		const float* place = at (it->index);
		const float d[3] = { place[0] - origin[0], place[1] - origin[1], place[2] - origin[2] };

		if (dotOf (d, d) < m_radius * m_radius) {
		    found.push_back (it->index);
		}
	    }
	}

    private:
	struct Entry {
	    float distance;
	    uint32_t index;
	};

	const std::vector<float>& m_vertices;
	std::vector<Entry> m_sorted;
	float m_centroid[3] = { 0.0f, 0.0f, 0.0f };
	float m_plane[3] = { 0.8523f, 0.34321f, 0.5736f };
	float m_radius = 0.0f;

	[[nodiscard]] const float* at (size_t vertex) const { return &m_vertices[vertex * 12]; }

	[[nodiscard]] float distanceOf (size_t vertex) const {
	    const float* place = at (vertex);
	    const float from[3] = { place[0] - m_centroid[0], place[1] - m_centroid[1], place[2] - m_centroid[2] };

	    return dotOf (from, m_plane);
	}
    };

    void cornerTangents (
	const ObjMesh& mesh, const std::vector<bool>& textured, std::vector<std::array<float, 3>>& tangents,
	std::vector<std::array<float, 3>>& bitangents
    ) {
	const auto at = [&mesh] (size_t vertex) { return &mesh.vertices[vertex * 12]; };

	for (size_t t = 0; t + 2 < mesh.indices.size (); t += 3) {
	    const uint32_t p0 = mesh.indices[t], p1 = mesh.indices[t + 1], p2 = mesh.indices[t + 2];

	    if (!textured[p0] || !textured[p1] || !textured[p2]) {
		continue;
	    }

	    const float* a = at (p0);
	    const float* b = at (p1);
	    const float* c = at (p2);
	    const float v[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	    const float w[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	    // the tangents come from the texture coordinates as the file has them: the compiler flips v after the
	    // importer made them (a v of 2.19e-8 is not the 1 the flipped one rounds to, and the tangent of a real
	    // model shows it)
	    float sx = b[10] - a[10], sy = mesh.rawV[p1] - mesh.rawV[p0];
	    float tx = c[10] - a[10], ty = mesh.rawV[p2] - mesh.rawV[p0];
	    const float correction = (tx * sy - ty * sx) < 0.0f ? -1.0f : 1.0f;

	    if (sx * ty == sy * tx) {
		sx = 0.0f;
		sy = 1.0f;
		tx = 1.0f;
		ty = 0.0f;
	    }

	    float tangent[3];
	    float bitangent[3];

	    for (size_t axis = 0; axis < 3; axis++) {
		tangent[axis] = (w[axis] * sy - v[axis] * ty) * correction;
		bitangent[axis] = (-w[axis] * sx + v[axis] * tx) * correction;
	    }

	    for (const uint32_t p : { p0, p1, p2 }) {
		const float* normal = at (p) + 3;
		const float tn = dotOf (tangent, normal);
		std::array<float, 3> local
		    = { tangent[0] - normal[0] * tn, tangent[1] - normal[1] * tn, tangent[2] - normal[2] * tn };

		const float bn = dotOf (bitangent, normal);
		const float bt = dotOf (bitangent, local.data ());
		std::array<float, 3> localBi
		    = { bitangent[0] - normal[0] * bn - local[0] * bt, bitangent[1] - normal[1] * bn - local[1] * bt,
			bitangent[2] - normal[2] * bn - local[2] * bt };

		normalizeSafely (local);
		normalizeSafely (localBi);

		const bool badTangent = isSpecial (local);
		const bool badBitangent = isSpecial (localBi);

		if (badTangent != badBitangent) {
		    if (badTangent) {
			local = { normal[1] * localBi[2] - normal[2] * localBi[1],
				  normal[2] * localBi[0] - normal[0] * localBi[2],
				  normal[0] * localBi[1] - normal[1] * localBi[0] };
			normalizeSafely (local);
		    } else {
			localBi = { local[1] * normal[2] - local[2] * normal[1],
				    local[2] * normal[0] - local[0] * normal[2],
				    local[0] * normal[1] - local[1] * normal[0] };
			normalizeSafely (localBi);
		    }
		}

		// the handedness is the one the flipped v has
		localBi = { -localBi[0], -localBi[1], -localBi[2] };

		tangents[p] = local;
		bitangents[p] = localBi;
	    }
	}
    }

    // Assimp 5.3.0 CalcTangentsProcess (resourcecompiler64 runs it with aiProcess_CalcTangentSpace on the verbose mesh,
    // a vertex for every corner): a tangent and bitangent for each corner of a face from the face's positions and
    // texture coordinates, projected into the plane of the corner's normal, then every corner is joined with the ones
    // at the same place (within 1e-4 of the mesh's diagonal) whose normal is the same (dot above 0.9999) and whose
    // tangent and bitangent lie within 45 degrees, and the sums are normalised. Vertices without texture coordinates
    // are left out
    void assimpTangents (
	const ObjMesh& mesh, const std::vector<bool>& textured, std::vector<std::array<float, 3>>& tangents,
	std::vector<std::array<float, 3>>& bitangents
    ) {
	const size_t count = mesh.vertices.size () / 12;
	const auto at = [&mesh] (size_t vertex) { return &mesh.vertices[vertex * 12]; };
	std::vector<bool> done (count, false);

	cornerTangents (mesh, textured, tangents, bitangents);

	const PositionFinder finder (mesh);
	const float limit = std::cos (45.0f * 3.14159265358979323846f / 180.0f);
	const float angleEpsilon = 0.9999f;
	std::vector<uint32_t> found;
	std::vector<uint32_t> close;

	for (size_t a = 0; a < count; a++) {
	    if (done[a] || !textured[a]) {
		continue;
	    }

	    const float* origin = at (a);

	    finder.around (a, found);
	    close.assign (1, static_cast<uint32_t> (a));

	    // the position finder returns the vertex itself too, which has not been marked done yet: it counts twice
	    for (const uint32_t other : found) {
		if (done[other]) {
		    continue;
		}

		if (dotOf (at (other) + 3, origin + 3) < angleEpsilon) {
		    continue;
		}

		if (dotOf (tangents[other].data (), tangents[a].data ()) < limit
		    || dotOf (bitangents[other].data (), bitangents[a].data ()) < limit) {
		    continue;
		}

		close.push_back (other);
		done[other] = true;
	    }

	    std::array<float, 3> smoothTangent = { 0, 0, 0 };
	    std::array<float, 3> smoothBitangent = { 0, 0, 0 };

	    for (const uint32_t index : close) {
		for (size_t axis = 0; axis < 3; axis++) {
		    smoothTangent[axis] += tangents[index][axis];
		    smoothBitangent[axis] += bitangents[index][axis];
		}
	    }

	    normalize3r (smoothTangent.data ());
	    normalize3r (smoothBitangent.data ());

	    for (const uint32_t index : close) {
		tangents[index] = smoothTangent;
		bitangents[index] = smoothBitangent;
	    }
	}
    }

    class TipsifyWalk {
    public:
	static constexpr unsigned DEPTH = 12;

	TipsifyWalk (const std::vector<uint32_t>& indices, size_t vertexCount) :
	    m_indices (indices), m_vertexCount (vertexCount), m_live (vertexCount + 1, 0),
	    m_offset (vertexCount + 2, 0), m_stamps (vertexCount, 0), m_emitted (indices.size () / 3, false) {
	    buildAdjacency ();

	    m_original.assign (m_live.begin (), m_live.begin () + static_cast<std::ptrdiff_t> (vertexCount));

	    unsigned maxRef = 0;

	    for (size_t v = 0; v < vertexCount; v++) {
		maxRef = std::max (maxRef, m_live[v]);
	    }

	    m_candidates.resize (static_cast<size_t> (maxRef) * 3);
	}

	std::vector<uint32_t> run () {
	    int current = 0;

	    m_output.reserve (m_indices.size ());

	    while (current >= 0) {
		const size_t candidateCount = emitAround (current);

		m_live[static_cast<size_t> (current)] = 0;
		current = bestCandidate (candidateCount);

		if (current == -1) {
		    current = fromDeadEnds ();
		}

		if (current == -1) {
		    current = fromCursor ();
		}
	    }

	    return std::move (m_output);
	}

    private:
	const std::vector<uint32_t>& m_indices;
	size_t m_vertexCount;
	std::vector<unsigned> m_live;
	std::vector<unsigned> m_offset;
	std::vector<unsigned> m_adjacency;
	std::vector<unsigned> m_original;
	std::vector<unsigned> m_stamps;
	std::vector<unsigned> m_candidates;
	std::vector<unsigned> m_deadEnd;
	std::vector<uint32_t> m_output;
	std::vector<bool> m_emitted;
	int m_cursor = 1;
	unsigned m_stampCount = DEPTH + 1;

	void buildAdjacency () {
	    for (const uint32_t index : m_indices) {
		m_live[index]++;
	    }

	    unsigned sum = 0;

	    for (size_t v = 0; v < m_vertexCount + 1; v++) {
		m_offset[v] = sum;
		sum += m_live[v];
	    }

	    m_offset[m_vertexCount + 1] = sum;
	    m_adjacency.resize (sum);

	    std::vector<unsigned> fill (m_offset.begin (), m_offset.end ());

	    for (size_t f = 0; f < m_indices.size () / 3; f++) {
		for (size_t k = 0; k < 3; k++) {
		    m_adjacency[fill[m_indices[f * 3 + k]]++] = static_cast<unsigned> (f);
		}
	    }
	}

	size_t emitAround (int current) {
	    const unsigned count = m_original[static_cast<size_t> (current)];
	    const unsigned* list = &m_adjacency[m_offset[static_cast<size_t> (current)]];
	    size_t candidateCount = 0;

	    for (unsigned t = 0; t < count; t++) {
		const unsigned face = list[t];

		if (m_emitted[face]) {
		    continue;
		}

		for (size_t k = 0; k < 3; k++) {
		    const unsigned vertex = m_indices[static_cast<size_t> (face) * 3 + k];

		    if (current != static_cast<int> (vertex)) {
			m_deadEnd.push_back (vertex);
			m_candidates[candidateCount++] = vertex;
			m_live[vertex]--;
		    }

		    m_output.push_back (vertex);

		    if (m_stampCount - m_stamps[vertex] > DEPTH) {
			m_stamps[vertex] = m_stampCount++;
		    }
		}

		m_emitted[face] = true;
	    }

	    return candidateCount;
	}

	[[nodiscard]] int bestCandidate (size_t candidateCount) const {
	    int best = -1;
	    int bestPriority = -1;

	    for (size_t c = 0; c < candidateCount; c++) {
		const unsigned vertex = m_candidates[c];

		if (m_live[vertex] == 0) {
		    continue;
		}

		int priority = 0;
		const unsigned age = m_stampCount - m_stamps[vertex];

		if (age + 2 * m_live[vertex] <= DEPTH) {
		    priority = static_cast<int> (age);
		}

		if (priority > bestPriority) {
		    bestPriority = priority;
		    best = static_cast<int> (vertex);
		}
	    }

	    return best;
	}

	int fromDeadEnds () {
	    while (!m_deadEnd.empty ()) {
		const unsigned cached = m_deadEnd.back ();

		m_deadEnd.pop_back ();

		if (m_live[cached] > 0) {
		    return static_cast<int> (cached);
		}
	    }

	    return -1;
	}

	int fromCursor () {
	    while (m_cursor < static_cast<int> (m_vertexCount)) {
		++m_cursor;

		if (m_live[static_cast<size_t> (m_cursor)] > 0) {
		    return m_cursor;
		}
	    }

	    return -1;
	}
    };

    // Assimp 5.3.0 ImproveCacheLocalityProcess (aiProcess_ImproveCacheLocality, a 12 entry cache, no logger so no ACMR
    // early out): the faces are written out again in the order the Tipsify walk visits them, a face keeping its own
    // corner order; the vertices stay where they are
    void improveCacheLocality (std::vector<uint32_t>& indices, size_t vertexCount) {
	const size_t faces = indices.size () / 3;

	if (faces == 0 || vertexCount <= TipsifyWalk::DEPTH) {
	    return;
	}

	TipsifyWalk walk (indices, vertexCount);
	auto output = walk.run ();

	if (output.size () == indices.size ()) {
	    indices = std::move (output);
	}
    }

    // Assimp 5.3.0 JoinVerticesProcess: a vertex is the same as an earlier one at exactly the same position (the hash
    // looks at the position only) when the squared distance of its normal, tangent, bitangent and texture coordinates
    // is at most 1e-10 (the third texture coordinate and the colours included). A vertex no face uses is dropped
    std::vector<uint32_t> joinIdenticalVertices (ObjMesh& mesh, const std::vector<std::array<float, 3>>& bitangents) {
	const size_t count = mesh.vertices.size () / 12;
	constexpr float squareEpsilon = 1e-5f * 1e-5f;
	std::map<std::array<uint32_t, 3>, std::vector<uint32_t>> buckets;
	std::vector<uint32_t> remap (count);
	std::vector<float> merged;
	std::vector<std::array<float, 3>> keptBitangents;
	std::vector<float> keptRaw;
	std::vector<float> keptUv2;
	std::vector<float> keptW;
	std::vector<const std::vector<float>*> colorSets;
	std::vector<std::vector<float>> keptColors;
	const bool hasW = mesh.uvW.size () == count;

	if (mesh.colors.size () == count * 4) {
	    colorSets.push_back (&mesh.colors);

	    for (const auto& set : mesh.moreColors) {
		colorSets.push_back (&set);
	    }
	}

	keptColors.resize (colorSets.size ());

	const auto square = [] (const float* a, const float* b, size_t size) {
	    float sum = 0.0f;

	    for (size_t i = 0; i < size; i++) {
		sum += (a[i] - b[i]) * (a[i] - b[i]);
	    }

	    return sum;
	};

	std::vector<bool> used (count, false);

	for (const uint32_t index : mesh.indices) {
	    used[index] = true;
	}

	for (size_t v = 0; v < count; v++) {
	    if (!used[v]) {
		remap[v] = Parts::UNUSED_VERTEX;

		continue;
	    }

	    const float* vertex = &mesh.vertices[v * 12];
	    std::array<uint32_t, 3> key {};

	    for (size_t axis = 0; axis < 3; axis++) {
		// -0 and 0 hash alike
		const float value = vertex[axis] == 0.0f ? 0.0f : vertex[axis];

		std::memcpy (&key[axis], &value, sizeof (float));
	    }

	    auto& bucket = buckets[key];
	    bool joined = false;

	    for (const uint32_t other : bucket) {
		const float* kept = &merged[static_cast<size_t> (other) * 12];

		if (square (vertex + 3, kept + 3, 3) > squareEpsilon || square (vertex + 6, kept + 6, 3) > squareEpsilon
		    || square (bitangents[v].data (), keptBitangents[other].data (), 3) > squareEpsilon) {
		    continue;
		}

		const float uv[3] = { vertex[10], mesh.rawV[v], hasW ? mesh.uvW[v] : 0.0f };
		const float keptUv[3] = { kept[10], keptRaw[other], hasW ? keptW[other] : 0.0f };

		if (square (uv, keptUv, 3) > squareEpsilon
		    || square (&mesh.uv2[v * 2], &keptUv2[static_cast<size_t> (other) * 2], 2) > squareEpsilon) {
		    continue;
		}

		bool recoloured = false;

		for (size_t set = 0; set < colorSets.size () && !recoloured; set++) {
		    recoloured
			= square (&(*colorSets[set])[v * 4], &keptColors[set][static_cast<size_t> (other) * 4], 4)
			> squareEpsilon;
		}

		if (recoloured) {
		    continue;
		}

		remap[v] = other;
		joined = true;
		break;
	    }

	    if (joined) {
		continue;
	    }

	    remap[v] = static_cast<uint32_t> (merged.size () / 12);
	    bucket.push_back (remap[v]);
	    merged.insert (merged.end (), vertex, vertex + 12);
	    keptBitangents.push_back (bitangents[v]);
	    keptRaw.push_back (mesh.rawV[v]);
	    keptUv2.push_back (mesh.uv2[v * 2]);
	    keptUv2.push_back (mesh.uv2[v * 2 + 1]);

	    if (hasW) {
		keptW.push_back (mesh.uvW[v]);
	    }

	    for (size_t set = 0; set < colorSets.size (); set++) {
		const float* rgba = &(*colorSets[set])[v * 4];

		keptColors[set].insert (keptColors[set].end (), rgba, rgba + 4);
	    }
	}

	for (uint32_t& index : mesh.indices) {
	    index = remap[index];
	}

	mesh.vertices = std::move (merged);
	mesh.rawV = std::move (keptRaw);
	mesh.uv2 = std::move (keptUv2);
	mesh.uvW = std::move (keptW);
	mesh.moreColors.clear ();

	if (keptColors.empty ()) {
	    mesh.colors.clear ();
	} else {
	    mesh.colors = std::move (keptColors.front ());
	    mesh.moreColors.assign (
		std::make_move_iterator (keptColors.begin () + 1), std::make_move_iterator (keptColors.end ())
	    );
	}

	return remap;
    }

    // Assimp 5.3.0 TriangulateProcess for one face (corner vertex ids in `ids`, positions in the mesh): a triangle
    // stays, a quad is fanned from its concave corner, a larger polygon is ear clipped on the plane of its Newell
    // normal. NGONEncoder: a triangle whose first index is the one the last face started with is rotated so it does not
    // read as part of it, which changes the corner order of the output
    struct NgonEncoder {
	uint32_t last = 0xFFFFFFFFu;

	void triangle (std::array<uint32_t, 3>& t) {
	    if (t[0] == last) {
		std::swap (t[0], t[2]);
		std::swap (t[1], t[2]);
	    }

	    last = t[0];
	}
    };

    double area2D (const float* a, const float* b, const float* c) {
	return 0.5
	    * (a[0] * (static_cast<double> (c[1]) - b[1]) + b[0] * (static_cast<double> (a[1]) - c[1])
	       + c[0] * (static_cast<double> (b[1]) - a[1]));
    }

    int onLeftSide (const float* p0, const float* p1, const float* p2) {
	const double area = area2D (p0, p2, p1);

	if (std::abs (area) < 1e-6) {
	    return 0;
	}

	return area > 0 ? 1 : -1;
    }

    bool inTriangle (const float* p0, const float* p1, const float* p2, const float* point) {
	return onLeftSide (p0, p1, point) >= 0 && onLeftSide (p1, p2, point) >= 0 && onLeftSide (p2, p0, point) >= 0;
    }

    using TriangleList = std::vector<std::array<uint32_t, 3>>;

    // a quad is fanned from its concave corner (the first one whose angles at the diagonal add up to more than pi)
    TriangleList
    triangulateQuad (const std::vector<uint32_t>& ids, const std::vector<float>& vertices, NgonEncoder& encoder) {
	const auto position = [&vertices] (uint32_t id) { return &vertices[static_cast<size_t> (id) * 12]; };
	size_t start = 0;

	for (size_t i = 0; i < 4; i++) {
	    const float* origin = position (ids[i]);
	    float left[3];
	    float diag[3];
	    float right[3];

	    for (size_t axis = 0; axis < 3; axis++) {
		left[axis] = position (ids[(i + 3) % 4])[axis] - origin[axis];
		diag[axis] = position (ids[(i + 2) % 4])[axis] - origin[axis];
		right[axis] = position (ids[(i + 1) % 4])[axis] - origin[axis];
	    }

	    normalize3r (left);
	    normalize3r (diag);
	    normalize3r (right);

	    const float angle = std::acos (left[0] * diag[0] + left[1] * diag[1] + left[2] * diag[2])
		+ std::acos (right[0] * diag[0] + right[1] * diag[1] + right[2] * diag[2]);

	    if (angle > glm::pi<float> ()) {
		start = i;
		break;
	    }
	}

	std::array<uint32_t, 3> first = { ids[start], ids[(start + 1) % 4], ids[(start + 2) % 4] };
	std::array<uint32_t, 3> second = { ids[start], ids[(start + 2) % 4], ids[(start + 3) % 4] };

	if (first[0] == encoder.last) {
	    std::swap (first[0], first[2]);
	    std::swap (first[1], first[2]);
	    std::swap (second[1], second[2]);
	    std::swap (second[0], second[2]);
	}

	encoder.last = first[0];

	return { first, second };
    }

    std::array<unsigned, 2> newellAxes (const std::vector<std::array<float, 3>>& points, int max) {
	float sumXY = 0.0f;
	float sumYZ = 0.0f;
	float sumZX = 0.0f;

	for (int i = 0; i < max; i++) {
	    sumXY += points[static_cast<size_t> (i) + 1][0]
		* (points[static_cast<size_t> (i) + 2][1] - points[static_cast<size_t> (i)][1]);
	    sumYZ += points[static_cast<size_t> (i) + 1][1]
		* (points[static_cast<size_t> (i) + 2][2] - points[static_cast<size_t> (i)][2]);
	    sumZX += points[static_cast<size_t> (i) + 1][2]
		* (points[static_cast<size_t> (i) + 2][0] - points[static_cast<size_t> (i)][0]);
	}

	const float n[3] = { sumYZ, sumZX, sumXY };
	const float ax = std::abs (n[0]);
	const float ay = std::abs (n[1]);
	const float az = std::abs (n[2]);
	unsigned ac = 0;
	unsigned bc = 1;
	float inverse = n[2];

	if (ax > ay) {
	    if (ax > az) {
		ac = 1;
		bc = 2;
		inverse = n[0];
	    }
	} else if (ay > az) {
	    ac = 2;
	    bc = 0;
	    inverse = n[1];
	}

	if (inverse < 0.0f) {
	    std::swap (ac, bc);
	}

	return { ac, bc };
    }

    bool isEar (const std::vector<std::array<float, 2>>& flat, const float* p0, const float* p1, const float* p2) {
	if (onLeftSide (p0, p2, p1) == 1) { //-V764
	    return false;
	}

	float left[2] = { p0[0] - p1[0], p0[1] - p1[1] };
	float right[2] = { p2[0] - p1[0], p2[1] - p1[1] };
	const float leftLength = std::sqrt (left[0] * left[0] + left[1] * left[1]);
	const float rightLength = std::sqrt (right[0] * right[0] + right[1] * right[1]);

	left[0] = left[0] * (1.0f / leftLength);
	left[1] = left[1] * (1.0f / leftLength);
	right[0] = right[0] * (1.0f / rightLength);
	right[1] = right[1] * (1.0f / rightLength);

	const float mul = left[0] * right[0] + left[1] * right[1];

	if (std::abs (mul - 1.0f) < 1e-6f || std::abs (mul + 1.0f) < 1e-6f) {
	    return false;
	}

	for (const auto& point : flat) {
	    const float* other = point.data ();
	    const auto same = [other] (const float* q) { return other[0] == q[0] && other[1] == q[1]; };

	    if (!same (p1) && !same (p2) && !same (p0) && inTriangle (p0, p1, p2, other)) {
		return false;
	    }
	}

	return true;
    }

    TriangleList clipEars (const std::vector<std::array<float, 2>>& flat) {
	const int max = static_cast<int> (flat.size ());
	std::vector<char> done (flat.size (), 0);
	TriangleList local;
	int num = max;
	int ear = 0;
	int prev = num - 1;
	int next = 0;

	while (num > 3) {
	    int numFound = 0;

	    for (ear = next;; prev = ear, ear = next) {
		for (next = ear + 1; done[static_cast<size_t> (next >= max ? next = 0 : next)]; ++next) { }

		if (next < ear && ++numFound == 2) {
		    break;
		}

		if (isEar (
			flat, flat[static_cast<size_t> (prev)].data (), flat[static_cast<size_t> (ear)].data (),
			flat[static_cast<size_t> (next)].data ()
		    )) {
		    break;
		}
	    }

	    if (numFound == 2) {
		num = 0;
		break;
	    }

	    local.push_back (
		{ static_cast<uint32_t> (prev), static_cast<uint32_t> (ear), static_cast<uint32_t> (next) }
	    );
	    done[static_cast<size_t> (ear)] = 1;
	    --num;
	}

	if (num > 0) {
	    int tmp = 0;
	    std::array<uint32_t, 3> last {};

	    for (; done[static_cast<size_t> (tmp)]; ++tmp) { }

	    last[0] = static_cast<uint32_t> (tmp);

	    for (++tmp; done[static_cast<size_t> (tmp)]; ++tmp) { }

	    last[1] = static_cast<uint32_t> (tmp);

	    for (++tmp; done[static_cast<size_t> (tmp)]; ++tmp) { }

	    last[2] = static_cast<uint32_t> (tmp);
	    local.push_back (last);
	}

	return local;
    }

    TriangleList
    triangulateFace (const std::vector<uint32_t>& ids, const std::vector<float>& vertices, NgonEncoder& encoder) {
	if (ids.size () == 3) {
	    std::array<uint32_t, 3> t = { ids[0], ids[1], ids[2] };

	    encoder.triangle (t);

	    return { t };
	}

	if (ids.size () == 4) {
	    return triangulateQuad (ids, vertices, encoder);
	}

	const auto position = [&vertices] (uint32_t id) { return &vertices[static_cast<size_t> (id) * 12]; };
	const int max = static_cast<int> (ids.size ());
	std::vector<std::array<float, 3>> points (ids.size () + 2);

	for (int i = 0; i < max; i++) {
	    const float* p = position (ids[static_cast<size_t> (i)]);

	    points[static_cast<size_t> (i)] = { p[0], p[1], p[2] };
	}

	points[static_cast<size_t> (max)] = points[0];
	points[static_cast<size_t> (max) + 1] = points[1];

	const auto [ac, bc] = newellAxes (points, max);
	std::vector<std::array<float, 2>> flat (ids.size ());

	for (int i = 0; i < max; i++) {
	    flat[static_cast<size_t> (i)]
		= { position (ids[static_cast<size_t> (i)])[ac], position (ids[static_cast<size_t> (i)])[bc] };
	}

	TriangleList out;

	for (auto t : clipEars (flat)) {
	    t = { ids[t[0]], ids[t[1]], ids[t[2]] };
	    encoder.triangle (t);
	    out.push_back (t);
	}

	return out;
    }

    // Assimp 5.3.0's GenSmoothNormals: a vertex has the normal of the last face it is in, then the ones at the same
    // place are added up, one share for every vertex there whatever the size or angle of its face
    void smoothNormalsOf (ObjMesh& mesh, const std::vector<bool>& flat) {
	const size_t count = mesh.vertices.size () / 12;

	if (std::find (flat.begin (), flat.end (), true) == flat.end ()) {
	    return;
	}

	std::vector<std::array<float, 3>> ofFace (count, { 0.0f, 0.0f, 0.0f });

	for (size_t t = 0; t + 2 < mesh.indices.size (); t += 3) {
	    const float* a = &mesh.vertices[mesh.indices[t] * 12];
	    const float* b = &mesh.vertices[mesh.indices[t + 1] * 12];
	    const float* c = &mesh.vertices[mesh.indices[t + 2] * 12];
	    const float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	    const float e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	    std::array<float, 3> face
		= { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };

	    normalizeSafely (face);

	    for (size_t corner = 0; corner < 3; corner++) {
		ofFace[mesh.indices[t + corner]] = face;
	    }
	}

	const PositionFinder finder (mesh);
	std::vector<bool> done (count, false);
	std::vector<uint32_t> found;

	for (size_t v = 0; v < count; v++) {
	    if (done[v]) {
		continue;
	    }

	    finder.around (v, found);

	    std::array<float, 3> sum { 0.0f, 0.0f, 0.0f };

	    for (const uint32_t other : found) {
		for (size_t axis = 0; axis < 3; axis++) {
		    sum[axis] += ofFace[other][axis];
		}
	    }

	    normalizeSafely (sum);

	    for (const uint32_t other : found) {
		done[other] = true;

		if (flat[other]) {
		    std::copy (sum.begin (), sum.end (), &mesh.vertices[static_cast<size_t> (other) * 12 + 3]);
		}
	    }
	}
    }

    void finishMesh (
	ObjMesh& mesh, const std::vector<bool>& flat, const std::vector<bool>& textured,
	std::vector<uint32_t>* remapOut, std::vector<std::array<float, 3>>* bitangentsOut, bool normalizeOutput = true
    ) {
	const size_t count = mesh.vertices.size () / 12;

	smoothNormalsOf (mesh, flat);

	std::vector<std::array<float, 3>> tangents (count, { 0, 0, 0 });
	std::vector<std::array<float, 3>> bitangents (count, { 0, 0, 0 });

	if (mesh.givenTangents.size () == count && mesh.givenBitangents.size () == count) {
	    tangents = mesh.givenTangents;
	    bitangents = mesh.givenBitangents;

	    // the handedness is the one the flipped v has, as for the calculated ones
	    for (auto& bitangent : bitangents) {
		bitangent = { -bitangent[0], -bitangent[1], -bitangent[2] };
	    }
	} else {
	    assimpTangents (mesh, textured, tangents, bitangents);
	}

	for (size_t v = 0; v < count; v++) {
	    float* vertex = &mesh.vertices[v * 12];
	    float handedness = 1.0f;

	    if (!textured[v]) {
		tangents[v] = { 1.0f, 0.0f, 0.0f };
	    } else if (tangents[v][0] == 0.0f && tangents[v][1] == 0.0f && tangents[v][2] == 0.0f) {
		tangents[v] = { normalizeOutput ? 1.0f : 0.0f, 0.0f, 0.0f };
		handedness = -1.0f;
	    } else {
		const float cross[3] = { vertex[4] * tangents[v][2] - vertex[5] * tangents[v][1],
					 vertex[5] * tangents[v][0] - vertex[3] * tangents[v][2],
					 vertex[3] * tangents[v][1] - vertex[4] * tangents[v][0] };

		if (!(cross[0] * bitangents[v][0] + cross[1] * bitangents[v][1] + cross[2] * bitangents[v][2] > 0.0f)) {
		    handedness = -1.0f;
		}
	    }

	    if (normalizeOutput) {
		normalize3r (vertex + 3);

		// the model writer's direction for a normal without a length
		if (vertex[3] == 0.0f && vertex[4] == 0.0f && vertex[5] == 0.0f) {
		    vertex[4] = 1.0f;
		}

		// the model writer normalises the tangent again (Assimp's is one unit long to a rounding), the same way
		// as the normal
		normalize3r (tangents[v].data ());
	    }

	    vertex[6] = tangents[v][0];
	    vertex[7] = tangents[v][1];
	    vertex[8] = tangents[v][2];
	    vertex[9] = handedness;
	}

	std::vector<uint32_t> remap = joinIdenticalVertices (mesh, bitangents);

	if (remapOut != nullptr) {
	    *remapOut = remap;
	}

	if (bitangentsOut != nullptr) {
	    bitangentsOut->assign (mesh.vertices.size () / 12, { 0.0f, 0.0f, 0.0f });
	    std::vector<bool> seen (bitangentsOut->size (), false);

	    for (size_t v = 0; v < remap.size (); v++) {
		if (remap[v] != Parts::UNUSED_VERTEX && !seen[remap[v]]) {
		    seen[remap[v]] = true;
		    (*bitangentsOut)[remap[v]] = bitangents[v];
		}
	    }
	}

	if (!mesh.polygons) {
	    improveCacheLocality (mesh.indices, mesh.vertices.size () / 12);
	}
    }

    struct Box {
	float low[3] = { 1e30f, 1e30f, 1e30f };
	float high[3] = { -1e30f, -1e30f, -1e30f };
    };

    Box boxOf (const ObjModel& model) {
	Box box;

	for (const ObjMesh& mesh : model.meshes) {
	    for (size_t v = 0; v < mesh.vertices.size (); v += 12) {
		for (size_t axis = 0; axis < 3; axis++) {
		    box.low[axis] = std::min (box.low[axis], mesh.vertices[v + axis]);
		    box.high[axis] = std::max (box.high[axis], mesh.vertices[v + axis]);
		}
	    }
	}

	return box;
    }

    // what resourcecompiler64 -mdl does after reading the faces (see ObjMode::Compiler)
    void finishAsCompiler (
	ObjModel& model, const std::map<std::string, std::vector<bool>>& hasNormal,
	const std::map<std::string, std::vector<bool>>& hasTexture
    ) {
	for (ObjMesh& mesh : model.meshes) {
	    const std::string& key = mesh.group.empty () ? mesh.material : mesh.group;

	    finishMesh (mesh, hasNormal.at (key), hasTexture.at (key), nullptr, nullptr);
	}

	const Box box = boxOf (model);

	model.bounds = { box.low[0], box.low[1], box.low[2], box.high[0], box.high[1], box.high[2] };
    }
}

namespace {
    // a file from an old Mac has only carriage returns
    std::string withLineEnds (std::string text) {
	if (text.find ('\n') == std::string::npos) {
	    std::ranges::replace (text, '\r', '\n');
	}

	return text;
    }
}

std::vector<std::string> objMaterialLibraries (const std::string& obj) {
    std::vector<std::string> names;
    std::istringstream lines (withLineEnds (obj));
    std::string line;

    while (std::getline (lines, line)) {
	std::istringstream words (line);
	std::string key;

	words >> key;

	if (key == "mtllib" && line[0] == 'm') {
	    std::string name;

	    std::getline (words >> std::ws, name);
	    name.resize (name.find_last_not_of (" \r") + 1);

	    // some exporters repeat it for every object
	    if (!name.empty () && (names.empty () || names.back () != name)) {
		names.push_back (name);
	    }
	}
    }

    return names;
}

std::filesystem::path modelFile (const std::filesystem::path& folder, const std::string& name) {
    std::string slashes = name;

    std::ranges::replace (slashes, '\\', '/');

    std::filesystem::path found = folder;

    for (const std::filesystem::path& part : std::filesystem::path (slashes)) {
	std::error_code failure;

	if (std::filesystem::exists (found / part, failure)) {
	    found /= part;

	    continue;
	}

	const std::string wanted = Data::Utils::lowerCase (part.string ());
	std::vector<std::filesystem::path> alike;

	for (const auto& entry : std::filesystem::directory_iterator (found, failure)) {
	    if (Data::Utils::lowerCase (entry.path ().filename ().string ()) == wanted) {
		alike.push_back (entry.path ());
	    }
	}

	if (alike.empty ()) {
	    return {};
	}

	found = *std::ranges::min_element (alike);
    }

    std::error_code failure;

    return std::filesystem::is_regular_file (found, failure) ? found : std::filesystem::path ();
}

std::string objMaterialLibrary (const std::string& obj, const std::filesystem::path& file) {
    std::string library;

    for (const std::string& name : objMaterialLibraries (obj)) {
	std::filesystem::path path = modelFile (file.parent_path (), name);

	if (path.empty ()) {
	    path = modelFile (file.parent_path (), file.stem ().string () + ".mtl");
	}

	if (std::ifstream in (path, std::ios::binary); in) {
	    library.append (std::istreambuf_iterator<char> (in), {});
	    library += '\n';
	}
    }

    return library;
}

namespace {
    void trimLineEnd (std::string& text) {
	while (!text.empty () && (text.back () == '\r' || text.back () == ' ')) {
	    text.pop_back ();
	}
    }

    void accumulateFaces (
	const ObjMesh& mesh, const std::vector<bool>& flat, std::vector<float>& accumulated,
	std::vector<float>& tangents
    ) {
	for (size_t t = 0; t + 2 < mesh.indices.size (); t += 3) {
	    const uint32_t a = mesh.indices[t];
	    const uint32_t b = mesh.indices[t + 1];
	    const uint32_t c = mesh.indices[t + 2];
	    const float* pa = &mesh.vertices[a * 12];
	    const float* pb = &mesh.vertices[b * 12];
	    const float* pc = &mesh.vertices[c * 12];
	    const float e1[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] };
	    const float e2[3] = { pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2] };
	    float face[3]
		= { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
	    const float du1 = pb[10] - pa[10];
	    const float dv1 = pb[11] - pa[11];
	    const float du2 = pc[10] - pa[10];
	    const float dv2 = pc[11] - pa[11];
	    const float det = du1 * dv2 - du2 * dv1;

	    for (const uint32_t vertex : { a, b, c }) {
		if (vertex < flat.size () && flat[vertex]) {
		    for (int axis = 0; axis < 3; axis++) {
			accumulated[vertex * 3 + static_cast<size_t> (axis)] += face[axis];
		    }
		}

		if (std::abs (det) > 1e-12f) {
		    for (int axis = 0; axis < 3; axis++) {
			tangents[vertex * 3 + static_cast<size_t> (axis)] += (e1[axis] * dv2 - e2[axis] * dv1) / det;
		    }
		}
	    }
	}
    }

    void writeVertexFrames (
	ObjMesh& mesh, const std::vector<bool>& flat, const std::vector<float>& accumulated,
	const std::vector<float>& tangents
    ) {
	for (size_t v = 0; v < mesh.vertices.size () / 12; v++) {
	    float* vertex = &mesh.vertices[v * 12];

	    if (v < flat.size () && flat[v]) {
		vertex[3] = accumulated[v * 3];
		vertex[4] = accumulated[v * 3 + 1];
		vertex[5] = accumulated[v * 3 + 2];
	    }

	    normalize3 (vertex + 3);

	    float tangent[3] = { tangents[v * 3], tangents[v * 3 + 1], tangents[v * 3 + 2] };
	    const float along = tangent[0] * vertex[3] + tangent[1] * vertex[4] + tangent[2] * vertex[5];

	    for (int axis = 0; axis < 3; axis++) {
		tangent[axis] -= vertex[3 + axis] * along;
	    }

	    if (tangent[0] * tangent[0] + tangent[1] * tangent[1] + tangent[2] * tangent[2] < 1e-12f) {
		tangent[0] = vertex[4];
		tangent[1] = -vertex[3];
		tangent[2] = 0.0f;

		if (tangent[0] * tangent[0] + tangent[1] * tangent[1] < 1e-12f) {
		    tangent[0] = 1.0f;
		    tangent[1] = 0.0f;
		}
	    }

	    normalize3 (tangent);
	    vertex[6] = tangent[0];
	    vertex[7] = tangent[1];
	    vertex[8] = tangent[2];
	    vertex[9] = -1.0f;
	}
    }

    // one unit: centred on its bounding box, the largest side 1
    void fitToUnit (ObjModel& model, const std::map<std::string, std::vector<bool>>& hasNormal) {
	const Box box = boxOf (model);
	const float size
	    = std::max ({ box.high[0] - box.low[0], box.high[1] - box.low[1], box.high[2] - box.low[2], 1e-12f });

	model.originalSize = size;

	for (ObjMesh& mesh : model.meshes) {
	    const auto given = hasNormal.find (mesh.group.empty () ? mesh.material : mesh.group);
	    const std::vector<bool> none;
	    const auto& flat = given != hasNormal.end () ? given->second : none;
	    std::vector<float> accumulated (mesh.vertices.size () / 12 * 3, 0.0f);
	    std::vector<float> tangents (mesh.vertices.size () / 12 * 3, 0.0f);

	    for (size_t v = 0; v < mesh.vertices.size (); v += 12) {
		for (int axis = 0; axis < 3; axis++) {
		    mesh.vertices[v + static_cast<size_t> (axis)]
			= (mesh.vertices[v + static_cast<size_t> (axis)] - (box.low[axis] + box.high[axis]) / 2.0f)
			/ size;
		}
	    }

	    accumulateFaces (mesh, flat, accumulated, tangents);
	    writeVertexFrames (mesh, flat, accumulated, tangents);
	}
    }

    class ObjParser {
    public:
	explicit ObjParser (ObjMode mode) : mode (mode) { }

	ObjModel parse (const std::string& obj, const std::string& mtl) {
	    std::istringstream lines (withLineEnds (obj));
	    std::string line;

	    parseMaterials (mtl, libraryOrder, library);

	    for (const auto& [name, known] : library) {
		model.materials.emplace (name, known.shown);
	    }

	    const bool converted = obj.find ("lwegroup ") != std::string::npos;

	    fromObjFile = mode == ObjMode::Compiler && !converted;
	    inLibrary = mode == ObjMode::Library && !converted;

	    // resourcecompiler64 2.9 reads a vertex's alpha from its third texture coordinate (minus one) when the
	    // file starts with this line
	    alphaInTextureW = obj.rfind ("# WPX_OBJ_VERTEX_ALPHA_UV3_OFFSET1", 0) == 0;

	    while (std::getline (lines, line)) {
		if (fromObjFile) {
		    readObjLine (joined (std::move (line), lines));
		} else if (inLibrary && !line.starts_with ('#')) {
		    readLine (joined (std::move (line), lines));
		} else {
		    readLine (line);
		}
	    }

	    addObjMeshes ();
	    addLibraryFaces ();

	    for (const std::string& groupKey : mixed) {
		if (meshOf.contains (groupKey)) {
		    splitCorners (groupKey);
		}
	    }

	    if (model.meshes.empty ()) {
		throw std::runtime_error ("the file has no triangles");
	    }

	    if (mode == ObjMode::Compiler) {
		fillColors ();

		if (!alphaInTextureW) {
		    dropInvalidTextureCoordinates ();
		}

		dropInvalidNormals ();
		dropInvalidTangents ();

		if (!groupOrder.empty ()) {
		    orderMeshesByGroup ();
		}

		finishAsCompiler (model, hasNormal, hasTexture);
	    } else {
		fitToUnit (model, hasNormal);
	    }

	    return std::move (model);
	}

    private:
	ObjMode mode;
	std::vector<std::array<float, 3>> positions;
	std::vector<std::array<float, 3>> textures;
	std::vector<std::array<float, 2>> textures2;
	std::vector<std::array<float, 3>> normals;
	std::vector<std::array<float, 3>> tangentList;
	std::vector<std::array<float, 3>> bitangentList;
	// ObjMode::Compiler: the colours of `v x y z r g b` lines (black for the others once one has a colour, as
	// assimp's obj parser fills them) and the `vc` lines of fbxToObj
	std::vector<std::array<float, 3>> positionColors;
	std::vector<std::array<float, 4>> cornerColors;
	// `vcmore`: the same corner's colours of the file's further sets, four numbers each
	std::map<size_t, std::vector<float>> furtherColors;
	std::map<std::string, std::vector<std::pair<int, int>>> colorSources;
	size_t textureDimension = 2;
	bool alphaInTextureW = false;
	ObjModel model;
	std::map<std::string, size_t> meshOf;
	std::map<std::string, std::map<Corner, uint32_t>> made;
	std::map<std::string, NgonEncoder> encoders;
	std::map<std::string, std::vector<bool>> hasNormal;
	std::map<std::string, std::vector<bool>> hasTexture;
	std::string material;
	// ObjMode::Library, a file that is not fbxToObj's: its faces with the material each has
	bool inLibrary = false;
	std::vector<std::pair<std::string, std::vector<Corner>>> libraryFaces;
	// `lwegroup <material id> <vertex format>` (written by fbxToObj before a usemtl): the compiler's scene pass
	// (PreTransformVertices) makes a mesh for every material and vertex format, materials in the order the file
	// first uses them and formats ascending; two materials of one label stay two meshes
	std::string groupTag;
	std::map<std::string, size_t> groupOrder;
	// the groups that have lines or points
	std::set<std::string> mixed;
	std::vector<std::pair<size_t, uint64_t>> meshOrder;
	std::pair<size_t, uint64_t> currentGroup { 0, 0 };

	// a file's own faces the way assimp's obj importer keeps them: a mesh for every object, group and change of
	// material, its number and texture coordinate lists as long as the faces name them
	struct SourceFace {
	    std::vector<int> positions, textures, normals;
	};

	struct SourceMesh {
	    int material = -1;
	    std::vector<SourceFace> faces;
	    bool other = false;
	    bool textured = false;
	    bool normals = false;
	    // a third texture coordinate that is not 0; without one the preprocessor takes the set for a flat one
	    bool deep = false;
	};

	struct SourceObject {
	    std::string name;
	    std::vector<size_t> meshes;
	};

	bool fromObjFile = false;
	std::vector<std::string> libraryOrder;
	std::map<std::string, LibraryMaterial> library;
	std::vector<std::string> materialNames { "DefaultMaterial" };
	int currentMaterial = -1;
	bool libraryRead = false;
	std::vector<SourceMesh> sourceMeshes;
	std::vector<SourceObject> sourceObjects;
	std::optional<size_t> currentMesh, currentObject;
	std::string activeGroupName;

	int materialNumber (const std::string& name) {
	    const auto known = std::find (materialNames.begin (), materialNames.end (), name);

	    if (known != materialNames.end ()) {
		return static_cast<int> (known - materialNames.begin ());
	    }

	    materialNames.push_back (name);

	    return static_cast<int> (materialNames.size ()) - 1;
	}

	void newSourceMesh () {
	    if (currentObject) {
		sourceObjects[*currentObject].meshes.push_back (sourceMeshes.size ());
	    }

	    currentMesh = sourceMeshes.size ();
	    sourceMeshes.emplace_back ();
	}

	void newSourceObject (const std::string& name) {
	    currentObject = sourceObjects.size ();
	    sourceObjects.push_back ({ name, {} });
	    newSourceMesh ();
	    sourceMeshes[*currentMesh].material = currentMaterial;
	}

	static std::string restOf (std::istringstream& words) {
	    std::string rest;

	    std::getline (words >> std::ws, rest);

	    while (!rest.empty () && (rest.back () == '\r' || rest.back () == ' ' || rest.back () == '\t')) {
		rest.pop_back ();
	    }

	    return rest;
	}

	// the last material of the library is the current one from here on, until a usemtl
	void readLibrary () {
	    // read before: its materials all have their numbers
	    if (libraryRead && !libraryOrder.empty ()) {
		currentMaterial = materialNumber (libraryOrder.back ());

		return;
	    }

	    libraryRead = true;

	    for (const std::string& name : libraryOrder) {
		const size_t before = materialNames.size ();

		currentMaterial = materialNumber (name);

		if (currentMesh && materialNames.size () > before) {
		    sourceMeshes[*currentMesh].material = currentMaterial;
		}
	    }
	}

	void useMaterial (const std::string& name) {
	    if (name.empty ()
		|| (currentMaterial >= 0 && materialNames[static_cast<size_t> (currentMaterial)] == name)) {
		return;
	    }

	    currentMaterial = materialNumber (name);

	    if (!currentMesh) {
		newSourceMesh ();
	    } else {
		const SourceMesh& mesh = sourceMeshes[*currentMesh];

		if (mesh.material >= 0 && mesh.material != currentMaterial && (!mesh.faces.empty () || mesh.other)) {
		    newSourceMesh ();
		}
	    }

	    sourceMeshes[*currentMesh].material = currentMaterial;
	}

	// a backslash at the end of a line goes on in the next one
	static std::string joined (std::string line, std::istream& following) {
	    while (!line.empty () && (line.back () == '\r' || line.back () == '\\')) {
		const bool goesOn = line.back () == '\\';

		line.pop_back ();

		std::string next;

		if (goesOn && std::getline (following, next)) {
		    line += next;
		}
	    }

	    return line;
	}

	void readObjLine (const std::string& line) {
	    // assimp looks at the first character of a line: an indented one is skipped
	    if (line.empty () || line[0] == ' ' || line[0] == '\t') {
		return;
	    }

	    std::istringstream words (line);
	    std::string key;

	    words >> key;

	    if (key == "f" || key == "l" || key == "p") {
		readSourceFace (words, key == "f");
	    } else if (key == "g") {
		const std::string name = restOf (words);

		if (name != activeGroupName) {
		    newSourceObject (name);
		    activeGroupName = name;
		}
	    } else if (key == "o") {
		std::string name;

		words >> name;

		if (!name.empty ()) {
		    const auto known
			= std::find_if (sourceObjects.begin (), sourceObjects.end (), [&] (const auto& one) {
			      return one.name == name;
			  });

		    if (known == sourceObjects.end ()) {
			newSourceObject (name);
		    } else {
			currentObject = static_cast<size_t> (known - sourceObjects.begin ());
		    }
		}
	    } else if (key == "usemtl") {
		useMaterial (restOf (words));
	    } else if (key == "mtllib") {
		readLibrary ();
	    } else {
		readLine (line);
	    }
	}

	void readSourceFace (std::istringstream& words, bool polygon) {
	    SourceFace face;
	    std::string token;

	    while (words >> token) {
		const char* at = token.c_str ();
		int slot = 0;

		while (*at != '\0') {
		    if (*at == '/') {
			slot++;
			at++;

			continue;
		    }

		    // with normals but no texture coordinates in the file so far the second number is a normal
		    if (slot == 1 && textures.empty () && !normals.empty ()) {
			slot = 2;
		    }

		    char* end = nullptr;
		    const long number = std::strtol (at, &end, 10);

		    if (number == 0 || end == at) {
			throw std::runtime_error ("a face with an invalid index");
		    }

		    if (slot == 0) {
			face.positions.push_back (resolve (number, positions.size ()));
		    } else if (slot == 1) {
			face.textures.push_back (resolve (number, textures.size ()));
		    } else if (slot == 2) {
			face.normals.push_back (resolve (number, normals.size ()));
		    }

		    at = end;
		}
	    }

	    if (face.positions.empty ()) {
		return;
	    }

	    if (!currentObject) {
		newSourceObject ("defaultobject");
	    }

	    SourceMesh& mesh = sourceMeshes[*currentMesh];

	    mesh.textured = mesh.textured || !face.textures.empty ();
	    mesh.normals = mesh.normals || !face.normals.empty ();

	    if (polygon) {
		mesh.faces.push_back (std::move (face));
	    } else {
		mesh.other = true;
	    }
	}

	// one number past the end of its list costs the whole mesh the list
	static void dropBrokenLists (SourceMesh& mesh, size_t textureCount, size_t normalCount) {
	    const auto past = [&mesh] (std::vector<int> SourceFace::* list, size_t count) {
		return std::any_of (mesh.faces.begin (), mesh.faces.end (), [&] (const SourceFace& face) {
		    const size_t used = std::min ((face.*list).size (), face.positions.size ());

		    return std::any_of (
			(face.*list).begin (), (face.*list).begin () + static_cast<std::ptrdiff_t> (used),
			[count] (int index) { return index < 0 || static_cast<size_t> (index) >= count; }
		    );
		});
	    };

	    mesh.textured = mesh.textured && !past (&SourceFace::textures, textureCount);
	    mesh.normals = mesh.normals && !past (&SourceFace::normals, normalCount);
	}

	[[nodiscard]] bool isDeep (const SourceMesh& mesh) const {
	    return mesh.textured
		&& std::any_of (mesh.faces.begin (), mesh.faces.end (), [this] (const SourceFace& face) {
		       return std::any_of (
			   face.textures.begin (),
			   face.textures.begin ()
			       + static_cast<std::ptrdiff_t> (std::min (face.textures.size (), face.positions.size ())),
			   [this] (int index) { return textures[static_cast<size_t> (index)][2] != 0.0f; }
		       );
		   });
	}

	void foldMaterials (const std::vector<SourceMesh*>& meshes) {
	    std::set<int> used;
	    std::map<std::string, int> firstOf;
	    std::map<int, int> folded;

	    for (const SourceMesh* mesh : meshes) {
		used.insert (std::max (mesh->material, 0));
	    }

	    for (const int number : used) {
		const std::string& name = materialNames[static_cast<size_t> (number)];
		const auto known = library.find (name);
		const LibraryMaterial entry = known != library.end () ? known->second : LibraryMaterial ();

		folded[number] = firstOf.emplace (entry.content (name), number).first->second;
	    }

	    for (SourceMesh* mesh : meshes) {
		mesh->material = folded.at (std::max (mesh->material, 0));
	    }
	}

	// PreTransformVertices: a mesh for every material (in the library's order) and vertex format
	void addObjMeshes () {
	    std::vector<SourceMesh*> ordered;

	    for (const SourceObject& object : sourceObjects) {
		for (const size_t mesh : object.meshes) {
		    if (!sourceMeshes[mesh].faces.empty () || sourceMeshes[mesh].other) {
			dropBrokenLists (sourceMeshes[mesh], textures.size (), normals.size ());
			sourceMeshes[mesh].deep = isDeep (sourceMeshes[mesh]);
			ordered.push_back (&sourceMeshes[mesh]);
		    }
		}
	    }

	    foldMaterials (ordered);

	    const auto place = [] (const SourceMesh* mesh) {
		return std::pair { mesh->material,
				   (mesh->deep ? 4 : 0) + (mesh->textured ? 2 : 0) + (mesh->normals ? 1 : 0) };
	    };

	    std::stable_sort (ordered.begin (), ordered.end (), [&] (const SourceMesh* a, const SourceMesh* b) {
		return place (a) < place (b);
	    });

	    for (const SourceMesh* mesh : ordered) {
		const auto [number, format] = place (mesh);

		const std::string& name = materialNames[static_cast<size_t> (number)];
		const auto known = library.find (name);
		const bool pictured = known != library.end () && !known->second.shown.texture.empty ();

		nameMaterial (number == 0 && !pictured ? std::string () : name);
		groupTag = std::to_string (number) + ' ' + std::to_string (format);
		currentGroup = { static_cast<size_t> (number), static_cast<uint64_t> (format) };

		if (mesh->other) {
		    mixed.insert (material + "\x02" + groupTag);
		}

		for (const SourceFace& face : mesh->faces) {
		    std::vector<Corner> corners (face.positions.size ());

		    for (size_t i = 0; i < corners.size (); i++) {
			corners[i].position = face.positions[i];
			corners[i].texture = mesh->textured && i < face.textures.size () ? face.textures[i] : -1;
			corners[i].normal = mesh->normals && i < face.normals.size () ? face.normals[i] : -1;

			if (corners[i].position < 0 || static_cast<size_t> (corners[i].position) >= positions.size ()) {
			    throw std::runtime_error ("a face names a vertex the file does not have");
			}
		    }

		    addFace (corners);
		}

		// a corner without a number has zeros in a mesh whose other faces have one
		const std::string groupKey = material + "\x02" + groupTag;

		std::fill (hasTexture[groupKey].begin (), hasTexture[groupKey].end (), mesh->textured);
		std::fill (hasNormal[groupKey].begin (), hasNormal[groupKey].end (), !mesh->normals);
	    }
	}

	// SortByPType: triangles that shared their mesh with lines or points move to a new one, a vertex for every
	// corner
	void splitCorners (const std::string& groupKey) {
	    ObjMesh& mesh = model.meshes[meshOf[groupKey]];
	    const bool hasTangents = mesh.givenTangents.size () == mesh.rawV.size ();
	    const auto spread = [&mesh] (auto& list, size_t width) {
		std::decay_t<decltype (list)> out;

		out.reserve (mesh.indices.size () * width);

		for (const uint32_t index : mesh.indices) {
		    const auto from = list.begin () + static_cast<std::ptrdiff_t> (index * width);

		    out.insert (out.end (), from, from + static_cast<std::ptrdiff_t> (width));
		}

		list = std::move (out);
	    };

	    spread (mesh.vertices, 12);
	    spread (mesh.rawV, 1);
	    spread (mesh.uvW, 1);
	    spread (mesh.uv2, 2);
	    spread (hasTexture[groupKey], 1);
	    spread (hasNormal[groupKey], 1);
	    spread (colorSources[groupKey], 1);

	    // a corner without a normal has no tangent either, the list is too short for the mesh then
	    if (hasTangents) {
		spread (mesh.givenTangents, 1);
		spread (mesh.givenBitangents, 1);
	    } else {
		mesh.givenTangents.clear ();
		mesh.givenBitangents.clear ();
	    }

	    std::iota (mesh.indices.begin (), mesh.indices.end (), 0u);
	    mesh.polygons = false;
	}

	// corners of a face that triangulates to nothing belong to no triangle, FindInvalidData skips them
	static std::vector<bool> usedVertices (const ObjMesh& mesh) {
	    std::vector<bool> used (mesh.vertices.size () / 12, false);

	    for (const uint32_t index : mesh.indices) {
		used[index] = true;
	    }

	    return used;
	}

	// FindInvalidData: one normal without a length (or not finite) and all of the mesh are calculated
	void dropInvalidNormals () {
	    for (const auto& [groupKey, index] : meshOf) {
		ObjMesh& mesh = model.meshes[index];
		auto& flat = hasNormal.at (groupKey);
		const std::vector<bool> used = usedVertices (mesh);

		for (size_t v = 0; v < flat.size (); v++) {
		    if (!used[v]) {
			continue;
		    }

		    const float* normal = &mesh.vertices[v * 12 + 3];

		    if (!std::isfinite (normal[0]) || !std::isfinite (normal[1]) || !std::isfinite (normal[2])
			|| (normal[0] == 0.0f && normal[1] == 0.0f && normal[2] == 0.0f)) {
			std::fill (flat.begin (), flat.end (), true);

			break;
		    }
		}
	    }
	}

	// FindInvalidData: tangents, or bitangents, that are all alike or not finite cost the mesh both
	void dropInvalidTangents () {
	    for (ObjMesh& mesh : model.meshes) {
		if (mesh.givenTangents.empty ()) {
		    continue;
		}

		const std::vector<bool> used = usedVertices (mesh);
		const auto invalid = [&used] (const std::vector<std::array<float, 3>>& list) {
		    size_t counted = 0;
		    bool differ = false;

		    for (size_t v = 0; v < list.size (); v++) {
			if (!used[v]) {
			    continue;
			}

			if (isSpecial (list[v])) {
			    return true;
			}

			counted++;
			differ = differ || (v > 0 && list[v] != list[v - 1]);
		    }

		    return counted > 1 && !differ;
		};

		if (mesh.givenTangents.size () == used.size ()
		    && (invalid (mesh.givenTangents) || invalid (mesh.givenBitangents))) {
		    mesh.givenTangents.clear ();
		    mesh.givenBitangents.clear ();
		}
	    }
	}

	void readLine (const std::string& line) {
	    std::istringstream words (line);
	    std::string key;

	    words >> key;

	    if (key == "v") {
		if (mode == ObjMode::Compiler) {
		    readPosition (words);
		} else {
		    readValues<3> (words, positions);
		}
	    } else if (key == "vt") {
		textureDimension = std::max (textureDimension, readValues<3> (words, textures));
	    } else if (key == "vc") {
		readValues<4> (words, cornerColors);
	    } else if (key == "vcmore" && !cornerColors.empty ()) {
		std::vector<float>& values = furtherColors[cornerColors.size () - 1];

		for (std::string word; words >> word;) {
		    values.push_back (std::strtof (word.c_str (), nullptr));
		}
	    } else if (key == "vt2") {
		readValues<2> (words, textures2);
	    } else if (key == "vn") {
		readValues<3> (words, normals);
	    } else if (key == "vtan") {
		readValues<3> (words, tangentList);
	    } else if (key == "vbit") {
		readValues<3> (words, bitangentList);
	    } else if (key == "lwegroup") {
		readGroup (words);
	    } else if (key == "usemtl") {
		readMaterial (words);
	    } else if (key == "f") {
		readFace (words);
	    }
	}

	template <size_t N>
	size_t readValues (std::istringstream& words, std::vector<std::array<float, N>>& list) const {
	    std::array<float, N> value {};
	    size_t read = 0;

	    for (float& number : value) {
		std::string word;

		if (fromObjFile && words >> word) {
		    number = Fbx::fastAtof (word.c_str ());
		    read++;
		} else if (!fromObjFile && words >> number) {
		    read++;
		} else {
		    number = 0.0f;
		}
	    }

	    list.push_back (value);

	    return read;
	}

	// assimp 5.3.0's obj parser: three numbers are a position, four a homogeneous one, six a position and its
	// colour; any other count adds no vertex. A word counts as a number when it starts with a digit, a sign, "nan"
	// or "inf"
	void readPosition (std::istringstream& words) {
	    std::vector<float> numbers;
	    std::string word;

	    while (words >> word) {
		const bool special
		    = strncasecmp (word.c_str (), "nan", 3) == 0 || strncasecmp (word.c_str (), "inf", 3) == 0;

		if (std::isdigit (static_cast<unsigned char> (word[0])) || word[0] == '-' || word[0] == '+'
		    || special) {
		    numbers.push_back (
			fromObjFile ? Fbx::fastAtof (word.c_str ()) : std::strtof (word.c_str (), nullptr)
		    );
		}
	    }

	    if (numbers.size () == 3) {
		positions.push_back ({ numbers[0], numbers[1], numbers[2] });
	    } else if (numbers.size () == 4) {
		if (numbers[3] == 0.0f) {
		    throw std::runtime_error ("a homogeneous vertex with w 0");
		}

		positions.push_back ({ numbers[0] / numbers[3], numbers[1] / numbers[3], numbers[2] / numbers[3] });
	    } else if (numbers.size () == 6) {
		positionColors.resize (positions.size (), { 0.0f, 0.0f, 0.0f });
		positions.push_back ({ numbers[0], numbers[1], numbers[2] });
		positionColors.push_back ({ numbers[3], numbers[4], numbers[5] });
	    }

	    if (!positionColors.empty ()) {
		positionColors.resize (positions.size (), { 0.0f, 0.0f, 0.0f });
	    }
	}

	// assimp's FindInvalidData (the compiler turns it off for a WPX file): a mesh whose texture coordinates are all
	// the same, or one of them not finite, has none
	void dropInvalidTextureCoordinates () {
	    for (const auto& [groupKey, index] : meshOf) {
		ObjMesh& mesh = model.meshes[index];
		auto& textured = hasTexture.at (groupKey);
		const size_t count = mesh.vertices.size () / 12;

		if (std::find (textured.begin (), textured.end (), true) == textured.end ()) {
		    continue;
		}

		const auto uvOf = [&mesh] (size_t v) {
		    return std::array<float, 3> { mesh.vertices[v * 12 + 10], mesh.rawV[v], mesh.uvW[v] };
		};
		const std::vector<bool> used = usedVertices (mesh);
		size_t counted = 0;
		bool differ = false;
		bool special = false;

		for (size_t v = 0; v < count; v++) {
		    if (!used[v]) {
			continue;
		    }

		    const auto uv = uvOf (v);

		    counted++;
		    special = special || !std::isfinite (uv[0]) || !std::isfinite (uv[1]) || !std::isfinite (uv[2]);
		    differ = differ || (v > 0 && uv != uvOf (v - 1));
		}

		if (!special && (differ || counted <= 1)) {
		    continue;
		}

		for (size_t v = 0; v < count; v++) {
		    mesh.vertices[v * 12 + 10] = 0.0f;
		    mesh.vertices[v * 12 + 11] = 1.0f;
		    mesh.rawV[v] = 0.0f;
		    mesh.uvW[v] = 0.0f;
		}

		std::fill (mesh.uv2.begin (), mesh.uv2.end (), 0.0f);
		std::fill (textured.begin (), textured.end (), false);
	    }
	}

	// every mesh of an obj with colours gets them (white where a colour is missing); with the WPX line and texture
	// coordinates of three numbers the alpha is w - 1
	void fillColors () {
	    for (const auto& [groupKey, sources] : colorSources) {
		ObjMesh& mesh = model.meshes[meshOf.at (groupKey)];
		const bool fromLines = std::any_of (sources.begin (), sources.end (), [] (const auto& source) {
		    return source.second >= 0;
		});

		if (positionColors.empty () && !fromLines) {
		    continue;
		}

		const auto& textured = hasTexture.at (groupKey);
		const bool alpha = alphaInTextureW && textureDimension == 3
		    && std::find (textured.begin (), textured.end (), true) != textured.end ();

		mesh.colors.clear ();

		for (size_t v = 0; v < sources.size (); v++) {
		    const auto [position, line] = sources[v];
		    std::array<float, 4> colour { 1.0f, 1.0f, 1.0f, 1.0f };

		    if (line >= 0) {
			colour = cornerColors[static_cast<size_t> (line)];
		    } else if (static_cast<size_t> (position) < positionColors.size ()) {
			const auto& rgb = positionColors[static_cast<size_t> (position)];

			colour = { rgb[0], rgb[1], rgb[2], 1.0f };
		    }

		    if (alpha) {
			colour[3] = mesh.uvW[v] - 1.0f;
		    }

		    mesh.colors.insert (mesh.colors.end (), colour.begin (), colour.end ());

		    const auto further
			= line >= 0 ? furtherColors.find (static_cast<size_t> (line)) : furtherColors.end ();

		    if (further != furtherColors.end ()) {
			mesh.moreColors.resize (further->second.size () / 4);

			for (size_t set = 0; set < mesh.moreColors.size (); set++) {
			    mesh.moreColors[set].resize (sources.size () * 4, 1.0f);
			    std::copy_n (&further->second[set * 4], 4, &mesh.moreColors[set][v * 4]);
			}
		    }
		    model.hasVertexAlpha = model.hasVertexAlpha || !(colour[3] >= 1.0f);
		}

		model.hasVertexColors = true;
	    }
	}

	void readGroup (std::istringstream& words) {
	    std::string id;

	    std::getline (words >> std::ws, id);

	    const auto split = id.find_last_of (' ');
	    const uint64_t format = std::stoull (id.substr (split + 1));

	    id.resize (split);
	    currentGroup = { groupOrder.emplace (id, groupOrder.size ()).first->second, format };
	    groupTag = std::to_string (currentGroup.first) + ' ' + std::to_string (format);
	}

	void readMaterial (std::istringstream& words) {
	    std::string name;

	    std::getline (words >> std::ws, name);
	    trimLineEnd (name);
	    nameMaterial (name);
	}

	void nameMaterial (const std::string& name) {
	    material = name;

	    if (mode != ObjMode::Compiler) {
		return;
	    }

	    const auto known = model.materials.find (material);

	    if (known != model.materials.end () && !known->second.texture.empty ()) {
		const std::string stem = fileStem (known->second.texture);

		model.textureOfMaterial[stem] = known->second.texture;
		material = stem;
	    } else if (!material.empty ()) {
		// the compiler names a material without a picture by its name's stem too: "Material.001" is "Material"
		material = fileStem (material);
	    }
	}

	[[nodiscard]] ListSizes sizes () const {
	    return { positions.size (), textures.size (),    normals.size (),
		     textures2.size (), tangentList.size (), cornerColors.size () };
	}

	void readFace (std::istringstream& words) {
	    std::vector<Corner> face;
	    std::string token;

	    while (words >> token) {
		face.push_back (corner (token, sizes ()));
	    }

	    // the vertices of a file's own faces can come behind them
	    if (inLibrary) {
		libraryFaces.emplace_back (material, std::move (face));

		return;
	    }

	    std::ranges::for_each (face, [this] (Corner& one) { keepWithin (one, sizes ()); });
	    addFace (face);
	}

	void addLibraryFaces () {
	    for (auto& [name, face] : libraryFaces) {
		std::ranges::for_each (face, [this] (Corner& one) { keepWithin (one, sizes ()); });
		material = name;
		addFace (face);
	    }
	}

	void addFace (const std::vector<Corner>& face) {
	    const std::string groupKey = groupTag.empty () ? material : material + "\x02" + groupTag;

	    if (face.size () < 3) {
		if (!groupTag.empty ()) {
		    mixed.insert (groupKey);
		}

		return;
	    }

	    if (!meshOf.count (groupKey)) {
		meshOf[groupKey] = model.meshes.size ();
		model.meshes.push_back ({ material, {}, {} });

		if (!groupTag.empty ()) {
		    model.meshes.back ().group = groupKey;
		}

		meshOrder.push_back (currentGroup);
	    }

	    ObjMesh& mesh = model.meshes[meshOf[groupKey]];
	    std::vector<uint32_t> ids;

	    ids.reserve (face.size ());
	    for (const Corner& c : face) {
		ids.push_back (cornerVertex (mesh, groupKey, c));
	    }

	    addTriangles (mesh, groupKey, ids);
	}

	// the vertex of a corner; the compiler's mode makes a vertex of every corner (the triangulation only writes new
	// faces over them, a quad's two triangles share two vertices) and merges the identical ones at the end
	uint32_t cornerVertex (ObjMesh& mesh, const std::string& groupKey, const Corner& c) {
	    auto& dedupe = made[groupKey];
	    const auto found = dedupe.find (c);

	    if (mode != ObjMode::Compiler && found != dedupe.end ()) {
		return found->second;
	    }

	    const auto id = static_cast<uint32_t> (mesh.vertices.size () / 12);
	    float vertex[12] = { 0 };

	    std::copy (
		positions[static_cast<size_t> (c.position)].begin (),
		positions[static_cast<size_t> (c.position)].end (), vertex
	    );

	    if (c.normal >= 0) {
		std::copy (
		    normals[static_cast<size_t> (c.normal)].begin (), normals[static_cast<size_t> (c.normal)].end (),
		    vertex + 3
		);
	    }

	    vertex[10] = c.texture >= 0 ? textures[static_cast<size_t> (c.texture)][0] : 0.0f;
	    vertex[11] = c.texture >= 0 ? 1.0f - textures[static_cast<size_t> (c.texture)][1]
					: (mode == ObjMode::Compiler ? 1.0f : 0.0f);

	    if (c.tangent >= 0 && c.bitangent >= 0) {
		mesh.givenTangents.push_back (tangentList[static_cast<size_t> (c.tangent)]);
		mesh.givenBitangents.push_back (bitangentList[static_cast<size_t> (c.bitangent)]);
	    }

	    hasTexture[groupKey].push_back (c.texture >= 0);
	    mesh.rawV.push_back (c.texture >= 0 ? textures[static_cast<size_t> (c.texture)][1] : 0.0f);
	    mesh.uv2.push_back (c.texture2 >= 0 ? textures2[static_cast<size_t> (c.texture2)][0] : 0.0f);
	    mesh.uv2.push_back (c.texture2 >= 0 ? textures2[static_cast<size_t> (c.texture2)][1] : 0.0f);
	    mesh.uvW.push_back (c.texture >= 0 ? textures[static_cast<size_t> (c.texture)][2] : 0.0f);
	    colorSources[groupKey].emplace_back (c.position, c.color);
	    mesh.vertices.insert (mesh.vertices.end (), vertex, vertex + 12);
	    hasNormal[groupKey].push_back (c.normal < 0);
	    dedupe[c] = id;

	    return id;
	}

	// the compiler's mode triangulates the face the way its encoder does, the library mode fans it
	void addTriangles (ObjMesh& mesh, const std::string& groupKey, const std::vector<uint32_t>& ids) {
	    if (mode == ObjMode::Compiler) {
		if (ids.size () > 3) {
		    mesh.polygons = true;
		}

		for (const auto& triangle : triangulateFace (ids, mesh.vertices, encoders[groupKey])) {
		    mesh.indices.insert (mesh.indices.end (), triangle.begin (), triangle.end ());
		}

		return;
	    }

	    for (size_t i = 1; i + 1 < ids.size (); i++) {
		mesh.indices.insert (mesh.indices.end (), { ids[0], ids[i], ids[i + 1] });
	    }
	}

	void orderMeshesByGroup () {
	    std::vector<size_t> sorted (model.meshes.size ());

	    for (size_t i = 0; i < sorted.size (); i++) {
		sorted[i] = i;
	    }

	    std::stable_sort (sorted.begin (), sorted.end (), [this] (size_t a, size_t b) {
		return meshOrder[a] < meshOrder[b];
	    });

	    std::vector<ObjMesh> ordered;

	    ordered.reserve (sorted.size ());
	    for (const size_t i : sorted) {
		ordered.push_back (std::move (model.meshes[i]));
	    }

	    model.meshes = std::move (ordered);
	}
    };
}

ObjModel parseObj (const std::string& obj, const std::string& mtl, ObjMode mode) {
    return ObjParser (mode).parse (obj, mtl);
}

namespace {
    // 32 bit indices for a mesh of more than 65535 vertices, else 16 bit
    void appendIndices (std::vector<uint8_t>& out, const std::vector<uint32_t>& indices, const bool wide) {
	for (const uint32_t index : indices) {
	    if (wide) {
		put32 (out, index);
	    } else {
		put16 (out, static_cast<uint16_t> (index));
	    }
	}
    }
}

namespace {
    // the file head every static model has (magic, the vertex format and 1 words, the mesh count), the meshes through
    // `writeMesh (out, mesh, wide)` and the closing zero
    template <typename WriteMesh>
    std::vector<uint8_t>
    compileStaticMeshes (const ObjModel& model, const char* magic, uint32_t format, WriteMesh&& writeMesh) {
	if (model.meshes.empty ()) {
	    throw std::runtime_error ("the model has no meshes");
	}

	std::vector<uint8_t> out;

	putText (out, magic);
	put32 (out, format);
	put32 (out, 1);
	put32 (out, static_cast<uint32_t> (model.meshes.size ()));

	for (const ObjMesh& mesh : model.meshes) {
	    writeMesh (out, mesh, mesh.vertices.size () / 12 > 65535);
	}

	out.push_back (0);

	return out;
    }
}

std::vector<uint8_t>
compileStaticModel (const ObjModel& model, const std::function<std::string (const std::string&)>& materialPath) {
    return compileStaticMeshes (
	model, "MDLV0014", 0xf, [&materialPath] (std::vector<uint8_t>& out, const ObjMesh& mesh, bool wide) {
	    putText (out, materialPath (mesh.material));
	    put32 (out, wide ? 1u : 0u);
	    put32 (out, static_cast<uint32_t> (mesh.vertices.size () * sizeof (float)));

	    for (const float value : mesh.vertices) {
		putFloat (out, value);
	    }

	    put32 (out, static_cast<uint32_t> (mesh.indices.size () * (wide ? 4 : 2)));

	    appendIndices (out, mesh.indices, wide);
	}
    );
}

uint32_t packVertexColor (const float* rgba) {
    uint32_t packed = 0;

    for (int channel = 3; channel >= 0; channel--) {
	const float value = std::clamp (rgba[channel] * 255.0f, 0.0f, 255.0f);

	packed = packed << 8 | static_cast<uint8_t> (static_cast<int> (value));
    }

    return packed;
}

std::vector<uint8_t> compileStaticModel26 (
    const ObjModel& model, const std::function<std::string (const std::string&)>& materialPath, bool vertexColors,
    bool separatedTrs
) {
    const uint32_t format = vertexColors ? 0x800000fu : 0xfu;
    std::vector<uint8_t> out = compileStaticMeshes (
	model, "MDLV0026", format,
	[&materialPath, format, vertexColors] (std::vector<uint8_t>& out, const ObjMesh& mesh, bool wide) {
	    // the original writes no negative zero but in texture coordinates
	    const auto putCoordinate = [&out] (const float value) { putFloat (out, value == 0.0f ? 0.0f : value); };
	    const size_t count = mesh.vertices.size () / 12;
	    const bool coloured = mesh.colors.size () == count * 4;

	    putText (out, materialPath (mesh.material));
	    put32 (out, wide ? 1u : 0u);

	    // the box of the mesh's own vertices (a real model with several materials shows it; the cube cases of the
	    // old tests had a box that every material spanned)
	    float low[3] = { std::numeric_limits<float>::max (), std::numeric_limits<float>::max (),
			     std::numeric_limits<float>::max () };
	    float high[3] = { std::numeric_limits<float>::lowest (), std::numeric_limits<float>::lowest (),
			      std::numeric_limits<float>::lowest () };

	    for (size_t v = 0; v + 11 < mesh.vertices.size (); v += 12) {
		for (size_t axis = 0; axis < 3; axis++) {
		    low[axis] = std::min (low[axis], mesh.vertices[v + axis]);
		    high[axis] = std::max (high[axis], mesh.vertices[v + axis]);
		}
	    }

	    for (const float value : { low[0], low[1], low[2], high[0], high[1], high[2] }) {
		putCoordinate (value);
	    }

	    put32 (out, format);
	    put32 (out, static_cast<uint32_t> (count * (vertexColors ? 52 : 48)));

	    for (size_t v = 0; v < count; v++) {
		for (size_t k = 0; k < 12; k++) {
		    const float value = mesh.vertices[v * 12 + k];

		    k >= 10 ? putFloat (out, value) : putCoordinate (value);
		}

		if (vertexColors) {
		    put32 (out, coloured ? packVertexColor (&mesh.colors[v * 4]) : 0xffffffffu);
		}
	    }

	    put32 (out, static_cast<uint32_t> (mesh.indices.size () * (wide ? 4 : 2)));

	    appendIndices (out, mesh.indices, wide);

	    out.insert (out.end (), 6, 0);
	}
    );

    // version 26's model tail (flags, appearance groups, billboards: none) comes before the closing byte; flag 2 is
    // the options file's separatedtrs
    out.insert (out.end () - 1, 8, 0);
    out[out.size () - 9] = separatedTrs ? 2 : 0;

    return out;
}

namespace Parts {
    std::vector<std::array<uint32_t, 3>>
    triangulate (const std::vector<uint32_t>& ids, const std::vector<float>& vertices, uint32_t& last) {
	NgonEncoder encoder;

	encoder.last = last;

	auto out = triangulateFace (ids, vertices, encoder);

	last = encoder.last;

	return out;
    }

    void finish (
	ObjMesh& mesh, const std::vector<bool>& flat, const std::vector<bool>& textured, std::vector<uint32_t>* remap,
	std::vector<std::array<float, 3>>* bitangents, bool normalizeOutput
    ) {
	finishMesh (mesh, flat, textured, remap, bitangents, normalizeOutput);
    }

    void normalizeReciprocal (float* v) { normalize3r (v); }
}
}
