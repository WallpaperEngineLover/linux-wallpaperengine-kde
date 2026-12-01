// Command line front of the editor library (src/WallpaperEngine/Editor): the files the original editor and its
// compilers write, made without them. Not part of the packages, `cmake --build <dir> --target lwe-editor-tool`.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>

#include "WallpaperEngine/Data/Assets/Package.h"
#include "WallpaperEngine/Data/Parsers/PackageParser.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/AssimpScene.h"
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/FbxReader.h"
#include "WallpaperEngine/Editor/FileIo.h"
#include "WallpaperEngine/Editor/MaterialSchema.h"
#include "WallpaperEngine/Editor/ModelCompiler.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PackageWriter.h"
#include "WallpaperEngine/Editor/ProjectBuilder.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"
#include "WallpaperEngine/Editor/StyledJsonWriter.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"
#include "WallpaperEngine/Editor/UnusedAssets.h"
#include "WallpaperEngine/Media/CoverImage.h"

using WallpaperEngine::Editor::hasString;

namespace fs = std::filesystem;
using namespace WallpaperEngine;
using nlohmann::json;

namespace {
std::string slurp (const fs::path& path) {
    const auto bytes = Editor::readBytes (path);

    return { bytes.begin (), bytes.end () };
}

void spit (const fs::path& path, const std::vector<uint8_t>& bytes) {
    if (!Editor::writeBytes (path, bytes)) {
	throw std::runtime_error ("cannot write " + path.string ());
    }
}

void spit (const fs::path& path, const std::string& text) {
    if (!Editor::writeText (path, text)) {
	throw std::runtime_error ("cannot write " + path.string ());
    }
}

std::string loadModelSource (const fs::path& file, std::string& library, std::string* original = nullptr) {
    const std::string text = slurp (file);

    if (file.extension () == ".fbx") {
	if (original != nullptr) {
	    *original = text;
	}

	return Editor::fbxToObj (text, library);
    }

    for (const std::string& name : Editor::objMaterialLibraries (text)) {
	const auto path = file.parent_path () / name;

	if (fs::exists (path)) {
	    library += slurp (path) + "\n";
	}
    }

    return text;
}

Editor::TextureImage load (const fs::path& path) {
    const auto image = Media::loadCoverImage (path);

    if (!image) {
	throw std::runtime_error ("cannot decode " + path.string ());
    }

    Editor::TextureImage out;

    out.width = image->width;
    out.height = image->height;
    out.rgba = image->rgba;

    return out;
}

int texture (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool tex <image> <out.tex> [options.tex-json]\n";
	return 2;
    }

    // the original reads <image name>.tex-json next to the image when no options file is given
    fs::path options = args.size () > 2 ? fs::path (args[2]) : fs::path (args[0]).replace_extension (".tex-json");
    json settings = json::object ();

    if (fs::exists (options)) {
	settings = json::parse (slurp (options));
    }

    const auto config = Editor::textureOptionsFromJson (settings);

    if (settings.contains ("imagesequence") && settings["imagesequence"].is_array ()) {
	std::vector<Editor::TextureImage> frames;

	for (const auto& name : settings["imagesequence"]) {
	    frames.push_back (load (fs::path (args[0]).parent_path () / name.get<std::string> ()));
	}

	spit (args[1], Editor::compileSpriteSheet (frames, settings.value ("frameduration", 0.1f), config));

	return 0;
    }

    spit (args[1], Editor::compileTexture (load (args[0]), config));

    return 0;
}

Editor::PuppetMasks maskPictures (const json& source, const std::string& sourcePath) {
    Editor::PuppetMasks masks;

    if (!source.is_object () || !source.contains ("puppet") || !source["puppet"].is_object ()
	|| !source["puppet"].contains ("clippingmasks") || !source["puppet"]["clippingmasks"].is_array ()) {
	return masks;
    }

    std::filesystem::path root = std::filesystem::absolute (sourcePath).parent_path ();

    while (root.has_parent_path () && root.filename () != "models") {
	root = root.parent_path ();
    }

    root = root.parent_path ();

    for (const auto& entry : source["puppet"]["clippingmasks"]) {
	if (!hasString (entry, "texture")) {
	    continue;
	}

	const std::string name = entry["texture"].get<std::string> ();
	const auto file = root / "materials" / (name + ".png");

	if (!std::filesystem::exists (file)) {
	    continue;
	}

	const Editor::TextureImage image = load (file.string ());

	masks[name] = { image.width, image.height, image.rgba };
    }

    return masks;
}

