#include "PuppetClipping.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>

using namespace WallpaperEngine::Render::Objects;

namespace {
class Reader {
public:
    Reader (const std::vector<char>& data, size_t offset) : m_data (data), m_offset (offset) { }

    template <typename T> T value () {
	if (m_offset + sizeof (T) > m_data.size ()) {
	    throw std::runtime_error ("puppet clipping data is cut short");
	}

	T result;
	std::memcpy (&result, m_data.data () + m_offset, sizeof (T));
	m_offset += sizeof (T);
	return result;
    }

    std::string string () {
	const auto* start = m_data.data () + m_offset;
	const auto* end = static_cast<const char*> (std::memchr (start, '\0', m_data.size () - m_offset));

	if (end == nullptr) {
	    throw std::runtime_error ("puppet clipping mask name is cut short");
	}

	m_offset += end - start + 1;
	return { start, end };
    }

    void skip (size_t bytes) {
	if (m_offset + bytes > m_data.size ()) {
	    throw std::runtime_error ("puppet clipping data is cut short");
	}

	m_offset += bytes;
    }

private:
    const std::vector<char>& m_data;
    size_t m_offset;
};

bool contains (const std::vector<uint32_t>& list, uint32_t value) {
    return std::find (list.begin (), list.end (), value) != list.end ();
}

// WE's step after reading the records: a record whose sources are all targets of another one is nested in it, a loop in
// that chain drops the link
void linkParents (std::vector<PuppetClipping::Record>& records) {
    if (records.size () <= 1) {
	return;
    }

    for (size_t index = 0; index < records.size (); index++) {
	auto& record = records[index];

	if (record.sources.empty ()) {
	    continue;
	}

	for (size_t other = 0; other < records.size (); other++) {
	    if (other == index) {
		continue;
	    }

	    const auto found = std::ranges::count_if (record.sources, [&] (uint32_t source) {
		return contains (records[other].targets, source);
	    });

	    if (static_cast<size_t> (found) == record.sources.size ()) {
		record.parent = static_cast<int> (other);
		break;
	    }
	}

	std::set<int> seen;
	for (int parent = record.parent; parent != -1; parent = records[parent].parent) {
	    if (!seen.insert (parent).second) {
		record.parent = -1;
		break;
	    }
	}
    }
}
}

namespace {
std::vector<PuppetClipping::Part> readPartRanges (Reader& reader, size_t indexCount) {
    std::vector<PuppetClipping::Part> parts;

    if (reader.value<uint8_t> () != 0) {
	reader.value<uint32_t> ();
	reader.skip (reader.value<uint32_t> ());
    }

    if (reader.value<uint8_t> () != 0) {
	const auto bytes = reader.value<uint32_t> ();

	for (uint32_t index = 0; index < bytes / 16; index++) {
	    const auto bone = reader.value<uint32_t> ();
	    const auto order = reader.value<uint32_t> ();
	    const auto first = reader.value<uint32_t> ();
	    const auto count = reader.value<uint32_t> ();

	    if (first > indexCount || count > indexCount - first) {
		throw std::runtime_error ("puppet part range is past the index buffer");
	    }

	    parts.push_back ({ .bone = bone, .order = order, .firstIndex = first, .indexCount = count });
	}

	reader.skip (bytes % 16);
    }

    return parts;
}
}

std::vector<PuppetClipping::Part>
PuppetClipping::readParts (const std::vector<char>& data, size_t offset, int version, size_t indexCount) {
    if (version < 21) {
	return {};
    }

    Reader reader (data, offset);
    return readPartRanges (reader, indexCount);
}

std::optional<PuppetClipping>
PuppetClipping::read (const std::vector<char>& data, size_t offset, int version, size_t indexCount) {
    if (version < 23) {
	return std::nullopt;
    }

    Reader reader (data, offset);
    PuppetClipping clipping;

    clipping.parts = readPartRanges (reader, indexCount);

    const auto count = reader.value<uint32_t> ();

    for (uint32_t index = 0; index < count; index++) {
	Record record;
	reader.value<uint64_t> ();
	record.mask = reader.string ();
	record.flags = reader.value<uint32_t> ();

	for (auto* list : { &record.targets, &record.sources }) {
	    const auto entries = reader.value<uint32_t> ();

	    for (uint32_t entry = 0; entry < entries; entry++) {
		const auto part = reader.value<uint32_t> ();

		// WE fails fast on these
		if (part >= clipping.parts.size ()) {
		    throw std::runtime_error ("puppet clipping record names a part that doesn't exist");
		}

		list->push_back (part);
	    }
	}

	clipping.records.push_back (std::move (record));
    }

    if (clipping.records.empty ()) {
	return std::nullopt;
    }

    linkParents (clipping.records);
    return clipping;
}

