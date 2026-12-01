#include "ProjectBuilder.h"

#include "SkeletalModel.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "AssetJson.h"

#include "ObjectTemplates.h"
#include "PackageWriter.h"
#include "PathSafety.h"
#include "PuppetCompiler.h"

namespace WallpaperEngine::Editor {
using nlohmann::json;

namespace {
    std::vector<uint8_t> bytesOf (const std::string& text) { return { text.begin (), text.end () }; }

    std::string safeIdentifier (const std::string& text) {
	std::string out;

	for (const char c : text) {
	    out += std::isalnum (static_cast<unsigned char> (c)) || c == '_' || c == '-' ? c : '_';
	}

	return out;
    }
}

namespace {
    const char* textureEncodingName (const TextureEncoding encoding) {
	switch (encoding) {
	    case TextureEncoding::Dxt1:
		return "dxt1";
	    case TextureEncoding::Rgba8888:
		return "rgba8888";
	    case TextureEncoding::Rg88:
		return "rg88";
	    case TextureEncoding::R8:
		return "r8";
	    default:
		return "dxt5";
	}
    }
}

ProjectBuilder ProjectBuilder::create2D (const std::string& title, int width, int height) {
    ProjectBuilder project;

    project.m_scene = SceneDocument::blank2D (width, height);
    project.m_width = width;
    project.m_height = height;
    project.m_project = { { "file", "scene.json" },   { "general", { { "properties", json::object () } } },
			  { "tags", json::array () }, { "title", title },
			  { "type", "scene" },        { "version", 1 } };

    return project;
}

ProjectBuilder ProjectBuilder::create3D (const std::string& title) {
    ProjectBuilder project = create2D (title, 1920, 1080);

    project.m_scene = SceneDocument::blank3D ();

    return project;
}

ProjectBuilder ProjectBuilder::open (const std::string& sceneText, const std::string& projectText) {
    ProjectBuilder project;

    project.m_scene = SceneDocument::parse (sceneText);
    project.m_project = parseAssetJson (projectText);

    // a const json's operator[] on a missing key is undefined (a library scene without `general` crashed here now and
    // then)
    const auto& root = project.m_scene.root ();
    const json* size = nullptr;

    if (root.is_object () && root.contains ("general") && root["general"].is_object ()
	&& root["general"].contains ("orthogonalprojection")) {
	size = &root["general"]["orthogonalprojection"];
    }

    if (size != nullptr && size->is_object ()) {
	// library scenes have nulls here now and then: a value that is not a number keeps the default
	project.m_width = numberField<int> (*size, "width", project.m_width);
	project.m_height = numberField<int> (*size, "height", project.m_height);
    }

    return project;
}

int ProjectBuilder::addImage (
    const std::string& name, const TextureImage& image, const TextureOptions& options,
    std::optional<std::pair<float, float>> origin, std::optional<std::pair<float, float>> cropOffset
) {
    return addImageFiles (name, compileTexture (image, options), image.width, image.height, false, origin, cropOffset);
}

int ProjectBuilder::addAnimatedImage (
    const std::string& name, const std::vector<TextureImage>& frames, float frameSeconds, const TextureOptions& options,
    std::optional<std::pair<float, float>> origin
) {
    if (frames.empty ()) {
	throw std::runtime_error ("an animated image needs frames");
    }

    return addImageFiles (
	name, compileSpriteSheet (frames, frameSeconds, options), frames[0].width, frames[0].height, frames.size () > 1,
	origin
    );
}

int ProjectBuilder::addImageFiles (
    const std::string& name, std::vector<uint8_t> texture, int width, int height, bool spriteSheet,
    std::optional<std::pair<float, float>> origin, std::optional<std::pair<float, float>> cropOffset
) {
    json combos = { { "VERSION", 2 } };

    if (spriteSheet) {
	combos["SPRITESHEET"] = 1;
    }

    const json material = { { "passes",
			      json::array (
				  { { { "blending", "translucent" },
				      { "combos", combos },
				      { "cullmode", "nocull" },
				      { "depthtest", "disabled" },
				      { "depthwrite", "disabled" },
				      { "shader", "genericimage2" },
				      { "textures", json::array ({ name }) } } }
			      ) } };
    json model = { { "autosize", true }, { "material", "materials/" + name + ".json" } };

    if (cropOffset) {
	model["cropoffset"] = ObjectTemplates::vector2 (cropOffset->first, cropOffset->second);
    }

    m_files["materials/" + name + ".tex"] = std::move (texture);
    m_files["materials/" + name + ".json"] = bytesOf (writeStyled (material));
    m_files["models/" + name + ".json"] = bytesOf (writeStyled (model));

    const float x = origin ? origin->first : static_cast<float> (m_width) / 2.0f;
    const float y = origin ? origin->second : static_cast<float> (m_height) / 2.0f;

    return m_scene.addObject (
	{ { "image", "models/" + name + ".json" },
	  { "name", name },
	  { "origin", ObjectTemplates::vector3 (x, y, 0.0f) },
	  { "size", ObjectTemplates::vector2 (static_cast<float> (width), static_cast<float> (height)) } }
    );
}

int ProjectBuilder::addModel (
    const std::string& name, const ObjModel& model, const std::map<std::string, TextureImage>& textures, float size,
    std::optional<std::pair<float, float>> origin
) {
    const std::string base = "models/" + name + "/";
    const std::string materials = "materials/models/" + name + "/";
    std::map<std::string, std::string> materialFile;

    for (const ObjMesh& mesh : model.meshes) {
	if (materialFile.count (mesh.material)) {
	    continue;
	}

	const std::string label = mesh.material.empty () ? "default" : mesh.material;
	const std::string safe = safeIdentifier (label);

	// two materials that differ only in the characters that were replaced would share a file
	std::string unique = safe;

	for (int n = 2; std::any_of (
		 materialFile.begin (), materialFile.end (),
		 [&] (const auto& entry) { return entry.second == materials + unique + ".json"; }
	     );
	     n++) {
	    unique = safe + "_" + std::to_string (n);
	}

	json pass = { { "blending", "normal" },   { "cullmode", "normal" },
		      { "depthtest", "enabled" }, { "depthwrite", "enabled" },
		      { "shader", "generic2" },   { "constantshadervalues", { { "Light", 1.0 } } } };
	const auto found = model.materials.find (mesh.material);

	if (found != model.materials.end ()) {
	    const ObjMaterial& info = found->second;

	    if (info.diffuse != std::array<float, 3> { 1.0f, 1.0f, 1.0f }) {
		pass["constantshadervalues"]["Color"]
		    = ObjectTemplates::vector3 (info.diffuse[0], info.diffuse[1], info.diffuse[2]);
	    }

	    const auto picture = textures.find (info.texture);

	    if (!info.texture.empty () && picture != textures.end ()) {
		const std::string clean = safeIdentifier (fileStem (info.texture));

		m_files[materials + clean + ".tex"] = compileTexture (picture->second, {});
		pass["textures"] = json::array ({ "models/" + name + "/" + clean });
	    }
	}

	m_files[materials + unique + ".json"] = bytesOf (writeStyled (json { { "passes", json::array ({ pass }) } }));
	materialFile[mesh.material] = materials + unique + ".json";
    }

    m_files[base + name + ".mdl"] = compileStaticModel (model, [&materialFile] (const std::string& material) {
	return materialFile.at (material);
    });

    const float x = origin ? origin->first : static_cast<float> (m_width) / 2.0f;
    const float y = origin ? origin->second : static_cast<float> (m_height) / 2.0f;

    return m_scene.addObject (
	{ { "angles", "0.00000 0.00000 0.00000" },
	  { "model", base + name + ".mdl" },
	  { "name", name },
	  { "origin", ObjectTemplates::vector3 (x, y, 0.0f) },
	  { "scale", ObjectTemplates::vector3 (size, size, size) } }
    );
}

namespace {
    using FileMap = std::map<std::string, std::vector<uint8_t>>;