int puppet (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool mdl <puppet.json> <out.mdl> [picture]   (the picture is needed for an "
		     "automatic mesh)\n";
	return 2;
    }

    const json source = json::parse (slurp (args[0]));
    const Editor::PuppetMasks masks = maskPictures (source, args[0]);

    if (args.size () > 2) {
	const Editor::TextureImage image = load (args[2]);
	std::vector<uint8_t> alpha (static_cast<size_t> (image.width) * image.height);

	for (size_t i = 0; i < alpha.size (); i++) {
	    alpha[i] = image.rgba[i * 4 + 3];
	}

	const Editor::PuppetPicture picture { image.width, image.height, alpha.data () };

	spit (args[1], Editor::compilePuppet (source, &picture, &masks));

	return 0;
    }

    spit (args[1], Editor::compilePuppet (source, nullptr, &masks));

    return 0;
}

// weights <puppet.json> <picture> <out.json> [smooth|normalize|lock|unlock]: the puppet source with `puppet.weights`
// filled the way the editor does when a skeleton is confirmed (automatic mesh of the picture, bones of the source);
// `smooth` and `normalize` are the editor's Smooth all Weights and Normalize all Weights on the weights the source
// already has, `lock` is Lock Geometry for Vertex Editing (the source needs its `puppet.weights`, the output is the
// fixed mesh), `unlock` drops that mesh again
int weights (const std::vector<std::string>& args) {
    if (args.size () < 3) {
	std::cerr
	    << "usage: lwe-editor-tool weights <puppet.json> <picture> <out.json> [smooth|normalize|lock|unlock]\n";
	return 2;
    }

    const Editor::TextureImage image = load (args[1]);
    std::vector<uint8_t> alpha (static_cast<size_t> (image.width) * image.height);

    for (size_t i = 0; i < alpha.size (); i++) {
	alpha[i] = image.rgba[i * 4 + 3];
    }

    const Editor::PuppetPicture picture { image.width, image.height, alpha.data () };
    json source = json::parse (slurp (args[0]));

    const std::string mode = args.size () > 3 ? args[3] : std::string ();

    if (mode == "smooth") {
	source["puppet"]["weights"] = Editor::smoothPuppetWeights (source, picture);
    } else if (mode == "normalize") {
	source["puppet"]["weights"] = Editor::normalizePuppetWeights (source, picture);
    } else if (mode == "lock") {
	source = Editor::lockedPuppetSource (source, picture);
    } else if (mode == "unlock") {
	source = Editor::unlockedPuppetSource (source);
    } else {
	source["puppet"]["weights"] = Editor::automaticPuppetWeights (source, picture);
    }
    spit (args[2], source.dump (1, '\t'));

    return 0;
}

int pack (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool pkg <out.pkg> <folder>\n";
	return 2;
    }

    std::vector<fs::path> paths;

    for (const auto& entry : fs::recursive_directory_iterator (args[1])) {
	if (entry.is_regular_file ()) {
	    paths.push_back (entry.path ());
	}
    }

    std::sort (paths.begin (), paths.end ());

    std::vector<Editor::PackedFile> files;

    for (const auto& path : paths) {
	const std::string data = slurp (path);

	files.push_back (
	    { fs::relative (path, args[1]).generic_string (), std::vector<uint8_t> (data.begin (), data.end ()) }
	);
    }

    spit (args[0], Editor::writePackage (files));

    return 0;
}

void saveProject (const fs::path& root, const Editor::ProjectBuilder& project) {
    project.forEachFile ([&root] (const std::string& path, const std::vector<uint8_t>& data) {
	fs::create_directories ((root / path).parent_path ());
	spit (root / path, data);

	return true;
    });
}

int created (const std::vector<std::string>& args) {
    if (args.size () < 4) {
	std::cerr << "usage: lwe-editor-tool new <folder> <title> <width> <height>\n";
	return 2;
    }

    saveProject (args[0], Editor::ProjectBuilder::create2D (args[1], std::stoi (args[2]), std::stoi (args[3])));

    return 0;
}