namespace {
constexpr uint32_t Target = 0x1;
constexpr uint32_t AtTargetsTarget = 0x4;
constexpr uint32_t Source = 0x8;

struct Entry {
    uint32_t record = 0;
    int firstTarget = INT_MAX;
    int firstSource = -1;
    int lastSource = -1;
    std::vector<uint32_t> maskParts;
    std::vector<uint32_t> targets;
};

// WE walks the parts in their drawing order and finds them in the records by range index, so everything
// below works on positions in that order
std::vector<PuppetClipping::Record>
recordsInDrawOrder (const std::vector<PuppetClipping::Record>& records, const std::vector<uint32_t>& order) {
    std::vector<uint32_t> positionOf (order.size (), 0);

    for (uint32_t position = 0; position < order.size (); position++) {
	positionOf[order[position]] = position;
    }

    std::vector<PuppetClipping::Record> ordered = records;

    for (auto& record : ordered) {
	for (auto* list : { &record.targets, &record.sources }) {
	    for (auto& part : *list) {
		part = positionOf[part];
	    }
	}
    }

    return ordered;
}

std::vector<uint32_t> partFlagsOf (const std::vector<PuppetClipping::Record>& ordered, const size_t partCount) {
    std::vector<uint32_t> partFlags (partCount, 0);

    for (const auto& record : ordered) {
	for (const auto part : record.targets) {
	    partFlags[part] |= Target;
	}

	for (const auto part : record.sources) {
	    partFlags[part] |= Source;
	}

	if (record.flags & PuppetClipping::AtTargets) {
	    for (const auto part : record.targets) {
		partFlags[part] |= AtTargetsTarget;
	    }
	}
    }

    return partFlags;
}

std::vector<Entry> entriesOf (
    const std::vector<PuppetClipping::Record>& ordered, const std::vector<uint32_t>& partFlags,
    std::map<uint32_t, uint32_t>& targetRecord, std::set<uint32_t>& hiddenSources
) {
    const auto partCount = static_cast<int> (partFlags.size ());
    std::vector<Entry> entries (ordered.size ());

    for (size_t index = 0; index < ordered.size (); index++) {
	const auto& record = ordered[index];
	auto& entry = entries[index];
	entry.record = static_cast<uint32_t> (index);

	for (int part = 0; part < partCount; part++) {
	    if ((partFlags[part] & Target) && contains (record.targets, part)) {
		entry.targets.push_back (part);
		entry.firstTarget = std::min (entry.firstTarget, part);
		targetRecord[part] = static_cast<uint32_t> (index);
	    }

	    if (contains (record.sources, part)) {
		if (entry.firstSource < 0) {
		    entry.firstSource = part;
		}

		entry.lastSource = part;

		if (record.flags & PuppetClipping::HideSources) {
		    hiddenSources.insert (part);
		}
	    }
	}

	// everything drawn between the first and the last source makes the mask, apart from the record's own targets
	for (int part = 0; part < partCount; part++) {
	    if (entry.firstSource <= part && entry.lastSource >= part && !contains (entry.targets, part)) {
		entry.maskParts.push_back (part);
	    }
	}
    }

    // a nested mask can only be drawn once its ancestors' sources are
    for (size_t index = 0; index < entries.size (); index++) {
	for (int parent = ordered[index].parent; parent != -1; parent = ordered[parent].parent) {
	    entries[index].lastSource = std::max (entries[index].lastSource, entries[parent].lastSource);
	}
    }

    std::ranges::stable_sort (entries, [] (const Entry& a, const Entry& b) { return a.firstTarget < b.firstTarget; });

    return entries;
}

class CommandWriter {
public:
    CommandWriter (
	PuppetClipping& clipping, const std::vector<uint16_t>& meshIndices,
	const std::vector<PuppetClipping::Record>& ordered
    ) : m_clipping (clipping), m_meshIndices (meshIndices), m_ordered (ordered) { }

