#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "WallpaperEngine/Render/Objects/PuppetClipping.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"
#include "WallpaperEngine/Render/Objects/PuppetRig.h"

using namespace WallpaperEngine::Render::Objects;

namespace {
constexpr uint32_t SKINNED = 0x1 | 0x800000 | 0x1000000 | 0x8;

struct Builder {
    std::vector<char> bytes;

    void u8 (uint8_t value) { bytes.push_back (static_cast<char> (value)); }

    void u32 (uint32_t value) {
	for (int shift = 0; shift < 32; shift += 8) {
	    bytes.push_back (static_cast<char> (value >> shift));
	}
    }

    void f32 (float value) { u32 (std::bit_cast<uint32_t> (value)); }

    void text (const std::string& value) {
	bytes.insert (bytes.end (), value.begin (), value.end ());
	bytes.push_back ('\0');
    }

    [[nodiscard]] size_t size () const { return bytes.size (); }
};

struct Options {
    int version = 23;
    uint32_t format = SKINNED;
    uint32_t flags = 0;
    std::string material = "materials/puppet.json";
    size_t padding = 0;
    std::vector<uint16_t> indices = { 0, 1, 2 };
    std::optional<uint32_t> auxBytes;
    std::vector<std::array<uint32_t, 4>> parts;
    std::vector<std::pair<std::vector<uint32_t>, std::vector<uint32_t>>> records;
    bool skeleton = false;
    bool attachmentsFirst = false;
    // v26: the flags of the block after the meshes (4 and 8 add their records), one group of mesh lists
    uint32_t modelFlags = 0;
};

struct Fixture {
    std::vector<char> bytes;
    size_t vertices = 0;
    size_t indexEnd = 0;
    size_t skeleton = 0;
    size_t sections = 0;
};

uint32_t strideOf (uint32_t format) {
    struct Field {
	uint32_t bit;
	uint32_t bytes;
    };

    constexpr std::array<Field, 6> fields
	= { { { 0x1, 12 }, { 0x2, 12 }, { 0x800000, 16 }, { 0x1000000, 16 }, { 0x8, 8 }, { 0x8000, 16 } } };
    uint32_t stride = 0;

    for (const auto& field : fields) {
	stride += (format & field.bit) != 0 ? field.bytes : 0;
    }

    return stride;
}

// one three-vertex mesh as WE's resource compiler writes it
Fixture puppet (const Options& options = {}) {
    Builder out;
    Fixture fixture;
    const std::string tag
	= "MDLV" + std::string (options.version < 10 ? "000" : "00") + std::to_string (options.version);

    out.text (tag);
    out.u32 (options.format);
    out.u32 (1);
    out.u32 (1);
    out.text (options.material);
    out.u32 (options.flags);

    if (options.flags & 2) {
	out.u32 (1);
    }

    if (options.version >= 17) {
	for (int i = 0; i < 6; i++) {
	    out.f32 (static_cast<float> (i));
	}
    }

    if (options.version >= 15) {
	out.u32 (options.format);
    }

    const uint32_t stride = strideOf (options.format) + static_cast<uint32_t> (options.padding);
    out.u32 (stride * 3);
    fixture.vertices = out.size ();

    for (int vertex = 0; vertex < 3; vertex++) {
	out.f32 (vertex == 1 ? 100.0f : 0.0f);
	out.f32 (vertex == 2 ? 100.0f : 0.0f);
	out.f32 (0.0f);

	if (options.format & 0x2) {
	    out.f32 (0.0f);
	    out.f32 (0.0f);
	    out.f32 (1.0f);
	}

	if (options.format & 0x800000) {
	    out.u32 (0);
	    out.u32 (1);
	    out.u32 (0);
	    out.u32 (0);
	}

	if (options.format & 0x1000000) {
	    for (const float value : { 0.25f, 0.75f, 0.0f, 0.0f }) {
		out.f32 (value);
	    }
	}

	for (size_t i = 0; i < options.padding; i++) {
	    out.u8 (0);
	}

	if (options.format & 0x8) {
	    out.f32 (vertex == 1 ? 1.0f : 0.0f);
	    out.f32 (vertex == 2 ? 1.0f : 0.0f);
	}

	if (options.format & 0x8000) {
	    out.f32 (1.0f);
	    out.f32 (1.0f);
	    out.f32 (1.0f);
	    out.f32 (1.0f);
	}
    }

    out.u32 (static_cast<uint32_t> (options.indices.size () * sizeof (uint16_t)));

    for (const uint16_t index : options.indices) {
	out.u8 (index & 0xFF);
	out.u8 (index >> 8);
    }

    fixture.indexEnd = out.size ();

    if (options.version >= 21) {
	out.u8 (options.auxBytes.has_value () ? 1 : 0);

	if (options.auxBytes.has_value ()) {
	    out.u32 (0);
	    out.u32 (*options.auxBytes);

	    for (uint32_t i = 0; i < *options.auxBytes / 4; i++) {
		out.f32 (static_cast<float> (i));
	    }
	}

	out.u8 (options.parts.empty () ? 0 : 1);

	if (!options.parts.empty ()) {
	    out.u32 (static_cast<uint32_t> (options.parts.size () * 16));

	    for (const auto& part : options.parts) {
		for (const uint32_t value : part) {
		    out.u32 (value);
		}
	    }
	}
    }

    if (options.version >= 23) {
	out.u32 (static_cast<uint32_t> (options.records.size ()));

	for (const auto& [targets, sources] : options.records) {
	    out.u32 (0);
	    out.u32 (0);
	    out.text ("masks/clip");
	    out.u32 (0);

	    for (const auto* list : { &targets, &sources }) {
		out.u32 (static_cast<uint32_t> (list->size ()));

		for (const uint32_t part : *list) {
		    out.u32 (part);
		}
	    }
	}
    }

    if (options.version >= 26) {
	out.u32 (options.modelFlags);
	out.u32 (1);
	out.bytes.push_back (static_cast<char> (0xFF));
	out.bytes.push_back (static_cast<char> (0xFF));
	out.u32 (2);
	out.u32 (1);
	out.u32 (0);
	out.u32 (2);
	out.u32 (0);
	out.u32 (0);

	if (options.modelFlags & 4) {
	    out.u32 (1);

	    for (int i = 0; i < 35; i++) {
		out.u32 (0);
	    }
	}

	if (options.modelFlags & 8) {
	    out.u32 (1);
	    out.u32 (7);
	    out.u32 (0);
	    out.text ("set");
	    out.u32 (0);
	    out.u8 (0);
	    out.u8 (0);
	    out.u8 (0);
	    out.u8 (0);
	    out.u32 (1);
	    out.u32 (9);
	    out.u32 (0);
	    out.text ("entry");

	    for (int i = 0; i < 5; i++) {
		out.f32 (1.0f);
	    }

	    for (int list = 0; list < 2; list++) {
		out.u32 (1);
		out.u32 (0);
	    }
	}
    }

    fixture.sections = out.size ();

    if (options.attachmentsFirst) {
	out.text ("MDAT0001");
	out.u32 (static_cast<uint32_t> (out.size () + sizeof (uint32_t) * 2));
	out.u32 (0);
    }

    fixture.skeleton = out.size ();

    if (options.skeleton) {
	out.text ("MDLS0001");
	out.u32 (0);
	out.u32 (1);
	out.u32 (0);
	out.u32 (0xFFFFFFFF);
	out.u32 (64);

	for (int i = 0; i < 16; i++) {
	    out.f32 (i % 5 == 0 ? 1.0f : 0.0f);
	}

	out.text ("");
    } else {
	out.u8 (0);
    }

    fixture.bytes = std::move (out.bytes);
    return fixture;
}
}