int compileObj (const std::vector<std::string>& args) {
    if (args.size () < 3) {
	std::cerr
	    << "usage: lwe-editor-tool obj <model.obj> <out.mdl> <material folder>   (like resourcecompiler64 -mdl)\n";
	return 2;
    }

    std::string library;
    const std::string text = loadModelSource (args[0], library);

    const auto model = Editor::parseObj (text, library, Editor::ObjMode::Compiler);
    const std::string& folder = args[2];
    const auto bytes = Editor::compileStaticModel23 (model, [&folder] (const std::string& material) {
	return Editor::defaultMaterialPath (folder, material);
    });

    spit (args[1], bytes);

    return 0;
}

int created3D (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool new3d <folder> <title>\n";
	return 2;
    }

    saveProject (args[0], Editor::ProjectBuilder::create3D (args[1]));

    return 0;
}

int addModel3D (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool add-model3d <project folder> <model.obj> [name] [--texture <png>] "
		     "[--normal <png>] [--clamp] [--nomip] [--pixel]\n";
	return 2;
    }

    const fs::path root = args[0];
    const fs::path file = args[1];
    std::string name = file.stem ().string ();
    std::string texture, normal;
    Editor::TextureOptions options;

    for (size_t i = 2; i < args.size (); i++) {
	if (args[i] == "--texture" && i + 1 < args.size ()) {
	    texture = args[++i];
	} else if (args[i] == "--normal" && i + 1 < args.size ()) {
	    normal = args[++i];
	} else if (args[i] == "--clamp") {
	    options.clampUvs = true;
	} else if (args[i] == "--nomip") {
	    options.mipmaps = false;
	} else if (args[i] == "--pixel") {
	    options.pointFilter = true;
	} else {
	    name = args[i];
	}
    }

    std::string library, original;
    const std::string text = loadModelSource (file, library, &original);
    std::map<std::string, Editor::ProjectBuilder::ModelTexture> textures;

    for (const auto& [material, info] : Editor::parseObj (text, library).materials) {
	const auto path = file.parent_path () / info.texture;

	if (!info.texture.empty () && fs::exists (path) && !textures.count (info.texture)) {
	    const std::string data = slurp (path);

	    textures[info.texture] = { std::vector<uint8_t> (data.begin (), data.end ()), load (path.string ()) };
	}
    }

    std::map<std::string, Editor::ProjectBuilder::ModelMaterialPick> picks;

    for (const std::string& chosen : { texture, normal }) {
	if (!chosen.empty ()) {
	    const std::string data = slurp (chosen);

	    textures[chosen] = { std::vector<uint8_t> (data.begin (), data.end ()), load (chosen) };
	}
    }

    if (!texture.empty () || !normal.empty ()) {
	for (const auto& mesh : Editor::parseObj (text, library, Editor::ObjMode::Compiler).meshes) {
	    picks[mesh.material] = { texture, normal };
	}
    }

    auto project = Editor::ProjectBuilder::open (slurp (root / "scene.json"), slurp (root / "project.json"));
    const int id = project.addModel3D (name, text, library, textures, options, picks, original);

    saveProject (root, project);
    std::cout << "layer " << id << "\n";

    return 0;
}

int addImage (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool add-image <project folder> <image> [name] [options.tex-json]\n";
	return 2;
    }

    const fs::path root = args[0];
    const std::string name = args.size () > 2 ? args[2] : fs::path (args[1]).stem ().string ();
    fs::path optionsPath = args.size () > 3 ? fs::path (args[3]) : fs::path (args[1]).replace_extension (".tex-json");
    const Editor::TextureOptions options = fs::exists (optionsPath)
	? Editor::textureOptionsFromJson (json::parse (slurp (optionsPath)))
	: Editor::TextureOptions {};
    auto project = Editor::ProjectBuilder::open (slurp (root / "scene.json"), slurp (root / "project.json"));
    const Editor::TextureImage source = load (args[1]);

    const int id = project.addImage (name, source, options);

    saveProject (root, project);
    std::cout << "layer " << id << "\n";

    return 0;
}

struct SceneEdit {
    const char* usage;
    size_t words;
    int (*apply) (Editor::ProjectBuilder& project, const std::vector<std::string>& args);
};

int addSolid (Editor::ProjectBuilder& project, const std::vector<std::string>& args) {
    return project.scene ().addObject (
	Editor::ObjectTemplates::solidLayer (
	    args[1], std::stof (args[2]), std::stof (args[3]), std::stof (args[4]), std::stof (args[5]),
	    args.size () > 6 ? args[6] : "1.00000 1.00000 1.00000"
	)
    );
}

