#include "TestSupport.h"
#include "WallpaperEngine/Render/Objects/CMesh.h"

#undef CHECK

#include <catch2/catch_test_macros.hpp>
#include <glm/gtc/epsilon.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "WallpaperEngine/Data/Builders/UserSettingBuilder.h"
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

    void u16 (uint16_t value) {
	bytes.push_back (static_cast<char> (value));
	bytes.push_back (static_cast<char> (value >> 8));
    }

    void u64 (uint64_t value) {
	u32 (static_cast<uint32_t> (value));
	u32 (static_cast<uint32_t> (value >> 32));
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

    constexpr std::array<Field, 7> fields = {
	{ { 0x1, 12 }, { 0x2, 12 }, { 0x800000, 16 }, { 0x1000000, 16 }, { 0x4000000, 8 }, { 0x8, 8 }, { 0x8000, 16 } }
    };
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

	if (options.format & 0x4000000) {
	    out.f32 (static_cast<float> (vertex));
	    out.f32 (static_cast<float> (vertex) * 0.5f);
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
	// its one appearance group names mesh 0 and selects no option (0xFFFF): hidden
	CHECK (readMdlvMeshes (model.bytes).shown == std::vector<bool> { false });
	CHECK (readMdlvMeshes (model.bytes).partChoices.size () == ((flags & 8) != 0 ? 1 : 0));
	CHECK (readMdlvMeshes (model.bytes).partOwners == std::vector<uint32_t> ((flags & 8) != 0 ? 1 : 0, 0u));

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

PuppetRig rigWithClips (int version, const std::function<void (Builder&)>& graph = {}) {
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

    if (version >= 7 && graph) {
	graph (out);
    } else if (version >= 7) {
	out.u32 (0);
	out.u32 (0);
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

// the layout resourcecompiler64 2.9 wrote for a probe model (state A with one entry and two exit events, a
// transition without target, a 2D blend animation with its triangle and outline)
static void appendGraph (Builder& out) {
    out.u32 (1);
    out.u64 (100);
    out.text ("main");
    out.u32 (0);
    out.u32 (1);
    out.u32 (2);
    out.u16 (2);

    out.u64 (300);
    out.text ("only");
    out.u32 (0);

    out.u64 (101);
    out.text ("A");
    out.u32 (0);
    out.f32 (2.5f);
    out.u32 (3);
    out.u32 (7);
    out.u32 (0);
    out.u16 (0);
    out.u16 (1);
    out.u16 (0);
    out.u8 (1);
    out.u8 (2);

    out.u64 (102);
    out.text ("B");
    out.u32 (0);
    out.f32 (1.0f);
    out.u32 (0);
    out.u32 (0);
    out.u32 (2);
    out.u16 (1);
    out.u16 (1);
    out.u16 (2);
    out.u8 (0);
    out.u8 (0);

    out.u64 (201);
    out.u32 (0);
    out.u32 (1);
    out.f32 (0.75f);
    out.f32 (0.5f);
    out.u32 (0);
    out.f32 (0.6f);
    out.f32 (0.4f);
    out.text ("");

    out.u64 (202);
    out.u32 (UINT32_MAX);
    out.u32 (0);
    out.f32 (0.3f);
    out.f32 (1.0f);
    out.u32 (0);
    out.f32 (0.0f);
    out.f32 (0.0f);
    out.text ("loop");

    out.text (R"({"lifecycle":"enter","name":"hi","state":"A","statemachine":"main"})");
    out.text (R"({"lifecycle":"exit","name":"bye","state":"A","statemachine":"main"})");
    out.text (R"({"lifecycle":"exit","name":"b2","state":"A","statemachine":"main"})");

    out.u32 (1);
    out.u64 (500);
    out.text ("speed");
    out.f32 (0.25f);
    out.f32 (-2.0f);
    out.f32 (3.0f);

    out.u32 (1);
    out.u64 (601);
    out.text ("plane");
    out.u32 (1);
    out.u32 (0);
    out.u32 (0);
    out.u32 (3);
    out.u32 (0);
    out.u32 (1);
    out.u32 (3);
    const std::array<std::array<float, 3>, 3> samples = { { { 1, 0.1f, 0.2f }, { 1, 0.4f, 0.9f }, { 0, 0.7f, 0.3f } } };
    for (const auto& sample : samples) {
	out.u32 (static_cast<uint32_t> (sample[0]));
	out.f32 (sample[1]);
	out.f32 (sample[2]);
    }
    for (const uint32_t corner : { 0u, 2u, 1u }) {
	out.u32 (corner);
    }
    for (const uint32_t index : { 0u, 2u, 2u, 1u, 1u, 0u }) {
	out.u32 (index);
    }
}

TEST_CASE ("MDLA v7 state machines and blend animations after the clips are read") {
    const auto rig = rigWithClips (7, appendGraph);
    REQUIRE (rig.clips.size () == 2);

    const auto& graph = rig.animationGraph;
    REQUIRE (graph.machines.size () == 1);
    const auto& machine = graph.machines[0];
    CHECK (machine.id == 100);
    CHECK (machine.name == "main");
    CHECK (machine.defaultTarget == 0);
    REQUIRE (machine.targets.size () == 1);
    CHECK (machine.targets[0].name == "only");
    CHECK (machine.targets[0].entryState == 0);

    REQUIRE (machine.states.size () == 2);
    CHECK (machine.states[0].playbackRate == 2.5f);
    CHECK (machine.states[0].minimumAdditionalRepetitions == 3);
    CHECK (machine.states[0].maximumAdditionalRepetitions == 7);
    CHECK (machine.states[0].entryEvents.size () == 1);
    REQUIRE (machine.states[0].exitEvents.size () == 2);
    CHECK (machine.states[0].exitEvents[1].find ("\"b2\"") != std::string::npos);
    CHECK (machine.states[1].flags == 2);
    CHECK (machine.states[1].firstTransition == 1);
    CHECK (machine.states[1].exitEvents.empty ());

    REQUIRE (machine.transitions.size () == 2);
    CHECK (machine.transitions[0].destination == 1);
    CHECK (machine.transitions[0].blendDuration == 0.75f);
    CHECK (machine.transitions[0].destinationOffset == 0.6f);
    CHECK (machine.transitions[0].exitOffset == 0.4f);
    CHECK (machine.transitions[1].target == -1);
    CHECK (machine.transitions[1].exitMarker == "loop");

    REQUIRE (graph.parameters.size () == 1);
    CHECK (graph.parameters[0].name == "speed");
    CHECK (graph.parameters[0].defaultValue == 0.25f);
    CHECK (graph.parameters[0].minimum == -2.0f);

    REQUIRE (graph.blendAnimations.size () == 1);
    const auto& blend = graph.blendAnimations[0];
    CHECK (blend.type == PuppetBlendAnimation::Type::Plane);
    CHECK (blend.parameterY == 0);
    REQUIRE (blend.samples.size () == 3);
    CHECK (blend.samples[2].clip == 0);
    CHECK (blend.samples[2].x == 0.7f);
    REQUIRE (blend.triangles.size () == 1);
    CHECK (blend.triangles[0] == std::array<uint32_t, 3> { 0, 2, 1 });
    REQUIRE (blend.outline.size () == 3);
    CHECK (blend.outline[1] == std::array<uint32_t, 2> { 2, 1 });
}

// wallpaper64 2.9.72 sub_14025DA80: a name is a clip's, else a blend animation's, an object goes through the scene's
// layer reader, which takes a state machine or a blend animation in place of the clip
TEST_CASE ("A script makes a model's animation layer from a blend animation or a state machine too") {
    using Json = WallpaperEngine::Data::JSON::JSON;
    auto rig = rigWithClips (7, appendGraph);
    const WallpaperEngine::Data::Model::Project project {};
    const auto create = [&] (const Json& animation) -> const PuppetActiveAnimation* {
	const auto serial = rig.createLayer (animation, Json (), false, project);

	return serial.has_value () ? rig.findLayer (*serial) : nullptr;
    };

    const auto* clip = create ("clip");
    REQUIRE (clip != nullptr);
    CHECK (clip->clip.id == 5);
    CHECK (clip->blendPlayer.blend == -1);

    const auto* blend = create ("plane");
    REQUIRE (blend != nullptr);
    CHECK (blend->blendPlayer.blend == 0);
    CHECK (blend->blendIn);

    const auto* named = create (Json { { "blendanimation", 601 } });
    REQUIRE (named != nullptr);
    CHECK (named->blendPlayer.blend == 0);

    const auto* machine = create (Json { { "statemachine", 100 } });
    REQUIRE (machine != nullptr);
    CHECK (machine->machine.has_value ());

    CHECK (create ("main") == nullptr);
    CHECK (create (Json { { "statemachine", 7 } }) == nullptr);
    CHECK (create (Json { { "animation", 5 }, { "statemachine", 100 } }) == nullptr);
    CHECK (create (Json { { "rate", 2 } }) == nullptr);
}

TEST_CASE ("A cut off MDLA v7 state machine list leaves the clips and no graph") {
    const auto rig = rigWithClips (7, [] (Builder& out) {
	out.u32 (1);
	out.u64 (100);
	out.text ("main");
	out.u32 (0);
	out.u32 (500);
    });

    CHECK (rig.clips.size () == 2);
    CHECK (rig.animationGraph.machines.empty ());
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
    CHECK (mesh->declaredLayout);
    CHECK (mesh->texcoords[2] == 1.0f);
    CHECK (mesh->blendWeights[2].y == 0.75f);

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

TEST_CASE ("WE 2.9 vertex layout: puppet shadow data after the blend weights, RGBA bytes of vertexcolors last") {
    constexpr uint32_t colours = 0x1 | 0x2 | 0x4 | 0x8 | 0x8000000;

    CHECK (CMesh::vertexStride (colours) == 52);
    CHECK (CMesh::vertexComponentOffset (colours, 0x8000000) == 48u);
    CHECK (CMesh::vertexComponentOffset (colours, 0x8) == 40u);
    CHECK (CMesh::vertexStride (SKINNED | 0x4000000) == 60);
    CHECK (CMesh::vertexComponentOffset (SKINNED | 0x4000000, 0x4000000) == 44u);
    CHECK (CMesh::vertexComponentOffset (SKINNED | 0x4000000, 0x8) == 52u);
}

TEST_CASE ("WE 2.9 puppet shadow data sits between the blend weights and the UVs") {
    const auto fixture = puppet ({ .format = SKINNED | 0x4000000 });
    const auto mesh = readPuppetMeshFile (fixture.bytes);

    REQUIRE (mesh.has_value ());
    CHECK (mesh->layout.vertexStride == 60);
    CHECK (mesh->declaredLayout);
    CHECK (mesh->texcoords[2] == 1.0f);
    CHECK (mesh->texcoords[5] == 1.0f);
    REQUIRE (mesh->blendIndices.size () == 3);
    CHECK (mesh->blendIndices[2].y == 1);
    CHECK (mesh->blendWeights[2].y == 0.75f);
    CHECK (mesh->shadowData == std::vector<float> { 0.0f, 0.0f, 1.0f, 0.5f, 2.0f, 1.0f });
}

TEST_CASE ("WE 2.9 bone shadow heights step from the parent by the MDLS order and add the animated shifts") {
    PuppetRig rig;
    rig.bones.resize (4);
    rig.bones[1].parent = 0;
    rig.bones[2].parent = 1;
    rig.bones[3].parent = 0;
    rig.boneDrawOrder = { 250, 300, 100, 250 };

    CHECK (rig.boneShadowHeights () == std::vector<float> { 2.5f, 3.5f, 2.5f, 3.5f });

    // a layer moved bone 1 by 50: it and its child shift by 0.5, untouched frames ignore the values
    rig.drawOrder = { 0.0f, 50.0f, 0.0f, 0.0f };
    CHECK (rig.boneShadowHeights () == std::vector<float> { 2.5f, 3.5f, 2.5f, 3.5f });
    rig.drawOrderTouched = true;
    CHECK (rig.boneShadowHeights () == std::vector<float> { 2.5f, 4.0f, 3.0f, 3.5f });

    rig.boneDrawOrder.pop_back ();
    CHECK (rig.boneShadowHeights ().empty ());
}

namespace {
// what resourcecompiler64 (WE 2.9.50) made of tools/wecompare/probes/osmodel.py's set_cycle (one node, three mesh
// choices, default 0, the clip picks 0, 1, 2, none at 0.5 fps) and billboard_axial (a plain quad and an axial
// billboard about the model's y axis)
const char* const OSMODEL_SET_CYCLE
    = "4d444c5630303236000f00000001000000030000006d6174657269616c732f6d6f64656c732f63302e6a736f6e00000000000000b4c20000"
      "c8c100000000000020c20000c841000000000f000000c00000000000b4c20000c8c10000000000000000000000000000803f0000803f0000"
      "000000000000000080bf0000000000000000000020c20000c8c10000000000000000000000000000803f0000803f00000000000000000000"
      "80bf0000803f000000000000b4c20000c8410000000000000000000000000000803f0000803f0000000000000000000080bf000000000000"
      "803f000020c20000c8410000000000000000000000000000803f0000803f0000000000000000000080bf0000803f0000803f0c0000000000"
      "010002000100030002000000000000006d6174657269616c732f6d6f64656c732f63312e6a736f6e00000000000000f0c10000c8c1000000"
      "000000a0410000c841000000000f000000c00000000000f0c10000c8c10000000000000000000000000000803f0000803f00000000000000"
      "00000080bf00000000000000000000a0410000c8c10000000000000000000000000000803f0000803f0000000000000000000080bf000080"
      "3f000000000000f0c10000c8410000000000000000000000000000803f0000803f0000000000000000000080bf000000000000803f0000a0"
      "410000c8410000000000000000000000000000803f0000803f0000000000000000000080bf0000803f0000803f0c00000000000100020001"
      "00030002000000000000006d6174657269616c732f6d6f64656c732f63322e6a736f6e00000000000000f0410000c8c1000000000000a042"
      "0000c841000000000f000000c00000000000f0410000c8c10000000000000000000000000000803f0000803f0000000000000000000080bf"
      "00000000000000000000a0420000c8c10000000000000000000000000000803f0000803f0000000000000000000080bf0000803f00000000"
      "0000f0410000c8410000000000000000000000000000803f0000803f0000000000000000000080bf000000000000803f0000a0420000c841"
      "0000000000000000000000000000803f0000803f0000000000000000000080bf0000803f0000803f0c000000000001000200010003000200"
      "00000000000002000000010000000000030000000100000000000000010000000100000001000000020000004d444c533030303400310400"
      "0001000000726f6f740001000000ffffffff400000000000803f000000000000000000000000000000000000803f00000000000000000000"
      "0000000000000000803f000000000000000000000000000000000000803f000000000000000000000000010000c8410000c8410000000000"
      "00803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f00000000000082c20000000000"
      "0000000000803f00004d444c413030303700720500000100000001000000000000006379636c65006c6f6f70000000003f04000000000000"
      "000100000000000000b40000000000000000000000000000000000000000000080000000000000803f0000803f0000803f00000000000000"
      "00000000000000000000000080000000000000803f0000803f0000803f000000000000000000000000000000000000008000000000000080"
      "3f0000803f0000803f0000000000000000000000000000000000000080000000000000803f0000803f0000803f0000000000000000000000"
      "000000000000000080000000000000803f0000803f0000803f000000000000000048c3000048c3000048c300004843000048430000484300"
      "00000000010000000100000001000000120000000100000000000000000001000200ffff00000000000000000000000000004d444c453030"
      "303200c3050000400000000000803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f00"
      "0000000000000000000000000000000000803f00";
const char* const OSMODEL_BILLBOARD_AXIAL
    = "4d444c5630303236000f00000001000000020000006d6174657269616c732f6d6f64656c732f63302e6a736f6e00000000000000a0c20000"
      "c8c1000000000000f0c10000c841000000000f000000c00000000000a0c20000c8c10000000000000000000000000000803f0000803f0000"
      "000000000000000080bf00000000000000000000f0c10000c8c10000000000000000000000000000803f0000803f00000000000000000000"
      "80bf0000803f000000000000a0c20000c8410000000000000000000000000000803f0000803f0000000000000000000080bf000000000000"
      "803f0000f0c10000c8410000000000000000000000000000803f0000803f0000000000000000000080bf0000803f0000803f0c0000000000"
      "010002000100030002000000000000006d6174657269616c732f6d6f64656c732f63315f62696c6c626f6172642e6a736f6e001000000066"
      "908ac266908ac266908ac20000a04266908a4266908a420f000002f00000000000f0410000c8c1000000000000f0410000c8c10000000000"
      "000000000000000000803f0000803f0000000000000000000080bf00000000000000000000a0420000c8c1000000000000a0420000c8c100"
      "00000000000000000000000000803f0000803f0000000000000000000080bf0000803f000000000000f0410000c841000000000000f04100"
      "00c8410000000000000000000000000000803f0000803f0000000000000000000080bf000000000000803f0000a0420000c8410000000000"
      "00a0420000c8410000000000000000000000000000803f0000803f0000000000000000000080bf0000803f0000803f0c0000000000020001"
      "0001000200030000000000000006000000020000000000010000000100000000000000000001000000010000000100000001000000010000"
      "0001000000010000000100000002000000000000000000803f000000000000000000000000000000000000803f0000000000000000000000"
      "00000000000000803f000000000000000000000000000000000000803f0000000000000000000000000000803f000000000000803f000000"
      "00000000000000000000000000000000000000000066908a424d444c5330303034008404000002000000726f6f740001000000ffffffff40"
      "0000000000803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f000000000000000000"
      "000000000000000000803f0073696465000100000000000000400000000000803f000000000000000000000000000000000000803f000000"
      "000000000000000000000000000000803f000000000000000000000000000000000000803f000000000000000000000000010000c8410000"
      "c841000000000000803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f000000000000"
      "5cc200000000000000000000803f0000a0420000c8410000a0420000803f000000000000000000000000000000000000803f000000000000"
      "000000000000000000000000803f000000000000000000000000000000000000803f00004d444c413030303700f605000001000000010000"
      "000000000069646c65006c6f6f70000000803f020000000000000002000000000000006c0000000000000000000000000000000000000000"
      "000080000000000000803f0000803f0000803f0000000000000000000000000000000000000080000000000000803f0000803f0000803f00"
      "00000000000000000000000000000000000080000000000000803f0000803f0000803f000000006c00000000000000000000000000000000"
      "00000000000080000000000000803f0000803f0000803f0000000000000000000000000000000000000080000000000000803f0000803f00"
      "00803f0000000000000000000000000000000000000080000000000000803f0000803f0000803f000000000000000048c3000048c3000048"
      "c300004843000048430000484300000000000100000001000000010000001800000002000000000000000000000000000100000000000000"
      "00000000000000000000000000004d444c45303030320087060000800000000000803f000000000000000000000000000000000000803f00"
      "0000000000000000000000000000000000803f000000000000000000000000000000000000803f0000803f00000000000000000000000000"
      "0000000000803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f00";

// tools/wecompare/probes/osmodel.py reparent_root through the real resourcecompiler64 2.9.50: node c hangs from a, then
// from b (typed block 2), root motion along x and y on c without a record
const char* const OSMODEL_REPARENT_ROOT
    = "4d444c5630303236000f00000001000000030000006d6174657269616c732f6d6f64656c732f63302e6a736f6e0000000000000096c20000"
      "70c100000000000034c200007041000000000f000000c0000000000096c2000070c10000000000000000000000000000803f0000803f0000"
      "000000000000000080bf0000000000000000000034c2000070c10000000000000000000000000000803f0000803f00000000000000000000"
      "80bf0000803f00000000000096c2000070410000000000000000000000000000803f0000803f0000000000000000000080bf000000000000"
      "803f000034c2000070410000000000000000000000000000803f0000803f0000000000000000000080bf0000803f0000803f0c0000000000"
      "010002000100030002000000000000006d6174657269616c732f6d6f64656c732f63312e6a736f6e000000000000003442000070c1000000"
      "000000964200007041000000000f000000c000000000003442000070c10000000000000000000000000000803f0000803f00000000000000"
      "00000080bf000000000000000000009642000070c10000000000000000000000000000803f0000803f0000000000000000000080bf000080"
      "3f0000000000003442000070410000000000000000000000000000803f0000803f0000000000000000000080bf000000000000803f000096"
      "42000070410000000000000000000000000000803f0000803f0000000000000000000080bf0000803f0000803f0c00000000000100020001"
      "00030002000000000000006d6174657269616c732f6d6f64656c732f63322e6a736f6e0000000000000088c20000004200000000000050c2"
      "00004042000000000f000000c0000000000088c2000000420000000000000000000000000000803f0000803f0000000000000000000080bf"
      "0000000000000000000050c2000000420000000000000000000000000000803f0000803f0000000000000000000080bf0000803f00000000"
      "000088c2000040420000000000000000000000000000803f0000803f0000000000000000000080bf000000000000803f000050c200004042"
      "0000000000000000000000000000803f0000803f0000000000000000000080bf0000803f0000803f0c000000000001000200010003000200"
      "0000000000000300000003000000000001000000010000000000000000000100000001000000010000000000010000000100000002000000"
      "4d444c5330303034007005000003000000610001000000ffffffff400000000000803f000000000000000000000000000000000000803f00"
      "0000000000000000000000000000000000803f00000000000070c200000000000000000000803f00620001000000ffffffff400000000000"
      "803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f0000000000007042000000000000"
      "00000000803f0063000100000000000000400000000000803f000000000000000000000000000000000000803f0000000000000000000000"
      "00000000000000803f000000000000000000002042000000000000803f000000000000000000000000010000704100007041000000000000"
      "803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f0000000000000000000000000000"
      "00000000803f0000704100007041000000000000803f000000000000000000000000000000000000803f0000000000000000000000000000"
      "00000000803f000000000000000000000000000000000000803f0000004100000041000000000000803f0000000000000000000000000000"
      "00000000803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f00004d444c4130303037"
      "007808000001000000010000000000000073776170006c6f6f70000000803f04000000001800000300000000000000b4000000000070c200"
      "000000000000000000000000000080000000000000803f0000803f0000803f000070c2000000000000000000000000000000800000000000"
      "00803f0000803f0000803f000070c200000000000000000000000000000080000000000000803f0000803f0000803f000070c20000000000"
      "0000000000000000000080000000000000803f0000803f0000803f000070c200000000000000000000000000000080000000000000803f00"
      "00803f0000803f00000000b40000000000704200000000000000000000000000000080000000000000803f0000803f0000803f0000704200"
      "000000000000000000000000000080000000000000803f0000803f0000803f00007042000000000000000000000000000000800000000000"
      "00803f0000803f0000803f0000704200000000000000000000000000000080000000000000803f0000803f0000803f000070420000000000"
      "0000000000000000000080000000000000803f0000803f0000803f00000000b4000000000000000000204200000000000000000000008000"
      "0000000000803f0000803f0000803f0000000000002042000000000000000000000080000000000000803f0000803f0000803f0000000000"
      "002042000000000000000000000080000000000000803f0000803f0000803f00000000000020420000000000000000000000800000000000"
      "00803f0000803f0000803f0000000000002042000000000000000000000080000000000000803f0000803f0000803f000000000000000048"
      "c3000048c3000048c30000484300004843000048430002000000000000000200000001000000010000002e00000003000000000000000000"
      "0000000000000000010000000000000000000000000002000000000000000000000000000200000001000000240000000200000000000100"
      "01000000ffffffff0000000001000200ffffffff01000000010002000000000000000000000000004d444c45303030320049090000c00000"
      "000000803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f00000000000070c2000000"
      "00000000000000803f0000803f000000000000000000000000000000000000803f000000000000000000000000000000000000803f000000"
      "000000704200000000000000000000803f0000803f000000000000000000000000000000000000803f000000000000000000000000000000"
      "000000803f000000000000000000002042000000000000803f00";
}

TEST_CASE ("WE 2.9 clips choose appearance options by their typed block 1, by layer weight") {
    const auto bytes = WallpaperEngine::Testing::bytesOfHex<char> (OSMODEL_SET_CYCLE);
    const auto file = readMdlvMeshes (bytes);

    REQUIRE (file.groups.size () == 1);
    CHECK (file.groups[0].choice == 0);
    REQUIRE (file.groups[0].options.size () == 3);
    CHECK (file.shown == std::vector<bool> { true, false, false });
    CHECK (appearanceShown (file.groups, { 2 }, 3) == std::vector<bool> { false, false, true });
    CHECK (appearanceShown (file.groups, { 0xFFFF }, 3) == std::vector<bool> { false, false, false });

    PuppetRig rig;
    REQUIRE_NOTHROW (rig.load (bytes, file.end, 3, "test"));
    REQUIRE (rig.clips.size () == 1);
    REQUIRE (rig.clips[0].meshSelections.size () == 1);
    CHECK (rig.clips[0].meshSelections[0].group == 0);
    CHECK (rig.clips[0].meshSelections[0].choices == std::vector<uint16_t> { 0, 1, 2, 0xFFFF, 0 });

    const auto& clip = rig.clips[0];
    rig.selectionSources = { { &clip, 2, 1.0f } };
    CHECK (rig.appearanceChoices ({ 0 }) == std::vector<uint16_t> { 2 });
    CHECK (rig.appearanceChoices ({ 0 }, &PuppetAnimationClip::partSelections) == std::vector<uint16_t> { 0 });
    // half weight: the default keeps 1 * (1 - 0.5) = 0.5, the layer at 0.5 takes it
    rig.selectionSources = { { &clip, 1, 0.5f } };
    CHECK (rig.appearanceChoices ({ 0 }) == std::vector<uint16_t> { 1 });
    // a later layer at 0.4 against 0.5 * 0.6 = 0.3 takes it too, one at 0.2 against 0.4 * 0.8 = 0.32 does not
    rig.selectionSources = { { &clip, 1, 0.5f }, { &clip, 2, 0.4f }, { &clip, 3, 0.2f } };
    CHECK (rig.appearanceChoices ({ 0 }) == std::vector<uint16_t> { 2 });
    rig.selectionSources = { { &clip, 3, 0.0f } };
    CHECK (rig.appearanceChoices ({ 0 }) == std::vector<uint16_t> { 0 });
}

TEST_CASE ("The appearance follows the clip's current frame, not the ones before") {
    using WallpaperEngine::Data::Builders::UserSettingBuilder;
    const auto bytes = WallpaperEngine::Testing::bytesOfHex<char> (OSMODEL_SET_CYCLE);
    PuppetRig rig;
    rig.load (bytes, readMdlvMeshes (bytes).end, 3, "test");

    WallpaperEngine::Data::Model::ImageAnimationLayer layer;
    layer.rate = UserSettingBuilder::fromValue (1.0f);
    layer.visible = UserSettingBuilder::fromValue (true);
    layer.blend = UserSettingBuilder::fromValue (1.0f);
    layer.animation = UserSettingBuilder::fromValue (static_cast<int> (rig.clips.at (0).id));
    layer.hasAnimation = true;
    REQUIRE (rig.addLayer (layer, nullptr, 0, false));

    for (int frame = 0; frame < 5; frame++) {
	rig.updatePose (glm::mat4 (1.0f), 0.01f * static_cast<float> (frame), 0.01f);
	CHECK (rig.selectionSources.size () == 1);
    }

    rig.layers.clear ();
    rig.updatePose (glm::mat4 (1.0f), 0.1f, 0.01f);
    CHECK (rig.selectionSources.empty ());
    CHECK (rig.appearanceChoices ({ 0 }) == std::vector<uint16_t> { 0 });
}

namespace {
WallpaperEngine::Data::Model::ImageAnimationLayer shownLayer () {
    using WallpaperEngine::Data::Builders::UserSettingBuilder;
    WallpaperEngine::Data::Model::ImageAnimationLayer layer;

    layer.rate = UserSettingBuilder::fromValue (1.0f);
    layer.visible = UserSettingBuilder::fromValue (true);
    layer.blend = UserSettingBuilder::fromValue (1.0f);
    return layer;
}

class StandingModel final : public PuppetRootMotionHost {
public:
    [[nodiscard]] bool rootMotionEnabled () const override { return false; }
    [[nodiscard]] glm::mat4 rootMotionWorld () const override { return glm::mat4 (1.0f); }
    void rootMotionMove (const glm::vec3&) override { }
    [[nodiscard]] glm::vec3 rootMotionAngles () const override { return glm::vec3 (0.0f); }
    void rootMotionTurn (const glm::vec3&) override { }
};
}

// 2.9.72 sub_140256570 takes the choice of the record sub_1403005B0 has put onto the clip it was cut from
TEST_CASE ("A clip cut out of another one shows the appearances of the frames it plays") {
    using WallpaperEngine::Data::Builders::UserSettingBuilder;
    const auto bytes = WallpaperEngine::Testing::bytesOfHex<char> (OSMODEL_SET_CYCLE);
    PuppetRig rig;
    rig.load (bytes, readMdlvMeshes (bytes).end, 3, "test");

    PuppetAnimationClip cut;
    cut.id = 77;
    cut.fps = rig.clips.at (0).fps;
    cut.frameCount = 1;
    cut.flags = 1;
    cut.rootMotion = PuppetAnimationClip::RootMotion { .clip = 0, .frameStart = 2, .frameEnd = 3 };
    rig.clips.push_back (std::move (cut));

    auto layer = shownLayer ();
    layer.animation = UserSettingBuilder::fromValue (77);
    layer.hasAnimation = true;
    REQUIRE (rig.addLayer (layer, nullptr, 0, false));

    StandingModel model;
    rig.updatePose (glm::mat4 (1.0f), 0.0f, 0.0f, &model);
    CHECK (rig.appearanceChoices ({ 0 }) == std::vector<uint16_t> { 2 });
}

// 2.9.72 sub_140258980 / sub_1403169F0: the box of what a layer's player plays, of a blend all its samples, and the old
// player's while a state fades out; clips without a box count for nothing
TEST_CASE ("The box of a model's layers is the one of the clips they play now") {
    const auto boxed = [] (const uint64_t id, const float low, const float high) {
	PuppetAnimationClip clip;

	clip.id = id;
	clip.fps = 10.0f;
	clip.frameCount = 10;
	clip.boundsMin = glm::vec3 (low);
	clip.boundsMax = glm::vec3 (high);
	return clip;
    };
    PuppetRig rig;
    rig.bones.resize (1);
    rig.physicsState.resize (1);
    rig.ropeJoints.resize (1);
    rig.clips = { boxed (1, 5.0f, 10.0f), boxed (2, 20.0f, 50.0f), boxed (3, 0.0f, 0.0f) };

    PuppetStateMachine machine;
    machine.id = 9;
    machine.defaultTarget = 0;
    machine.targets.push_back ({ .id = 1, .name = "a", .entryState = 0 });
    machine.states.push_back ({ .id = 1, .name = "small", .source = 0, .transitionCount = 1 });
    machine.states.push_back ({ .id = 2, .name = "large", .source = 1 });
    machine.transitions.push_back ({ .target = -1, .destination = 1, .blendDuration = 0.4f });
    rig.animationGraph.machines.push_back (machine);
    rig.animationGraph.parameters.push_back ({ .id = 4, .name = "speed" });
    rig.animationGraph.blendAnimations.push_back (
	{ .id = 8, .name = "walk", .parameterX = 0, .samples = { { .clip = 0, .x = 0.0f }, { .clip = 1, .x = 1.0f } } }
    );
    REQUIRE (rig.animationGraph.valid (rig.clips.size ()));
    rig.animationGraph.normalize ();

    const auto boxAt = [&rig] (const float time) {
	glm::vec3 low (0.0f);
	glm::vec3 high (0.0f);

	rig.updatePose (glm::mat4 (1.0f), time, 0.01f);
	return rig.clipBounds (low, high) ? std::pair (low.x, high.x) : std::pair (0.0f, 0.0f);
    };
    using Box = std::pair<float, float>;

    auto layer = shownLayer ();
    auto empty = shownLayer ();

    SECTION ("a state machine") {
	layer.stateMachine = 9;
	REQUIRE (rig.addLayer (layer, nullptr, 0, false));
	CHECK (boxAt (0.0f) == Box (5.0f, 10.0f));
	CHECK (boxAt (0.5f) == Box (5.0f, 10.0f));
	CHECK (boxAt (1.2f) == Box (5.0f, 50.0f));
	CHECK (boxAt (1.8f) == Box (20.0f, 50.0f));
    }

    SECTION ("a blend animation") {
	layer.blendAnimation = 8;
	REQUIRE (rig.addLayer (layer, nullptr, 0, false));
	CHECK (boxAt (0.0f) == Box (5.0f, 50.0f));
    }

    SECTION ("a clip without a box next to one with") {
	using WallpaperEngine::Data::Builders::UserSettingBuilder;

	layer.animation = UserSettingBuilder::fromValue (1);
	layer.hasAnimation = true;
	empty.animation = UserSettingBuilder::fromValue (3);
	empty.hasAnimation = true;
	REQUIRE (rig.addLayer (empty, nullptr, 0, false));
	CHECK (boxAt (0.0f) == Box (0.0f, 0.0f));
	REQUIRE (rig.addLayer (layer, nullptr, 1, false));
	CHECK (boxAt (0.1f) == Box (5.0f, 10.0f));
    }
}

TEST_CASE ("WE 2.9 billboard records give the mesh its bind frame, axial flag and up axis") {
    const auto file = readMdlvMeshes (WallpaperEngine::Testing::bytesOfHex<char> (OSMODEL_BILLBOARD_AXIAL));

    REQUIRE (file.billboards.size () == 1);
    CHECK (file.billboards[0].mesh == 1);
    CHECK (file.billboards[0].bind == glm::mat4 (1.0f));
    CHECK (file.billboards[0].renderVar0 == glm::vec4 (0.0f, 1.0f, 0.0f, 0.0f));
    CHECK (file.billboards[0].renderVar1 == glm::vec4 (0.0f, 1.0f, 0.0f, 0.0f));
}

TEST_CASE ("WE 2.9 clips take their parents per sample from typed block 2 and hold across a change") {
    const auto bytes = WallpaperEngine::Testing::bytesOfHex<char> (OSMODEL_REPARENT_ROOT);
    const auto file = readMdlvMeshes (bytes);

    PuppetRig rig;
    REQUIRE_NOTHROW (rig.load (bytes, file.end, 3, "test"));
    REQUIRE (rig.clips.size () == 1);

    const auto& clip = rig.clips[0];
    CHECK (clip.parentTableOfSample == std::vector<uint16_t> { 0, 0, 1, 1, 0 });
    REQUIRE (clip.parentTables.size () == 2);
    CHECK (clip.parentTables[0] == std::vector<int> { -1, -1, 0 });
    CHECK (clip.parentTables[1] == std::vector<int> { -1, -1, 1 });
    CHECK (puppetParentAt (rig.bones, clip, 2, 1) == 0);
    CHECK (puppetParentAt (rig.bones, clip, 2, 2) == 1);

    // root motion flags without a record: the bone, measured on the clip itself
    CHECK ((clip.flags & 0x1F800) == 0x1800);
    REQUIRE (clip.rootMotion.has_value ());
    CHECK (clip.rootMotion->bone == 2);

    // c sits 40 above a (x -60) in sample 1 and above b (x 60) in sample 2
    CHECK (samplePuppetBoneChain (rig.bones, clip, 2, 1, 1, 0.0f)[3].x == -60.0f);
    CHECK (samplePuppetBoneChain (rig.bones, clip, 2, 2, 2, 0.0f)[3].x == 60.0f);

    PuppetLayerSample between { .clip = &clip, .frame0 = 1, .frame1 = 2, .alpha = 0.5f, .weight = 1.0f };
    PuppetRig::holdAcrossParentChange (between);
    CHECK (between.frame1 == 1);
    CHECK (between.alpha == 0.0f);

    PuppetLayerSample same { .clip = &clip, .frame0 = 2, .frame1 = 3, .alpha = 0.5f, .weight = 1.0f };
    PuppetRig::holdAcrossParentChange (same);
    CHECK (same.frame1 == 3);
    CHECK (same.alpha == 0.5f);
}

TEST_CASE ("WE 2.9 separated TRS keeps a child under a non-uniformly scaled parent unskewed") {
    const PuppetTrs parent { .position = glm::vec3 (1, 2, 3),
			     .rotation = glm::angleAxis (glm::radians (90.0f), glm::vec3 (0, 0, 1)),
			     .scale = glm::vec3 (2, 0.5f, 1) };
    const PuppetTrs child { .position = glm::vec3 (1, 1, 0),
			    .rotation = glm::angleAxis (glm::radians (45.0f), glm::vec3 (0, 0, 1)),
			    .scale = glm::vec3 (1) };
    const PuppetTrs world = separatedPuppetChild (parent, child);

    // the position goes through the parent's scale and rotation: (2, 0.5) turned 90 degrees is (-0.5, 2)
    CHECK (glm::all (glm::epsilonEqual (world.position, glm::vec3 (0.5f, 4, 3), 1e-5f)));
    CHECK (glm::all (glm::epsilonEqual (world.scale, glm::vec3 (2, 0.5f, 1), 1e-5f)));

    // its axes stay at right angles, an affine product of the same matrices does not
    const glm::mat4 separated = composePuppetTrs (world);
    const glm::mat4 affine = composePuppetTrs (parent) * composePuppetTrs (child);
    CHECK (std::abs (glm::dot (glm::vec3 (separated[0]), glm::vec3 (separated[1]))) < 1e-5f);
    CHECK (std::abs (glm::dot (glm::vec3 (affine[0]), glm::vec3 (affine[1]))) > 0.5f);

    const PuppetTrs back = decomposePuppetTrs (separated);
    CHECK (glm::all (glm::epsilonEqual (back.scale, world.scale, 1e-5f)));
    CHECK (glm::all (glm::epsilonEqual (back.position, world.position, 1e-5f)));
}

namespace {
glm::vec3 clipParentPose (const float blend, const float time, const bool clipParents = true) {
    using WallpaperEngine::Data::Builders::UserSettingBuilder;
    const auto bytes = WallpaperEngine::Testing::bytesOfHex<char> (OSMODEL_REPARENT_ROOT);
    PuppetRig rig;
    rig.load (bytes, readMdlvMeshes (bytes).end, 3, "test", true, clipParents);

    WallpaperEngine::Data::Model::ImageAnimationLayer layer;
    layer.rate = UserSettingBuilder::fromValue (1.0f);
    layer.visible = UserSettingBuilder::fromValue (true);
    layer.blend = UserSettingBuilder::fromValue (blend);
    layer.animation = UserSettingBuilder::fromValue (static_cast<int> (rig.clips.at (0).id));
    layer.hasAnimation = true;
    REQUIRE (rig.addLayer (layer, nullptr, 0, false));

    rig.updatePose (glm::mat4 (1.0f), 0.0f, 0.0f);
    rig.updatePose (glm::mat4 (1.0f), time, time);
    return glm::vec3 (rig.boneModel.at (2)[3]);
}

bool near (const glm::vec3& a, const glm::vec3& b, const float distance = 1e-3f) {
    return glm::all (glm::epsilonEqual (a, b, distance));
}
}

// the numbers are live WE 2.9.74's, tools/wecompare/probes/osmodel.py reparent and swap_*
TEST_CASE ("WE 2.9 hangs a model's bones from the parents of the sample they are posed by") {
    CHECK (near (clipParentPose (1.0f, 0.5f), glm::vec3 (-60, 40, 0)));
    CHECK (near (clipParentPose (1.0f, 2.5f), glm::vec3 (60, 40, 0)));
    CHECK (near (clipParentPose (1.0f, 2.5f, false), glm::vec3 (-60, 40, 0)));
    // a layer at half weight is halfway between the two places, not under either parent
    CHECK (near (clipParentPose (0.5f, 2.5f), glm::vec3 (0, 40, 0)));
    CHECK (near (clipParentPose (0.5f, 0.5f), glm::vec3 (-60, 40, 0)));
}

TEST_CASE ("WE 2.9 blends poses of different parents in model space with their parts apart") {
    const glm::quat turn = glm::angleAxis (glm::radians (90.0f), glm::vec3 (0, 0, 1));
    const std::vector<PuppetTrs> locals {
	{ .position = glm::vec3 (-60, 0, 0) },
	{ .position = glm::vec3 (60, 0, 0), .rotation = turn, .scale = glm::vec3 (2, 0.5f, 1) },
	{ .position = glm::vec3 (0, 40, 0) },
	{ .position = glm::vec3 (20, 0, 0) }
    };
    const auto first = composePuppetTable (locals, { -1, -1, 0, 2 });
    const auto second = composePuppetTable (locals, { -1, -1, 1, 2 });

    CHECK (near (second[2].position, glm::vec3 (40, 0, 0)));
    CHECK (near (second[3].position, glm::vec3 (40, 40, 0)));
    CHECK (near (blendPuppetTrs (first[2], second[2], 0.3f).position, glm::vec3 (-30, 28, 0)));
    CHECK (near (blendPuppetTrs (first[3], second[3], 0.3f).position, glm::vec3 (-16, 40, 0)));

    const PuppetTrs middle = blendPuppetTrs (first[2], second[2], 1.0f / 3.0f);
    const glm::quat third = glm::angleAxis (glm::radians (30.0f), glm::vec3 (0, 0, 1));
    CHECK (std::abs (glm::dot (middle.rotation, third)) > 1.0f - 1e-6f);

    CHECK (near (composePuppetTable ({ locals[2], locals[0] }, { 1, -1 })[0].position, glm::vec3 (-60, 40, 0)));
    CHECK (near (glm::vec3 (composePuppetTableAffine (locals, { -1, -1, 1, 2 })[3][3]), second[3].position));
}

TEST_CASE ("The rest pose of a separated TRS model does not mind a bone listed before its parent") {
    auto model = puppet ({ .version = 26 });
    Builder out;

    model.bytes.resize (model.skeleton);
    out.bytes = std::move (model.bytes);
    out.text ("MDLS0001");
    out.u32 (0);
    out.u32 (2);

    const auto bone = [&out] (const uint32_t parent, const float x, const float y) {
	out.text ("");
	out.u32 (0);
	out.u32 (parent);
	out.u32 (64);

	for (int i = 0; i < 16; i++) {
	    out.f32 (i == 12 ? x : i == 13 ? y : i % 5 == 0 ? 1.0f : 0.0f);
	}

	out.text ("");
    };

    bone (1, 0.0f, 5.0f);
    bone (0xFFFFFFFF, 10.0f, 0.0f);

    for (const bool separated : { false, true }) {
	CAPTURE (separated);
	PuppetRig rig;

	rig.load (out.bytes, model.sections, 1, "test", separated);
	REQUIRE (rig.bones.size () == 2);
	CHECK (near (glm::vec3 (rig.bindModel[0][3]), glm::vec3 (10, 5, 0)));
	rig.updatePose (glm::mat4 (1.0f), 0.0f, 0.0f);
	CHECK (near (glm::vec3 (rig.skinMatrices ()[0][3]), glm::vec3 (0)));
    }
}

TEST_CASE ("A bone whose rest pose is flattened to nothing still has a pose") {
    using WallpaperEngine::Data::Builders::UserSettingBuilder;
    PuppetRig rig;

    rig.bones.resize (1);
    rig.bones[0].restLocal = glm::scale (glm::mat4 (1.0f), glm::vec3 (2.0f, 0.0f, 1.0f));
    rig.physicsState.resize (1);
    rig.ropeJoints.resize (1);
    rig.clips.push_back ({ .id = 5, .fps = 30.0f, .frameCount = 1 });

    WallpaperEngine::Data::Model::ImageAnimationLayer layer;
    layer.rate = UserSettingBuilder::fromValue (1.0f);
    layer.visible = UserSettingBuilder::fromValue (true);
    layer.blend = UserSettingBuilder::fromValue (1.0f);
    layer.animation = UserSettingBuilder::fromValue (5);
    layer.hasAnimation = true;
    REQUIRE (rig.addLayer (layer, nullptr, 0, false));

    rig.updatePose (glm::mat4 (1.0f), 0.0f, 0.0f);
    CHECK (near (glm::vec3 (rig.boneModel[0][0]), glm::vec3 (2, 0, 0)));
    CHECK (near (glm::vec3 (rig.boneModel[0][1]), glm::vec3 (0)));
}

TEST_CASE ("A separated bone with physics stays where its constraint put it") {
    for (const bool separated : { false, true }) {
	CAPTURE (separated);
	PuppetRig rig;

	rig.separatedTrs = separated;
	rig.bones.resize (3);
	rig.bones[2].parent = 0;
	rig.bones[2].rules.push_back ({ .weight = 0, .target = 1 });
	rig.bones[2].physics = PuppetBonePhysics::parse (R"({"r":true,"se":true,"rs":10,"tp":"0 10 0"})");
	rig.constraintWeights = { 1.0f };
	rig.physicsState.resize (3);
	rig.ropeJoints.resize (3);

	const std::vector<PuppetTrs> locals { {}, { .position = glm::vec3 (50, 0, 0) }, {} };

	for (int frame = 0; frame < 2; frame++) {
	    rig.composePose ({ -1, -1, 0 }, locals, glm::mat4 (1.0f), 1.0f / 60.0f, false);
	    CHECK (near (glm::vec3 (rig.boneModel[2][3]), glm::vec3 (50, 0, 0)));
	}
    }
}

TEST_CASE ("WE 2.9 physics turns a separated bone before its scale") {
    const PuppetTrs bone { .position = glm::vec3 (40, 0, 0),
			   .rotation = glm::angleAxis (glm::radians (90.0f), glm::vec3 (0, 0, 1)),
			   .scale = glm::vec3 (2, 0.5f, 1) };
    const glm::mat4 swing = glm::translate (glm::mat4 (1.0f), glm::vec3 (1, 2, 0))
	* glm::mat4_cast (glm::angleAxis (glm::radians (30.0f), glm::vec3 (0, 0, 1)));
    const PuppetTrs moved = movePuppetTrs (bone, swing);

    CHECK (near (moved.position, glm::vec3 (39, 2, 0)));
    CHECK (moved.scale == bone.scale);
    // 40 along the bone's x, which points at 120 degrees now
    CHECK (near (
	separatedPuppetChild (moved, { .position = glm::vec3 (20, 0, 0) }).position,
	glm::vec3 (39.0f - 20.0f, 2.0f + 40.0f * std::sqrt (0.75f), 0)
    ));
}

TEST_CASE ("A mesh leads the bones that hold more than half of a vertex") {
    std::vector<char> vertices (2 * 36, 0);
    const auto put = [&vertices] (size_t vertex, std::array<uint32_t, 4> bones, std::array<float, 4> weights) {
	std::memcpy (vertices.data () + vertex * 36 + 4, bones.data (), sizeof (bones));
	std::memcpy (vertices.data () + vertex * 36 + 20, weights.data (), sizeof (weights));
    };

    put (0, { 3, 1, 0, 0 }, { 0.75f, 0.25f, 0.0f, 0.0f });
    put (1, { 2, 4, 9, 0 }, { 0.5f, 0.5f, 1.0f, std::numeric_limits<float>::infinity () });

    CHECK (leadingBones (vertices, 36, 4, 20, 5) == std::vector<uint32_t> { 3 });
    CHECK (leadingBones (vertices, 36, 4, 20, 10) == std::vector<uint32_t> { 3, 9 });
}

TEST_CASE ("The bone boxes of a model leave out bones no drawn mesh hangs on") {
    PuppetRig rig;
    rig.bones.resize (3);
    rig.boneModel.assign (3, glm::mat4 (1.0f));
    CHECK_FALSE (rig.hasModelBoxes ());

    for (size_t bone = 0; bone < 3; bone++) {
	rig.bones[bone].hasCapsule = true;
	rig.bones[bone].capsuleExtents = glm::vec3 (1.0f);
	rig.bones[bone].capsule = glm::mat4 (1.0f);
	rig.boneModel[bone][3].z = static_cast<float> (bone) * -10.0f;
    }

    const glm::vec3 origin (0.0f, 0.0f, 100.0f);
    const glm::vec3 direction (0.0f, 0.0f, -1.0f);
    glm::vec3 local;

    CHECK (rig.modelBoxes (glm::mat4 (1.0f)).size () == 3);
    CHECK (rig.modelHitBox (origin, direction, glm::mat4 (1.0f), local) == "0");

    rig.heldBones = { false, true, false };
    REQUIRE (rig.modelBoxes (glm::mat4 (1.0f)).size () == 1);
    CHECK (rig.modelBoxes (glm::mat4 (1.0f))[0].bone == 1);
    CHECK (rig.modelHitBox (origin, direction, glm::mat4 (1.0f), local) == "1");
}