TEST_CASE ("The first puppet mesh is read from its header") {
    for (const int version : { 13, 15, 17, 21, 23 }) {
	INFO ("MDLV" << version);

	const auto fixture = puppet ({ .version = version });
	const auto mesh = readPuppetMeshFile (fixture.bytes);

	REQUIRE (mesh.has_value ());
	CHECK (mesh->version == version);
	CHECK (mesh->layout.vertexStride == 52);
	CHECK (mesh->layout.block.headerOffset + 8 == fixture.vertices);
	CHECK (mesh->indexEnd == fixture.indexEnd);
	REQUIRE (mesh->positions.size () == 9);
	CHECK (mesh->positions[3] == 100.0f);
	CHECK (mesh->positions[7] == 100.0f);
	CHECK (mesh->texcoords[2] == 1.0f);
	CHECK (mesh->indices == std::vector<uint16_t> { 0, 1, 2 });
	REQUIRE (mesh->blendIndices.size () == 3);
	CHECK (mesh->blendIndices[2].y == 1);
	CHECK (mesh->blendWeights[2].y == 0.75f);
	CHECK (mesh->warnings.empty ());
    }
}

TEST_CASE ("MDLS bytes in a material name or the vertices don't frame the skeleton") {
    const auto withName = puppet ({ .material = "materials/MDLS_embedded.json" });

    CHECK (findPuppetSkeleton (withName.bytes) == withName.bytes.size ());

    const auto withSkeleton = puppet ({ .material = "materials/MDLS_embedded.json", .skeleton = true });

    CHECK (findPuppetSkeleton (withSkeleton.bytes) == withSkeleton.skeleton);

    auto inVertices = puppet ({ .padding = 4, .skeleton = true });
    const uint32_t stride = 56;

    for (int vertex = 0; vertex < 3; vertex++) {
	std::copy_n (
	    "MDLS", 4, inVertices.bytes.begin () + static_cast<long> (inVertices.vertices) + vertex * stride + 44
	);
    }

    CHECK (findPuppetSkeleton (inVertices.bytes) == inVertices.skeleton);

    const auto mesh = readPuppetMeshFile (withSkeleton.bytes);
    REQUIRE (mesh.has_value ());
    CHECK (mesh->skeleton == withSkeleton.skeleton);
    CHECK (mesh->meshCount == 1);
}