int addLight (Editor::ProjectBuilder& project, const std::vector<std::string>& args) {
    return project.scene ().addObject (
	Editor::ObjectTemplates::light (args[1], std::stof (args[2]), std::stof (args[3]), std::stof (args[4]))
    );
}

int addText (Editor::ProjectBuilder& project, const std::vector<std::string>& args) {
    return project.scene ().addObject (
	Editor::ObjectTemplates::text (args[1], std::stof (args[2]), std::stof (args[3]))
    );
}

int setProperty (Editor::ProjectBuilder& project, const std::vector<std::string>& args) {
    const int id = std::stoi (args[1]);

    project.scene ().setProperty (id, args[2], json::parse (args[3]));

    return id;
}

const std::map<std::string, SceneEdit>& sceneEdits () {
    static const std::map<std::string, SceneEdit> table = {
	{ "add-solid", { "add-solid <folder> <name> <w> <h> <x> <y> [color]", 6, addSolid } },
	{ "add-light", { "add-light <folder> <lpoint|lspot|ldirectional> <x> <y> <z>", 5, addLight } },
	{ "add-text", { "add-text <folder> <text> <x> <y>", 4, addText } },
	{ "set", { "set <folder> <object id> <key> <json value>", 4, setProperty } },
    };

    return table;
}

int sceneEdit (const SceneEdit& edit, const std::vector<std::string>& args) {
    if (args.size () < edit.words) {
	std::cerr << "usage: lwe-editor-tool " << edit.usage << "\n";

	return 2;
    }

    const fs::path root = args[0];
    auto project = Editor::ProjectBuilder::open (slurp (root / "scene.json"), slurp (root / "project.json"));
    const int id = edit.apply (project, args);

    saveProject (root, project);
    std::cout << "object " << id << "\n";

    return 0;
}

// add-effect <folder> <object id> <effect name> <assets folder>: copies the effect's files into the project and adds it
// to the object
int addEffect (const std::vector<std::string>& args) {
    if (args.size () < 4) {
	std::cerr << "usage: lwe-editor-tool add-effect <project folder> <object id> <effect name> <wallpaper engine "
		     "assets folder>\n";
	return 2;
    }

    const fs::path root = args[0];
    auto project = Editor::ProjectBuilder::open (slurp (root / "scene.json"), slurp (root / "project.json"));
    const auto effect = Editor::EffectPackager::makeEffect (args[3], args[2]);

    for (const auto& [path, bytes] : effect.files) {
	project.addFile (path, bytes);
    }

    const int id = project.scene ().addEffect (std::stoi (args[1]), effect.entry);

    saveProject (root, project);
    std::cout << "effect " << id << "\n";

    return 0;
}

// effects <assets folder> [effect name]: the effects of the assets, or the constants of one
int effects (const std::vector<std::string>& args) {
    if (args.empty ()) {
	std::cerr << "usage: lwe-editor-tool effects <wallpaper engine assets folder> [effect name]\n";
	return 2;
    }

    if (args.size () > 1) {
	for (const auto& constant : Editor::EffectPackager::constants (args[0], args[1])) {
	    std::cout << constant.pass << "\t" << constant.key << "\t" << constant.glslType << "\t"
		      << constant.defaultValue.dump ();

	    if (constant.hasRange) {
		std::cout << "\t[" << constant.minimum << ", " << constant.maximum << "]";
	    }

	    std::cout << "\n";
	}

	return 0;
    }

    for (const auto& name : Editor::EffectPackager::listEffects (args[0])) {
	std::cout << name << "\t" << Editor::EffectPackager::constants (args[0], name).size () << "\n";
    }

    return 0;
}

// material <assets folder> <shader> [COMBO=value ...]: what the material form offers for a shader: combos, textures and
// the constants the shader reads with those combo values
int material (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool material <wallpaper engine assets folder> <shader> [COMBO=value ...]\n";
	return 2;
    }

    const auto schema = Editor::MaterialSchema::describe (args[0], args[1]);
    std::map<std::string, int> values;

    for (const auto& combo : schema.combos) {
	values[combo.name] = combo.defaultValue;
    }

    for (size_t i = 2; i < args.size (); i++) {
	if (const size_t equals = args[i].find ('='); equals != std::string::npos) {
	    values[args[i].substr (0, equals)] = std::stoi (args[i].substr (equals + 1));
	}
    }

    for (const auto& combo : schema.combos) {
	std::cout << "combo\t" << combo.name << "\t" << combo.label << "\tdefault " << combo.defaultValue << "\t"
		  << (Editor::MaterialSchema::satisfied (combo.require, values) ? "shown" : "hidden") << "\n";
    }

    for (const auto& texture : schema.textures) {
	std::cout << "texture\t" << texture.slot << "\t" << texture.label << "\t" << texture.combo
		  << (texture.hidden ? "\thidden" : "") << "\n";
    }

    const auto used = Editor::MaterialSchema::usedUniforms (args[0], args[1], values);

    for (const auto& constant : schema.constants) {
	std::cout << "constant\t" << constant.key << "\t" << constant.label << "\t" << constant.group << "\t"
		  << constant.defaultValue.dump () << (used.count (constant.uniform) > 0 ? "\tshown" : "\tunused")
		  << "\n";
    }

    return 0;
}

