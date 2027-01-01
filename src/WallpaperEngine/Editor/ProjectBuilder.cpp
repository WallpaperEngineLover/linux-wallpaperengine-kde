#include "ProjectBuilder.h"

#include "SkeletalModel.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>
#include <string_view>
#include <tuple>

#include "AssetJson.h"
#include "FreeImagePng.h"
#include "ModelFeatures.h"

#include "ObjectTemplates.h"
#include "PackageWriter.h"
#include "PathSafety.h"
#include "PuppetCompiler.h"
#include "TexturePreview.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

namespace WallpaperEngine::Editor {
using nlohmann::json;

namespace {
    std::vector<uint8_t> bytesOf (const std::string& text) { return { text.begin (), text.end () }; }

    std::string safeIdentifier (const std::string& text) {
	std::string out;

	for (const char c : text) {
	    out += std::isalnum (static_cast<unsigned char> (c)) || c == '_' || c == '-' ? c : '_';
	}

	return shortName (std::move (out));
    }

    std::string freeName (const std::string& wanted, const std::function<bool (const std::string&)>& taken) {
	std::string name = wanted;

	for (int n = 2; taken (name); n++) {
	    name = wanted + "_" + std::to_string (n);
	}

	return name;
    }
}

ProjectBuilder ProjectBuilder::create2D (const std::string& title, int width, int height) {
    ProjectBuilder project;

    project.m_scene = SceneDocument::blank2D (width, height);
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

    return project;
}

TextureOptions importedImageOptions () {
    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;
    options.halfMipmaps = true;
    options.clampUvs = true;
    options.bleedTransparent = true;

    return options;
}

TextureOptions importedAnimationOptions () {
    TextureOptions options = importedImageOptions ();

    options.mipmaps = false;
    options.pointFilter = true;

    return options;
}

namespace {
    std::string pictureExtension (const std::vector<uint8_t>& bytes) {
	const std::string_view head (
	    reinterpret_cast<const char*> (bytes.data ()), std::min<size_t> (bytes.size (), 12)
	);

	switch (sourceFileOf (bytes)) {
	    case TextureOptions::SourceFile::Png:
		return ".png";
	    case TextureOptions::SourceFile::Jpeg:
		return ".jpg";
	    default:
		break;
	}

	if (head.starts_with ("GIF8")) {
	    return ".gif";
	}

	if (head.starts_with ("BM")) {
	    return ".bmp";
	}

	return head.starts_with ("RIFF") && head.ends_with ("WEBP") ? ".webp" : ".tga";
    }

}

std::map<std::string, std::vector<uint8_t>> textureFiles (
    const std::string& name, const TextureImage& image, const TextureOptions& options, const std::string& stored
) {
    const std::string stem = "materials/" + name;
    const TextureOptions used = options.sourceBytes.empty () ? withSource (options, freeImagePng (image)) : options;
    const json before = parseOrDiscard (stored);
    json settings = textureSettingsOf (used);

    if (before.is_object () && before.contains ("editor")) {
	settings["editor"] = before["editor"];
    }

    return { { stem + ".tex", compileTexture (image, used) },
	     { stem + ".tex-json", bytesOf (writeStyled (settings)) },
	     { stem + pictureExtension (used.sourceBytes), used.sourceBytes } };
}

int ProjectBuilder::addImage (
    const std::string& name, const TextureImage& image, const TextureOptions& options,
    std::optional<std::pair<float, float>> origin, std::optional<std::pair<float, float>> cropOffset
) {
    const auto [width, height] = texturePictureSize (image, options);

    for (auto& [path, bytes] : textureFiles (name, image, options)) {
	m_files[path] = std::move (bytes);
    }

    return addImageFiles (name, width, height, false, origin, cropOffset);
}

int ProjectBuilder::addSprite (
    const std::string& name, const std::optional<TextureImage>& image,
    const std::function<bool (const std::string&)>& taken
) {
    const auto exists = [this, &taken] (const std::string& path) { return hasFile (path) || (taken && taken (path)); };
    std::string texture = "sprites/sunsprite_greyscale";
    std::string base = "sunsprite_greyscale";

    if (image) {
	TextureOptions options;

	options.encoding = TextureEncoding::Rgba8888;
	options.clampUvs = true;
	options.halfMipmaps = true;
	m_files["materials/" + name + ".tex"] = compileTexture (*image, options);
	texture = name;
	base = name;
    }

    std::string stem = base + "_sprite";

    for (int n = 1; exists ("materials/" + stem + ".json"); n++) {
	stem = base + "_" + std::to_string (n) + "_sprite";
    }

    const json material = { { "passes",
			      json::array (
				  { { { "blending", "additive" },
				      { "combos", { { "LIGHTING", 0 }, { "RECEIVESHADOWS", 1 }, { "SPRITE", 1 } } },
				      { "cullmode", "nocull" },
				      { "depthtest", "disabled" },
				      { "depthwrite", "disabled" },
				      { "shader", "billboard4" },
				      { "textures", json::array ({ texture }) } } }
			      ) } };
    const std::string path = "materials/" + stem + ".json";

    m_files[path] = bytesOf (writeStyled (material));

    return m_scene.addObject ({ { "name", stem }, { "sprite", path } });
}

int ProjectBuilder::addAnimatedImage (
    const std::string& name, const std::vector<TextureImage>& frames, const std::vector<float>& seconds,
    const TextureOptions& options, std::optional<std::pair<float, float>> origin
) {
    if (frames.empty ()) {
	throw std::runtime_error ("an animated image needs frames");
    }

    m_files["materials/" + name + ".tex"] = compileSpriteSheet (frames, seconds, options);
    m_files["materials/" + name + ".tex-json"] = bytesOf (writeStyled (textureSettingsOf (options)));

    if (!options.sourceBytes.empty ()) {
	m_files["materials/" + name + pictureExtension (options.sourceBytes)] = options.sourceBytes;
    }

    return addImageFiles (name, frames[0].width, frames[0].height, frames.size () > 1, origin);
}

bool ProjectBuilder::perspective () const {
    const json* general = objectAt (m_scene.root (), { "general" });

    return general == nullptr || objectAt (*general, { "orthogonalprojection" }) == nullptr;
}

// of the scene as it is now, its size can be another one since it was opened
std::pair<float, float> ProjectBuilder::middle () const {
    const json* size = objectAt (m_scene.root (), { "general", "orthogonalprojection" });
    const json& stored = size != nullptr ? *size : json::object ();

    // library scenes have nulls here now and then: a value that is not a number keeps the default
    return { static_cast<float> (numberField<int> (stored, "width", 1920)) / 2.0f,
	     static_cast<float> (numberField<int> (stored, "height", 1080)) / 2.0f };
}

int ProjectBuilder::addImageFiles (
    const std::string& name, int width, int height, bool spriteSheet, std::optional<std::pair<float, float>> origin,
    std::optional<std::pair<float, float>> cropOffset
) {
    json combos = json::object ();

    if (spriteSheet) {
	combos["SPRITESHEET"] = 1;
    }

    // among models a picture has to hide what is behind it and be hidden
    const char* const depth = perspective () ? "enabled" : "disabled";
    const json material = { { "passes",
			      json::array (
				  { { { "blending", "translucent" },
				      { "combos", combos },
				      { "cullmode", "nocull" },
				      { "depthtest", depth },
				      { "depthwrite", depth },
				      { "shader", "genericimage4" },
				      { "textures", json::array ({ name }) } } }
			      ) } };
    json model = { { "autosize", true }, { "material", "materials/" + name + ".json" } };

    if (cropOffset) {
	model["cropoffset"] = ObjectTemplates::vector2 (cropOffset->first, cropOffset->second);
    }

    m_files["materials/" + name + ".json"] = bytesOf (writeStyled (material));
    m_files["models/" + name + ".json"] = bytesOf (writeStyled (model));

    const auto [x, y] = origin.value_or (middle ());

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
    std::map<std::string, std::string> materialFile, textureName;
    const auto holds = [] (const std::map<std::string, std::string>& names, const std::string& name) {
	return std::ranges::any_of (names, [&name] (const auto& entry) { return entry.second == name; });
    };

    for (const ObjMesh& mesh : model.meshes) {
	if (materialFile.count (mesh.material)) {
	    continue;
	}

	const std::string label = mesh.material.empty () ? "default" : mesh.material;
	// two materials that differ only in the characters that were replaced would share a file
	const std::string unique = freeName (safeIdentifier (label), [&] (const std::string& name) {
	    return holds (materialFile, materials + name + ".json");
	});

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
		if (!textureName.contains (info.texture)) {
		    // a/skin.png and b/skin.png are two pictures
		    const std::string clean
			= freeName (safeIdentifier (fileStem (info.texture)), [&] (const std::string& wanted) {
			      return holds (textureName, wanted);
			  });

		    m_files[materials + clean + ".tex"] = compileTexture (picture->second, {});
		    textureName[info.texture] = clean;
		}

		pass["textures"] = json::array ({ "models/" + name + "/" + textureName[info.texture] });
	    }
	}