    void add (const uint32_t part) { this->m_pending.push_back (part); }

    void flush () {
	if (this->m_pending.empty ()) {
	    return;
	}

	this->addDraw (this->m_pending);
	this->m_clipping.commands.push_back (PuppetClipping::PlainDraw);
	this->m_pending.clear ();
    }

    void drawMasked (const Entry& entry, const std::vector<uint32_t>& targets) {
	auto& commands = this->m_clipping.commands;
	std::vector<int> chain;
	for (int parent = this->m_ordered[entry.record].parent; parent != -1; parent = this->m_ordered[parent].parent) {
	    chain.push_back (parent);
	}

	this->m_maskDraws[entry.record] = this->addDraw (entry.maskParts);
	this->addDraw (targets);

	if (chain.empty ()) {
	    commands.push_back (PuppetClipping::Mask);
	} else {
	    commands.push_back (PuppetClipping::NestedMask);
	    commands.push_back (static_cast<int> (chain.size ()));

	    for (const auto parent : chain) {
		commands.push_back (parent);
		commands.push_back (this->m_maskDraws[parent]);
	    }
	}

	commands.push_back (static_cast<int> (entry.record));
    }

private:
    int addDraw (const std::vector<uint32_t>& list) {
	auto& clipping = this->m_clipping;
	PuppetClipping::Draw draw { .offset = static_cast<uint32_t> (clipping.indices.size ()), .count = 0 };

	for (const auto part : list) {
	    const auto index = clipping.order[part];
	    if (index < clipping.hidden.size () && clipping.hidden[index]) {
		continue;
	    }

	    const auto& range = clipping.parts[index];
	    clipping.indices.insert (
		clipping.indices.end (), this->m_meshIndices.begin () + range.firstIndex,
		this->m_meshIndices.begin () + range.firstIndex + range.indexCount
	    );
	    draw.count += range.indexCount;
	}

	clipping.draws.push_back (draw);
	return static_cast<int> (clipping.draws.size () - 1);
    }

    PuppetClipping& m_clipping;
    const std::vector<uint16_t>& m_meshIndices;
    const std::vector<PuppetClipping::Record>& m_ordered;
    std::vector<uint32_t> m_pending;
    std::map<uint32_t, int> m_maskDraws;
};
}

void PuppetClipping::build (const std::vector<uint16_t>& meshIndices) {
    const auto partCount = static_cast<int> (this->parts.size ());

    if (this->order.size () != this->parts.size ()) {
	this->order.resize (this->parts.size ());

	for (uint32_t index = 0; index < this->order.size (); index++) {
	    this->order[index] = index;
	}
    }

    const std::vector<Record> ordered = recordsInDrawOrder (this->records, this->order);
    const std::vector<uint32_t> partFlags = partFlagsOf (ordered, this->parts.size ());

    std::map<uint32_t, uint32_t> targetRecord;
    std::set<uint32_t> hiddenSources;
    const std::vector<Entry> entries = entriesOf (ordered, partFlags, targetRecord, hiddenSources);

    this->indices.clear ();
    this->draws.clear ();
    this->commands.clear ();

    CommandWriter writer (*this, meshIndices, ordered);

    for (int part = 0; part < partCount; part++) {
	const uint32_t flags = partFlags[part];

	if (!(flags & Target)) {
	    if (!hiddenSources.contains (part)) {
		writer.add (part);
	    }
	} else if (!(flags & (Source | AtTargetsTarget))) {
	    continue;
	}

	if (flags & Source) {
	    for (const auto& entry : entries) {
		if ((ordered[entry.record].flags & AtTargets) || entry.lastSource != part) {
		    continue;
		}

		writer.flush ();
		writer.drawMasked (entry, entry.targets);
	    }
	} else if (flags & AtTargetsTarget) {
	    // WE's loop looks up the first part every step, so every later part joins and draws again
	    const auto found = targetRecord.find (part);
	    if (found == targetRecord.end ()) {
		continue;
	    }

	    std::vector<uint32_t> targets;
	    for (int later = part; later < partCount; later++) {
		targets.push_back (later);
	    }

	    const auto entry = std::ranges::find (entries, found->second, &Entry::record);
	    if (entry != entries.end ()) {
		writer.flush ();
		writer.drawMasked (*entry, targets);
	    }
	}
    }

    writer.flush ();
}