TEST_CASE ("MDLS is found among the sections after the meshes in any order") {
    const auto later = puppet ({ .skeleton = true, .attachmentsFirst = true });

    REQUIRE (later.skeleton > later.sections);
    CHECK (findPuppetSkeleton (later.bytes) == later.skeleton);
    CHECK (findMdlSection (later.bytes, later.sections, "MDAT") == later.sections);
    CHECK_FALSE (findMdlSection (later.bytes, later.sections, "MDLA").has_value ());

    const auto mesh = readPuppetMeshFile (later.bytes);
    REQUIRE (mesh.has_value ());
    CHECK (mesh->skeleton == later.skeleton);
    CHECK (mesh->sections == later.sections);

    PuppetRig rig;
    REQUIRE_NOTHROW (rig.load (later.bytes, mesh->sections, mesh->meshCount, "test"));
    CHECK (rig.bones.size () == 1);

    const auto first = puppet ({ .skeleton = true });
    CHECK (readPuppetMeshFile (first.bytes)->sections == first.skeleton);
}

TEST_CASE ("WE 2.9 models (MDLV0026) find their skeleton past the block after the meshes") {
    for (const uint32_t flags : { 0u, 4u, 8u, 12u }) {
	CAPTURE (flags);
	const auto model = puppet ({ .version = 26, .skeleton = true, .modelFlags = flags });

	CHECK (readMdlvMeshes (model.bytes).end == model.sections);
	CHECK (findPuppetSkeleton (model.bytes) == model.skeleton);

	PuppetRig rig;
	REQUIRE_NOTHROW (rig.load (model.bytes, model.sections, 1, "test"));
	CHECK (rig.bones.size () == 1);
    }
}

namespace {
// one bone clip: two samples of the bone track, then everything a v6 clip has after it, and v7's typed blocks
void appendClip (Builder& out, int version, uint64_t id, uint32_t frames, uint32_t flags, bool block) {
    out.u32 (static_cast<uint32_t> (id));
    out.u32 (0);
    out.text ("clip");
    out.text ("loop");
    out.f32 (30.0f);
    out.u32 (frames);
    out.u32 (flags);
    out.u32 (1);
    out.u32 (0);

    const uint32_t samples = frames + ((version >= 7 && (flags & 0xC) != 0) ? 0 : 1);
    out.u32 (samples * 9 * 4);

    for (uint32_t sample = 0; sample < samples * 9; sample++) {
	out.f32 (sample % 9 >= 6 ? 1.0f : 0.0f);
    }

    out.u32 (0);
    out.u8 (0);
    out.u8 (0);

    for (int i = 0; i < 6; i++) {
	out.f32 (0.0f);
    }

    out.u8 (0);
    out.u32 (0);

    if (version >= 7) {
	out.u32 (block ? 1 : 0);

	if (block) {
	    out.u32 (3);
	    out.u32 (1);
	    out.u32 (4);
	    out.u32 (0);
	}
    }
}

PuppetRig rigWithClips (int version) {
    auto model = puppet ({ .version = 26, .skeleton = true, .modelFlags = 4 });
    Builder out;
    out.bytes = model.bytes;

    const auto mdla = static_cast<uint32_t> (out.size ());
    std::memcpy (out.bytes.data () + model.skeleton + 9, &mdla, sizeof (mdla));

    out.text (version >= 7 ? "MDLA0007" : "MDLA0006");
    const size_t endAt = out.size ();
    out.u32 (0);
    out.u32 (2);
    appendClip (out, version, 5, 2, 4, true);
    appendClip (out, version, 6, 1, 0, false);

    if (version >= 7) {
	out.u32 (0);
    }

    const auto end = static_cast<uint32_t> (out.size ());
    std::memcpy (out.bytes.data () + endAt, &end, sizeof (end));

    PuppetRig rig;
    rig.load (out.bytes, model.sections, 1, "test");
    return rig;
}
}