    // an .fbx with animations goes the way resourcecompiler64 takes it: the skeleton, the weights and the clips (a
    // scene without any is read again without its bones, like the static path does); nothing for a file the animation
    // reader cannot make sense of
    std::optional<SkeletalModel>
    compileAnimatedModel (const std::string& fbx, const std::string& name, std::vector<std::string>& clips) {
	if (fbx.empty ()) {
	    return std::nullopt;
	}

	std::optional<Assimp::Scene> imported = Assimp::importAnimatedFbxScene (fbx);

	if (!imported) {
	    return std::nullopt;
	}

	Assimp::Scene& scene = *imported;

	Assimp::postProcess (scene);

	auto skeletal = compileSkeletalScene (scene, true, [name] (const std::string& material) {
	    return defaultMaterialPath ("materials/models/" + name, material);
	});

	for (const auto& animation : scene.animations) {
	    clips.push_back (animation.name);
	}

	return skeletal;
    }

    std::string addModelTexture (
	FileMap& files, const std::string& name, const ProjectBuilder::ModelTexture& picture, const std::string& file,
	bool normalMap, const TextureOptions& options
    ) {
	const std::string materials = "materials/models/" + name + "/";
	const std::string stem = fileStem (file);
	json settings = { { "nonpoweroftwo", true } };
	TextureOptions used = options;

	if (normalMap) {
	    // the editor's normal map: vectors in two channels with half the mipmaps, only the clamp box applies
	    used = {};
	    used.encoding = TextureEncoding::Rg88;
	    used.normalizeVectors = true;
	    used.halfMipmaps = true;
	    used.clampUvs = options.clampUvs;
	    settings["format"] = "rg88n";
	    settings["halfmip"] = true;
	} else {
	    settings["format"] = textureEncodingName (options.encoding);

	    if (!options.mipmaps) {
		settings["nomip"] = true;
	    }

	    if (options.pointFilter) {
		settings["nointerpolation"] = true;
	    }
	}

	if (used.clampUvs) {
	    settings["clampuvs"] = true;
	}

	files[materials + stem + ".png"] = picture.file;
	files[materials + stem + ".tex-json"] = bytesOf (writeStyled (settings));
	files[materials + stem + ".tex"] = compileTexture (picture.image, used);

	return "models/" + name + "/" + stem;
    }