	m_files[materials + unique + ".json"] = bytesOf (writeStyled (json { { "passes", json::array ({ pass }) } }));
	materialFile[mesh.material] = materials + unique + ".json";
    }

    m_files[base + name + ".mdl"] = compileStaticModel (model, [&materialFile] (const std::string& material) {
	return materialFile.at (material);
    });

    const auto [x, y] = origin.value_or (middle ());

    return m_scene.addObject (
	{ { "angles", "0.00000 0.00000 0.00000" },
	  { "model", base + name + ".mdl" },
	  { "name", name },
	  { "origin", ObjectTemplates::vector3 (x, y, 0.0f) },
	  { "scale", ObjectTemplates::vector3 (size, size, size) } }
    );
}

namespace {
    using FileMap = std::map<std::string, SharedBytes>;

    // an .fbx with animations goes the way resourcecompiler64 takes it: the skeleton, the weights and the clips (a
    // scene without any is read again without its bones, like the static path does); nothing for a file without a
    // skeleton or one the animation reader cannot make sense of
    std::optional<SkeletalModel> compileAnimatedModel (
	const std::string& fbx, const std::string& name, std::vector<std::string>& clips, bool vertexColors
    ) {
	if (fbx.empty ()) {
	    return std::nullopt;
	}

	std::optional<Assimp::Scene> imported = Assimp::importAnimatedFbxScene (fbx);

	if (!imported) {
	    return std::nullopt;
	}

	Assimp::Scene& scene = *imported;

	Assimp::postProcess (scene);

	SkeletalOptions options;

	options.vertexColors = vertexColors
	    && std::any_of (scene.meshes.begin (), scene.meshes.end (),
			    [] (const Assimp::Mesh& mesh) { return !mesh.colors.empty (); });

	try {
	    auto skeletal = compileSkeletalScene (
		scene, true,
		[name] (const std::string& material) {
		    return defaultMaterialPath ("materials/models/" + name, material);
		},
		options
	    );

	    for (const auto& animation : scene.animations) {
		clips.push_back (animation.name);
	    }

	    return skeletal;
	} catch (const NoSkeleton&) {
	    return std::nullopt;
	}
    }