TEST_CASE ("MDLA v7 clips with flag 4 store frameCount samples and wrap to the first, typed blocks are skipped") {
    const auto rig = rigWithClips (7);

    REQUIRE (rig.clips.size () == 2);
    CHECK (rig.clips[0].id == 5);
    CHECK (rig.clips[0].flags == 4);
    CHECK (rig.clips[0].boneTracks[0].size () == 2);
    CHECK (puppetSampleCount (rig.clips[0]) == 2);
    CHECK (puppetNextSample (rig.clips[0], 0) == 1);
    CHECK (puppetNextSample (rig.clips[0], 1) == 0);

    CHECK (rig.clips[1].id == 6);
    CHECK (rig.clips[1].boneTracks[0].size () == 2);
    CHECK (puppetNextSample (rig.clips[1], 1) == 1);
}

TEST_CASE ("Before MDLA v7 the clip flags 4 and 8 are dropped and every clip has frameCount + 1 samples") {
    const auto rig = rigWithClips (6);

    REQUIRE (rig.clips.size () == 2);
    CHECK (rig.clips[0].flags == 0);
    CHECK (rig.clips[0].boneTracks[0].size () == 3);
    CHECK (puppetNextSample (rig.clips[0], 2) == 2);
}

TEST_CASE ("A v7 clip with flag 8 holds its last sample") {
    PuppetAnimationClip clip;
    clip.frameCount = 3;
    clip.flags = 8;

    CHECK (puppetSampleCount (clip) == 3);
    CHECK (puppetNextSample (clip, 1) == 2);
    CHECK (puppetNextSample (clip, 2) == 2);
}

TEST_CASE ("Meshes the header doesn't describe fall back to the stride search") {
    const auto colourLast = puppet ({ .format = SKINNED | 0x8000 });
    auto mesh = readPuppetMeshFile (colourLast.bytes);

    REQUIRE (mesh.has_value ());
    CHECK_FALSE (mesh->declaredLayout);

    const auto padded = puppet ({ .padding = 4 });
    mesh = readPuppetMeshFile (padded.bytes);

    REQUIRE (mesh.has_value ());
    CHECK_FALSE (mesh->declaredLayout);
    CHECK (mesh->indices.size () == 3);

    const auto declared = puppet ();
    mesh = readPuppetMeshFile (declared.bytes);

    REQUIRE (mesh.has_value ());
    CHECK (mesh->declaredLayout);
    CHECK (mesh->flags == 0);
    CHECK (mesh->format == SKINNED);
}

TEST_CASE ("Broken puppet meshes are refused without throwing") {
    const auto good = puppet ();

    const auto pastEnd = puppet ({ .indices = { 0, 1, 7 } });
    CHECK_NOTHROW (readPuppetMeshFile (pastEnd.bytes));
    CHECK_FALSE (readPuppetMeshFile (pastEnd.bytes).has_value ());

    for (const size_t length : { size_t (0), size_t (5), size_t (40), good.vertices + 20, good.indexEnd - 1 }) {
	INFO ("cut at " << length);
	const std::vector<char> cut (good.bytes.begin (), good.bytes.begin () + static_cast<long> (length));

	CHECK_NOTHROW (readPuppetMeshFile (cut));
	CHECK_NOTHROW (findPuppetSkeleton (cut));
    }

    for (size_t length = 1; length <= 12; length++) {
	INFO ("prefix of " << length);
	const std::vector<char> prefix (good.bytes.begin (), good.bytes.begin () + static_cast<long> (length));

	CHECK_NOTHROW (readPuppetMeshFile (prefix));
    }

    const std::string unterminated = "MDLV0023";
    const std::vector<char> digitsOnly (unterminated.begin (), unterminated.end ());
    CHECK_NOTHROW (readPuppetMeshFile (digitsOnly));
    CHECK_FALSE (readPuppetMeshFile (digitsOnly).has_value ());
}