// add-preset <folder> <assets folder> <preset> <variant number>: the preset variant's objects (moved to the middle of
// the scene) and files; `presets <assets folder>` lists them
int addPreset (const std::vector<std::string>& args) {
    if (args.size () == 1) {
	for (const auto& variant : Editor::EffectPackager::listPresetVariants (args[0])) {
	    std::cout << variant.preset << "\t" << variant.variant << "\t" << variant.label << "\n";
	}

	return 0;
    }

    if (args.size () < 4) {
	std::cerr << "usage: lwe-editor-tool add-preset <project folder> <assets folder> <preset> <variant number> | "
		     "presets <assets folder>\n";
	return 2;
    }

    const fs::path root = args[0];
    auto project = Editor::ProjectBuilder::open (slurp (root / "scene.json"), slurp (root / "project.json"));
    const auto preset = Editor::EffectPackager::makePreset (args[1], args[2], std::stoul (args[3]));
    const json& scene = project.scene ().root ();
    const json projection = scene.contains ("general") && scene["general"].is_object ()
	    && scene["general"].contains ("orthogonalprojection")
	? scene["general"]["orthogonalprojection"]
	: json ();
    const auto sizeOf = [&projection] (const char* key, double fallback) {
	return projection.is_object () && projection.contains (key) && projection[key].is_number ()
	    ? projection[key].get<double> ()
	    : fallback;
    };
    const double cx = sizeOf ("width", 1920) / 2.0;
    const double cy = sizeOf ("height", 1080) / 2.0;

    for (const auto& [path, bytes] : preset.files) {
	project.addFile (path, bytes);
    }

    for (json object : preset.objects) {
	if (hasString (object, "origin")) {
	    std::istringstream in (object["origin"].get<std::string> ());
	    double x = 0, y = 0, z = 0;

	    in >> x >> y >> z;
	    object["origin"] = Editor::ObjectTemplates::vector3 (
		static_cast<float> (x + cx), static_cast<float> (y + cy), static_cast<float> (z)
	    );
	}

	std::cout << "object " << project.scene ().addObject (std::move (object)) << "\n";
    }

    saveProject (root, project);

    return 0;
}

int addPuppet (const std::vector<std::string>& args) {
    if (args.size () < 3) {
	std::cerr << "usage: lwe-editor-tool add-puppet <project folder> <image> <puppet.json> [name]\n";
	return 2;
    }

    const fs::path root = args[0];
    const std::string name = args.size () > 3 ? args[3] : fs::path (args[1]).stem ().string ();
    fs::path optionsPath = fs::path (args[1]).replace_extension (".tex-json");
    const Editor::TextureOptions options = fs::exists (optionsPath)
	? Editor::textureOptionsFromJson (json::parse (slurp (optionsPath)))
	: Editor::TextureOptions {};
    auto project = Editor::ProjectBuilder::open (slurp (root / "scene.json"), slurp (root / "project.json"));
    const int id = project.addPuppet (name, load (args[1]), json::parse (slurp (args[2])), options);

    saveProject (root, project);
    std::cout << "layer " << id << "\n";

    return 0;
}

int list (const std::vector<std::string>& args) {
    if (args.empty ()) {
	std::cerr << "usage: lwe-editor-tool pkg-list <file.pkg>\n";
	return 2;
    }

    const auto package
	= Data::Parsers::PackageParser::parse (std::make_shared<std::ifstream> (args[0], std::ios::binary));

    for (const auto& file : package->files) {
	std::cout << file->length << "\t" << file->filename << "\n";
    }

    return 0;
}