    // what decides a model material's json beyond its texture: WE 2.9's features file, the billboard submeshes of an
    // .osmodel and the import's vertex colours choice
    struct MaterialRules {
	const ModelFeatures* features = nullptr;
	const std::map<std::string, std::string>* featureNameOf = nullptr;
	const std::set<std::string>* billboards = nullptr;
	bool vertexColors = false;
    };

    // a picture of a model under the name it got: wood/colour.png and stone/colour.png are two pictures, and so are a
    // colour and a normal map of one name
    struct NamedPicture {
	std::string stem;
	const std::vector<uint8_t>* file;
	bool normalMap;
	json made;
    };

    std::string addModelTexture (
	FileMap& files, const std::string& name, const ProjectBuilder::ModelTexture& picture, const std::string& file,
	bool normalMap, const TextureOptions& options, const ModelFeatures* features,
	std::vector<NamedPicture>& pictures
    ) {
	const std::string materials = "materials/models/" + name + "/";
	const std::string& written = picture.fileName.empty () ? file : picture.fileName;
	const std::string stem = freeName (assetName (fileStem (written)), [&] (const std::string& wanted) {
	    return std::ranges::any_of (pictures, [&] (const NamedPicture& other) {
		return Data::Utils::lowerCase (other.stem) == Data::Utils::lowerCase (wanted)
		    && (other.normalMap != normalMap || *other.file != picture.file);
	    });
	});

	// the editor looks for it by its extension, in lower case
	const std::string own = Data::Utils::lowerExtension (written.substr (written.find_last_of ("/\\") + 1));
	const std::string extension = own.empty () ? pictureExtension (picture.file) : own;
	json settings = { { "nonpoweroftwo", true } };
	TextureOptions used = options;

	if (normalMap) {
	    // the editor's normal map template (2.8.42 and 2.9.50): vectors in two channels with half the mipmaps,
	    // always clamped; the material's texture settings do not reach it
	    used = {};
	    used.encoding = TextureEncoding::Rg88;
	    used.normalizeVectors = true;
	    used.halfMipmaps = true;
	    used.clampUvs = true;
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

	if (features != nullptr) {
	    const TextureFeatures sampler = features->texture (file);

	    for (const auto& [on, key, flag] :
		 { std::tuple { sampler.clampU, "clampu", &TextureOptions::clampU },
		   std::tuple { sampler.clampV, "clampv", &TextureOptions::clampV },
		   std::tuple { sampler.mirrorU, "mirroru", &TextureOptions::mirrorU },
		   std::tuple { sampler.mirrorV, "mirrorv", &TextureOptions::mirrorV } }) {
		if (on) {
		    settings[key] = true;
		    used.*flag = true;
		}
	    }
	}

	files[materials + stem + extension] = picture.file;
	files[materials + stem + ".tex-json"] = bytesOf (writeStyled (settings));

	// many materials can share one big picture
	const auto same = [&stem] (const NamedPicture& other) { return other.stem == stem; };
	const auto last = std::find_if (pictures.rbegin (), pictures.rend (), same);
	json made = textureSettingsOf (used);

	if (last == pictures.rend () || last->made != made) {
	    files[materials + stem + ".tex"] = compileTexture (picture.image, used);
	}

	pictures.push_back ({ stem, &picture.file, normalMap, std::move (made) });

	return "models/" + name + "/" + stem;
    }

    void addModelMaterials (
	FileMap& files, const std::string& name, const std::vector<std::string>& labelsOfMeshes,
	const std::map<std::string, std::string>& textureOfMaterial,
	const std::map<std::string, ProjectBuilder::ModelTexture>& textures,
	const std::map<std::string, ProjectBuilder::ModelMaterialPick>& picks, const TextureOptions& options,
	const MaterialRules& rules = {}
    ) {
	std::vector<NamedPicture> pictures;
	std::set<std::string> done;

	for (const std::string& meshMaterial : labelsOfMeshes) {
	    // a model of many parts has one label for each
	    if (!done.insert (meshMaterial).second) {
		continue;
	    }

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
	    json constants = json::object ();

	    // the import's order: features, vertex colours, then a billboard's shader
	    if (rules.features != nullptr) {
		const auto named = rules.featureNameOf != nullptr
		    ? rules.featureNameOf->find (meshMaterial)
		    : std::map<std::string, std::string>::const_iterator {};
		const std::string lookup
		    = rules.featureNameOf != nullptr && named != rules.featureNameOf->end () ? named->second : label;

		ModelFeatures::apply (
		    rules.features->material (lookup, file != textureOfMaterial.end () ? file->second : label), pass,
		    constants
		);
	    }

	    if (rules.vertexColors) {
		pass["combos"]["VERTEXCOLOR"] = 1;
	    }

	    if (rules.billboards != nullptr && rules.billboards->contains (meshMaterial)) {
		pass["shader"] = "billboard4";
		pass["combos"]["RECEIVESHADOWS"] = 0;
	    }

	    if (picture != textures.end ()) {
		list.push_back (addModelTexture (
		    files, name, picture->second, diffuseFile, false,
		    pick != picks.end () && pick->second.options ? *pick->second.options : options, rules.features,
		    pictures
		));
	    } else {
		constants["Alpha"] = 1;
		constants["Color"] = "1 1 1";
		list.push_back ("util/white");
	    }

	    if (normal != textures.end ()) {
		list.push_back (addModelTexture (
		    files, name, normal->second, normal->first, true, options, rules.features, pictures
		));
	    }

	    if (!constants.empty ()) {
		pass["constantshadervalues"] = constants;
	    }

	    pass["textures"] = list;
	    files[defaultMaterialPath ("materials/models/" + name, label)]
		= bytesOf (writeStyled (json { { "passes", json::array ({ pass }) } }));
	}
    }
}

namespace {
    json modelLayer (const std::string& name, float height, const ModelPlacement& placement) {
	json layer = { { "disablepropagation", false },
		       { "model", "models/" + name + "/" + name + ".mdl" },
		       { "name", name },
		       { "solid", true } };

	if (placement.autoScale) {
	    layer["scale"] = ObjectTemplates::autoScaleVector (height);
	}

	if (placement.origin) {
	    layer["origin"] = ObjectTemplates::compactVector3 (
		(*placement.origin)[0], (*placement.origin)[1], (*placement.origin)[2]
	    );
	}

	return layer;
    }
}

int ProjectBuilder::addModel3D (
    const std::string& name, const std::string& obj, const std::string& mtl,
    const std::map<std::string, ModelTexture>& textures, const TextureOptions& options,
    const std::map<std::string, ModelMaterialPick>& picks, const std::string& fbx, const ModelFeatures* features,
    bool vertexColors, const ModelPlacement& placement
) {
    std::vector<std::string> skeletalClips;
    const std::optional<SkeletalModel> skeletal = compileAnimatedModel (fbx, name, skeletalClips, vertexColors);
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

    const bool hasColors = skeletal ? skeletal->hasVertexColors : model.hasVertexColors;
    const bool coloured = hasColors && vertexColors;
    json config = {
	{ "hasvertexcolors", hasColors }, { "normals", true }, { "separatematerials", true }, { "tangentspace", true }
    };

    if (coloured) {
	config["vertexcolors"] = true;
    }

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

    addModelMaterials (
	m_files, name, labelsOfMeshes, textureOfMaterial, textures, picks, options,
	MaterialRules { features, nullptr, nullptr, coloured }
    );

    if (skeletal) {
	m_files[base + name + ".mdl"] = skeletal->mdl;
    } else {
	m_files[base + name + ".mdl"] = compileStaticModel26 (
	    model,
	    [&name] (const std::string& material) {
		return defaultMaterialPath ("materials/models/" + name, material);
	    },
	    coloured
	);
    }

    const UndoStep step (m_scene);
    const int object = m_scene.addObject (
	modelLayer (name, skeletal ? skeletal->height : model.bounds[4] - model.bounds[1], placement)
    );

    if (!skeletalClips.empty ()) {
	m_scene.setProperty (
	    object, "animationlayers",
	    json::array ({ ObjectTemplates::animationLayer (m_scene.nextId (), 1, skeletalClips.front ()) })
	);
    }

    return object;
}

int ProjectBuilder::addOpenSpaceModel3D (
    const std::string& name, const std::string& osmodel, const std::vector<uint8_t>& buffer,
    const std::map<std::string, ModelTexture>& textures, const TextureOptions& options,
    const std::map<std::string, ModelMaterialPick>& picks, const ModelFeatures* features, bool vertexColors,
    const ModelPlacement& placement
) {
    const SkeletalModel probe
	= compileOpenSpaceModel (osmodel, buffer, [] (const std::string& material) { return material; });
    json config = { { "hasvertexcolors", probe.hasVertexColors },
		    { "normals", true },
		    { "separatematerials", true },
		    { "tangentspace", true } };

    if (probe.hasVertexColors && vertexColors) {
	config["vertexcolors"] = true;
    }

    const SkeletalModel model = compileOpenSpaceModel (
	osmodel, buffer,
	[&name] (const std::string& material) { return defaultMaterialPath ("materials/models/" + name, material); },
	config.dump ()
    );
    const json document = json::parse (osmodel);
    const std::string base = "models/" + name + "/";
    const std::string uri = document.at ("buffers").at (0).at ("uri").get<std::string> ();

    if (!staysInside (uri) || uri.find ('\\') != std::string::npos) {
	throw std::runtime_error ("the model's buffer is not next to it: " + uri);
    }

    m_files[base + name + ".osmodel"] = bytesOf (osmodel);
    m_files[base + uri] = buffer;

    m_files[base + name + ".json"] = bytesOf (writeStyled (config));

    std::vector<std::string> labels;

    for (const std::string& label : model.materials) {
	if (std::find (labels.begin (), labels.end (), label) == labels.end ()) {
	    labels.push_back (label);
	}
    }

    addModelMaterials (
	m_files, name, labels, model.textureOfMaterial, textures, picks, options,
	MaterialRules { features, &model.featureNameOf, &model.billboardMaterials,
			model.hasVertexColors && vertexColors }
    );
    m_files[base + name + ".mdl"] = model.mdl;

    const UndoStep step (m_scene);
    const int object = m_scene.addObject (modelLayer (name, model.height, placement));

    if (!model.clips.empty ()) {
	m_scene.setProperty (
	    object, "animationlayers",
	    json::array (
		{ ObjectTemplates::animationLayer (
		    m_scene.nextId (), static_cast<int> (model.clips.front ().id), model.clips.front ().name
		) }
	    )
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

    const TextureImage sheet = compiledPicture (image, options);
    const std::vector<uint8_t> alpha = sheetAlpha (sheet);
    const PuppetPicture picture { sheet.width, sheet.height, alpha.data () };
    const auto mdl = compilePuppet (source, &picture);
    const UndoStep step (m_scene);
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
	const json layer = ObjectTemplates::animationLayer (
	    m_scene.nextId (), clip.value ("id", 0), clip.value ("name", std::string ("Animation 1"))
	);

	m_scene.setProperty (id, "animationlayers", json::array ({ layer }));
    }

    return id;
}

std::map<std::string, std::vector<uint8_t>> ProjectBuilder::files () const {
    std::map<std::string, std::vector<uint8_t>> all (m_files.begin (), m_files.end ());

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

bool ProjectBuilder::applyTo (
    const std::filesystem::path& root, std::string& failed,
    const std::function<bool (const std::string&, const std::vector<uint8_t>&)>& write
) const {
    const bool written = forEachFile ([&] (const std::string& name, const std::vector<uint8_t>& bytes) {
	failed = name;

	return staysInside (name) && write (name, bytes);
    });

    if (!written) {
	return false;
    }

    for (const std::string& path : m_deleted) {
	std::error_code ignored;

	if (staysInside (path) && !m_files.contains (path)) {
	    std::filesystem::remove (root / path, ignored);
	}
    }

    return true;
}

std::vector<std::string> ProjectBuilder::filePaths () const {
    std::vector<std::string> paths;

    paths.reserve (m_files.size ());
    for (const auto& entry : m_files) {
	paths.push_back (entry.first);
    }

    return paths;
}

ProjectBuilder ProjectBuilder::withoutHistory () const {
    ProjectBuilder copy;

    copy.m_scene = m_scene.withoutHistory ();
    copy.m_project = m_project;
    copy.m_projectChanged = m_projectChanged;
    copy.m_files = m_files;
    copy.m_deleted = m_deleted;

    return copy;
}

void ProjectBuilder::setProjectValue (const std::string& key, json value) {
    m_project[key] = std::move (value);
    m_projectChanged = true;
}

void ProjectBuilder::addFile (const std::string& path, SharedBytes data) { m_files[path] = std::move (data); }

std::optional<SharedBytes> ProjectBuilder::sharedFile (const std::string& path) const {
    const auto found = m_files.find (path);

    return found == m_files.end () ? std::nullopt : std::optional (found->second);
}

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

void ProjectBuilder::deleteFile (const std::string& path) {
    m_files.erase (path);
    m_deleted.insert (path);
}

std::vector<uint8_t> ProjectBuilder::package () const {
    std::map<std::string, std::vector<uint8_t>> files (m_files.begin (), m_files.end ());

    files["scene.json"] = bytesOf (m_scene.text ());

    return writeProjectPackage (std::move (files));
}
}