TEST_CASE ("A header that declares more index bytes than the file holds is refused") {
    auto bytes = puppet ().bytes;
    const auto good = puppet ();

    const size_t countAt = good.indexEnd - 3 * sizeof (uint16_t) - sizeof (uint32_t);
    uint32_t declared = 0;
    std::memcpy (&declared, bytes.data () + countAt, sizeof (declared));
    REQUIRE (declared == 3 * sizeof (uint16_t));

    const uint32_t huge = 0xAFB8C39A;
    std::memcpy (bytes.data () + countAt, &huge, sizeof (huge));

    CHECK_NOTHROW (readPuppetMeshFile (bytes));
    CHECK_FALSE (readPuppetMeshFile (bytes).has_value ());
}

TEST_CASE ("The stride search of a damaged file gives up instead of trying every offset") {
    std::vector<char> bytes (8 * 1024 * 1024);
    const std::string tag ("MDLV0013");

    std::copy (tag.begin (), tag.end (), bytes.begin ());

    for (size_t offset = tag.size () + 1; offset + sizeof (uint32_t) <= bytes.size (); offset += sizeof (uint32_t)) {
	const uint32_t word = 600000;
	std::memcpy (bytes.data () + offset, &word, sizeof (word));
    }

    const auto start = std::chrono::steady_clock::now ();

    CHECK_NOTHROW (readPuppetMeshFile (bytes));

    const auto seconds = std::chrono::duration<double> (std::chrono::steady_clock::now () - start).count ();

    INFO ("took " << seconds << " s");
    CHECK (seconds < 20.0);
}

TEST_CASE ("Bad optional puppet data leaves the plain mesh") {
    const auto shortAux = puppet ({ .version = 21, .auxBytes = 12 });
    auto mesh = readPuppetMeshFile (shortAux.bytes);

    REQUIRE (mesh.has_value ());
    CHECK (mesh->auxPositions.empty ());
    CHECK (mesh->warnings.size () == 1);
    CHECK (mesh->positions.size () == 9);

    const auto aux = puppet ({ .version = 21, .auxBytes = 36 });
    mesh = readPuppetMeshFile (aux.bytes);

    REQUIRE (mesh.has_value ());
    CHECK (mesh->auxPositions.size () == 9);
    CHECK (mesh->auxPositions[8] == 8.0f);

    const auto badParts = puppet ({ .flags = 8, .parts = { { 0, 0, 0, 9 } } });
    mesh = readPuppetMeshFile (badParts.bytes);

    REQUIRE (mesh.has_value ());
    CHECK_THROWS (PuppetClipping::readParts (badParts.bytes, mesh->indexEnd, mesh->version, mesh->indices.size ()));

    const auto badRecord = puppet ({ .parts = { { 0, 0, 0, 3 } }, .records = { { { 0 }, { 4 } } } });
    mesh = readPuppetMeshFile (badRecord.bytes);

    REQUIRE (mesh.has_value ());
    CHECK_THROWS (PuppetClipping::read (badRecord.bytes, mesh->indexEnd, mesh->version, mesh->indices.size ()));

    const auto goodRecord = puppet ({ .parts = { { 0, 0, 0, 3 } }, .records = { { { 0 }, {} } } });
    const auto clipping = PuppetClipping::read (
	goodRecord.bytes, goodRecord.indexEnd, 23, readPuppetMeshFile (goodRecord.bytes)->indices.size ()
    );

    REQUIRE (clipping.has_value ());
    CHECK (clipping->records.size () == 1);

    auto cutSkeleton = puppet ({ .skeleton = true });
    cutSkeleton.bytes.resize (cutSkeleton.skeleton + 20);
    mesh = readPuppetMeshFile (cutSkeleton.bytes);

    REQUIRE (mesh.has_value ());
    CHECK (mesh->skeleton == cutSkeleton.skeleton);

    PuppetRig rig;
    CHECK_THROWS (rig.load (cutSkeleton.bytes, mesh->skeleton, mesh->meshCount, "cut.mdl"));
}