    void addModelMaterials (
	FileMap& files, const std::string& name, const std::vector<std::string>& labelsOfMeshes,
	const std::map<std::string, std::string>& textureOfMaterial,
	const std::map<std::string, ProjectBuilder::ModelTexture>& textures,
	const std::map<std::string, ProjectBuilder::ModelMaterialPick>& picks, const TextureOptions& options
    ) {
	const std::string materials = "materials/models/" + name + "/";

	for (const std::string& meshMaterial : labelsOfMeshes) {
	    const std::string label = meshMaterial.empty () ? "DefaultMaterial" : meshMaterial;
	    const auto file = textureOfMaterial.find (meshMaterial);
	    const auto pick = picks.find (meshMaterial);
	    const std::string diffuseFile = pick != picks.end () && !pick->second.diffuse.empty ()
		? pick->second.diffuse
		: (file != textureOfMaterial.end () ? file->second : std::string ());
	    const auto picture = !diffuseFile.empty () ? textures.find (diffuseFile) : textures.end ();
	    const auto normal = pick != picks.end () && !pick->second.normal.empty ()
		? textures.find (pick->second.normal)
		: textures.end ();
	    json pass = { { "combos", json::object () }, { "shader", "generic4" } };
	    json list = json::array ();

	    if (picture != textures.end ()) {
		list.push_back (addModelTexture (files, name, picture->second, diffuseFile, false, options));
	    } else {
		pass["constantshadervalues"] = { { "Alpha", 1 }, { "Color", "1.00000 1.00000 1.00000" } };
		list.push_back ("util/white");
	    }

	    if (normal != textures.end ()) {
		list.push_back (addModelTexture (files, name, normal->second, normal->first, true, options));
	    }

	    pass["textures"] = list;
	    files[materials + label + ".json"] = bytesOf (writeStyled (json { { "passes", json::array ({ pass }) } }));
	}
    }