int format (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool json <in.json> <out.json> [17]   (17 = the old 17 digit doubles)\n";
	return 2;
    }

    const auto style
	= args.size () > 2 && args[2] == "17" ? Editor::DoubleStyle::Digits17 : Editor::DoubleStyle::Shortest;

    spit (args[1], Editor::writeStyled (json::parse (slurp (args[0])), style));

    return 0;
}
}

namespace {
using Command = std::function<int (const std::vector<std::string>&)>;

// unused <folder>: the files of a project folder that nothing uses (Clean Project)
int unusedFiles (const std::vector<std::string>& rest) {
    for (const auto& file : WallpaperEngine::Editor::unusedAssets (rest[0])) {
	std::cout << file << std::endl;
    }

    return 0;
}

int fbxToObjText (const std::vector<std::string>& rest) {
    std::string mtl;

    std::cout << Editor::fbxToObj (slurp (rest[0]), mtl) << "# mtl\n" << mtl;

    return 0;
}

int fbxSceneDump (const std::vector<std::string>& rest) {
    Editor::Assimp::Scene scene = Editor::Assimp::importFbxScene (slurp (rest[0]));

    if (rest.size () < 2 || rest[1] != "raw") {
	Editor::Assimp::postProcess (scene);
    } else {
	Editor::Assimp::preprocessScene (scene);
    }

    std::cout << Editor::Assimp::dumpScene (scene, rest.size () > 2);

    return 0;
}

// skelmdl <fbx> <out> <material folder> [noskin] [fixed]
int skeletalModel (const std::vector<std::string>& rest) {
    Editor::SkeletalOptions options = Editor::skeletalOptionsFromJson (
	Editor::readText (std::filesystem::path (rest[0]).replace_extension (".json"))
    );

    Editor::loadAdditionalAnimations (options, rest[0]);

    // what the real compiler writes unless asked for the fixed behaviour (the comparison probes)
    options.fixBugs = std::find (rest.begin () + 3, rest.end (), std::string ("fixed")) != rest.end ();

    const auto model = Editor::compileSkeletalFbx (
	slurp (rest[0]), options, rest.size () < 4 || rest[3] != "noskin",
	[&rest] (const std::string& material) { return Editor::defaultMaterialPath (rest[2], material); }
    );

    spit (rest[1], model.mdl);

    return 0;
}

struct Entry {
    size_t minimum;
    bool exact;
    Command run;
};

const std::map<std::string, Entry>& commands () {
    static const std::map<std::string, Entry> table = {
	{ "tex", { 0, false, texture } },
	{ "mdl", { 0, false, puppet } },
	{ "weights", { 0, false, weights } },
	{ "pkg", { 0, false, pack } },
	{ "pkg-list", { 0, false, list } },
	{ "unused", { 1, true, unusedFiles } },
	{ "new", { 0, false, created } },
	{ "obj", { 0, false, compileObj } },
	{ "fbx2obj", { 1, true, fbxToObjText } },
	{ "fbxscene", { 1, false, fbxSceneDump } },
	{ "skelmdl", { 3, false, skeletalModel } },
	{ "new3d", { 0, false, created3D } },
	{ "add-model3d", { 0, false, addModel3D } },
	{ "add-image", { 0, false, addImage } },
	{ "add-preset", { 0, false, addPreset } },
	{ "presets", { 0, false, addPreset } },
	{ "effects", { 0, false, effects } },
	{ "material", { 0, false, material } },
	{ "add-effect", { 0, false, addEffect } },
	{ "add-puppet", { 0, false, addPuppet } },
	{ "json", { 0, false, format } },
    };

    return table;
}
}

int main (int argc, char** argv) {
    const std::vector<std::string> args (argv + 1, argv + argc);

    if (args.empty ()) {
	std::cerr << "lwe-editor-tool tex|mdl|pkg|pkg-list|json ...\n";
	return 2;
    }

    const std::vector<std::string> rest (args.begin () + 1, args.end ());

    try {
	if (const auto found = commands ().find (args[0]); found != commands ().end ()) {
	    const Entry& entry = found->second;

	    if (entry.exact ? rest.size () == entry.minimum : rest.size () >= entry.minimum) {
		return entry.run (rest);
	    }
	}

	if (const auto edit = sceneEdits ().find (args[0]); edit != sceneEdits ().end ()) {
	    return sceneEdit (edit->second, rest);
	}
    } catch (const std::exception& error) {
	std::cerr << error.what () << "\n";
	return 1;
    }

    std::cerr << "unknown command " << args[0] << "\n";

    return 2;
}