    json firstClipLayer (int id, const std::string& name) {
	return { { "additive", false }, { "animation", 1 },   { "blend", 1.0 }, { "blendin", false },
		 { "blendout", false }, { "blendtime", 0.5 }, { "id", id },     { "name", name },
		 { "rate", 1.0 },       { "visible", true } };
    }
}

int ProjectBuilder::addModel3D (
    const std::string& name, const std::string& obj, const std::string& mtl,
    const std::map<std::string, ModelTexture>& textures, const TextureOptions& options,
    const std::map<std::string, ModelMaterialPick>& picks, const std::string& fbx
) {
    std::vector<std::string> skeletalClips;
    const std::optional<SkeletalModel> skeletal = compileAnimatedModel (fbx, name, skeletalClips);
    const ObjModel model = skeletal ? ObjModel {} : parseObj (obj, mtl, ObjMode::Compiler);
    const std::string base = "models/" + name + "/";
    const std::string materials = "materials/models/" + name + "/";

    if (!fbx.empty ()) {
	m_files[base + name + ".fbx"] = bytesOf (fbx);
    } else {
	m_files[base + name + ".obj"] = bytesOf (obj);

	if (!mtl.empty ()) {
	    m_files[base + name + ".mtl"] = bytesOf (mtl);
	}
    }

    json config = { { "normals", true }, { "tangentspace", true } };

    // the vertices carry their bones when the file has a skeleton (the importer's own choice; the original's editor
    // takes the key from the model's file)
    if (skeletal) {
	config["skinning"] = true;
    }

    m_files[base + name + ".json"] = bytesOf (writeStyled (config));

    std::vector<std::string> labelsOfMeshes;
    const std::map<std::string, std::string>& textureOfMaterial
	= skeletal ? skeletal->textureOfMaterial : model.textureOfMaterial;

    if (skeletal) {
	labelsOfMeshes = skeletal->materials;
    } else {
	for (const ObjMesh& mesh : model.meshes) {
	    labelsOfMeshes.push_back (mesh.material);
	}
    }

    addModelMaterials (m_files, name, labelsOfMeshes, textureOfMaterial, textures, picks, options);

    if (skeletal) {
	m_files[base + name + ".mdl"] = skeletal->mdl;
    } else {
	m_files[base + name + ".mdl"] = compileStaticModel23 (model, [&name] (const std::string& material) {
	    return defaultMaterialPath ("materials/models/" + name, material);
	});
    }

    const int object = m_scene.addObject (
	{ { "disablepropagation", false }, { "model", base + name + ".mdl" }, { "name", name }, { "solid", true } }
    );

    if (!skeletalClips.empty ()) {
	m_scene.setProperty (
	    object, "animationlayers", json::array ({ firstClipLayer (m_scene.nextId (), skeletalClips.front ()) })
	);
    }

    return object;
}

int ProjectBuilder::addPuppet (
    const std::string& name, const TextureImage& image, json source, const TextureOptions& options,
    std::optional<std::pair<float, float>> origin
) {
    source["puppet"]["material"] = name;
    source["materialbasedirectory"] = "materials/";

    std::vector<uint8_t> alpha (static_cast<size_t> (image.width) * image.height);

    for (size_t i = 0; i < alpha.size () && i * 4 + 3 < image.rgba.size (); i++) {
	alpha[i] = image.rgba[i * 4 + 3];
    }

    const PuppetPicture picture { image.width, image.height, alpha.data () };
    const auto mdl = compilePuppet (source, &picture);
    const int id = addImage (name, image, options, origin);

    m_files["models/" + name + "_puppet.mdl"] = mdl;
    m_files["models/" + name + ".json"] = bytesOf (writeStyled (
	json { { "autosize", true },
	       { "material", "materials/" + name + ".json" },
	       { "puppet", "models/" + name + "_puppet.mdl" } }
    ));

    const auto animations = source.value ("animations", json::array ());

    if (!animations.empty ()) {
	const auto& clip = animations[0];
	const json layer = { { "additive", false },
			     { "animation", clip.value ("id", 0) },
			     { "blend", 1.0 },
			     { "blendin", false },
			     { "blendout", false },
			     { "blendtime", 0.5 },
			     { "id", m_scene.nextId () },
			     { "name", clip.value ("name", std::string ("Animation 1")) },
			     { "rate", 1.0 },
			     { "visible", true } };

	m_scene.setProperty (id, "animationlayers", json::array ({ layer }));
    }

    return id;
}

std::map<std::string, std::vector<uint8_t>> ProjectBuilder::files () const {
    auto all = m_files;

    all["scene.json"] = bytesOf (m_scene.text ());
    all["project.json"] = bytesOf (writeStyled (m_project));

    return all;
}

bool ProjectBuilder::forEachFile (
    const std::function<bool (const std::string&, const std::vector<uint8_t>&)>& visit
) const {
    for (const auto& [path, data] : m_files) {
	if (path != "scene.json" && path != "project.json" && !visit (path, data)) {
	    return false;
	}
    }

    return visit ("scene.json", bytesOf (m_scene.text ())) && visit ("project.json", bytesOf (writeStyled (m_project)));
}

std::vector<std::string> ProjectBuilder::filePaths () const {
    std::vector<std::string> paths;

    paths.reserve (m_files.size ());
    for (const auto& entry : m_files) {
	paths.push_back (entry.first);
    }

    return paths;
}

void ProjectBuilder::setProjectValue (const std::string& key, json value) {
    m_project[key] = std::move (value);
    m_projectChanged = true;
}

void ProjectBuilder::addFile (const std::string& path, std::vector<uint8_t> data) { m_files[path] = std::move (data); }

std::optional<std::vector<uint8_t>> ProjectBuilder::file (const std::string& path) const {
    const auto found = m_files.find (path);

    return found == m_files.end () ? std::nullopt : std::optional<std::vector<uint8_t>> (found->second);
}

std::optional<std::string> ProjectBuilder::fileText (const std::string& path) const {
    if (path == "scene.json") {
	return m_scene.text ();
    }

    if (path == "project.json") {
	return writeStyled (m_project);
    }

    const auto found = m_files.find (path);

    return found == m_files.end ()
	? std::nullopt
	: std::optional<std::string> (std::string (found->second.begin (), found->second.end ()));
}

void ProjectBuilder::removeFile (const std::string& path) { m_files.erase (path); }

std::vector<uint8_t> ProjectBuilder::package () const {
    std::vector<PackedFile> packed;

    packed.reserve (m_files.size () + 1);

    for (const auto& [path, data] : m_files) {
	if (path != "scene.json" && path != "project.json") {
	    packed.push_back ({ path, data });
	}
    }

    packed.push_back ({ "scene.json", bytesOf (m_scene.text ()) });
    std::sort (packed.begin (), packed.end (), [] (const PackedFile& a, const PackedFile& b) {
	return a.name < b.name;
    });

    return writePackage (packed);
}
}
