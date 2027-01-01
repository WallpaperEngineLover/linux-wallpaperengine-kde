// Command line front of the editor library (src/WallpaperEngine/Editor): the files the original editor and its
// compilers write, made without them. Not part of the packages, `cmake --build <dir> --target lwe-editor-tool`.
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>

#include "WallpaperEngine/Data/Assets/Package.h"
#include "WallpaperEngine/Data/Parsers/PackageParser.h"
#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Editor/AiSeparation.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/AssimpScene.h"
#include "WallpaperEngine/Editor/CharacterSheet.h"
#include "WallpaperEngine/Editor/CustomEffect.h"
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/ExrFile.h"
#include "WallpaperEngine/Editor/FbxReader.h"
#include "WallpaperEngine/Editor/FileIo.h"
#include "WallpaperEngine/Editor/FogGround.h"
#include "WallpaperEngine/Editor/FreeImagePng.h"
#include "WallpaperEngine/Editor/GroundMesh.h"
#include "WallpaperEngine/Editor/MaterialSchema.h"
#include "WallpaperEngine/Editor/ModelCompiler.h"
#include "WallpaperEngine/Editor/ModelFeatures.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PackageWriter.h"
#include "WallpaperEngine/Editor/PanelSchema.h"
#include "WallpaperEngine/Editor/PictureMaps.h"
#include "WallpaperEngine/Editor/ProjectBuilder.h"
#include "WallpaperEngine/Editor/PsdPuppet.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/PuppetFile.h"
#include "WallpaperEngine/Editor/PuppetMesh.h"
#include "WallpaperEngine/Editor/PuppetMotion.h"
#include "WallpaperEngine/Editor/QuickEffects.h"
#include "WallpaperEngine/Editor/SheetDepth.h"
#include "WallpaperEngine/Editor/SheetPuppet.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"
#include "WallpaperEngine/Editor/StyledJsonWriter.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"
#include "WallpaperEngine/Editor/TexturePreview.h"
#include "WallpaperEngine/Editor/UnusedAssets.h"
#include "WallpaperEngine/Render/ImageDecoder.h"

#include <stb_image_write.h>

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

    library = Editor::objMaterialLibrary (text, file);

    return text;
}

// decoded like the original's FreeImage (IJG libjpeg for JPEG, EXIF orientation applied)
Editor::TextureImage load (const fs::path& path) {
    const std::string bytes = slurp (path);
    int width = 0, height = 0;
    stbi_uc* pixels = Render::decodeImageRGBA (bytes.data (), bytes.size (), width, height);

    if (pixels == nullptr) {
	throw std::runtime_error ("cannot decode " + path.string ());
    }

    Editor::TextureImage out { width, height,
			       std::vector<uint8_t> (pixels, pixels + static_cast<size_t> (width) * height * 4) };

    stbi_image_free (pixels);

    return out;
}

std::vector<Editor::TextureImage> gifFrames (const std::string& bytes) {
    std::vector<Editor::TextureImage> frames;

    if (!bytes.starts_with ("GIF8")) {
	return frames;
    }

    int width = 0, height = 0, count = 0, channels = 0;
    int* delays = nullptr;
    stbi_uc* pixels = stbi_load_gif_from_memory (
	reinterpret_cast<const stbi_uc*> (bytes.data ()), static_cast<int> (bytes.size ()), &delays, &width, &height,
	&count, &channels, 4
    );
    const size_t size = static_cast<size_t> (width) * height * 4;

    for (int i = 0; pixels != nullptr && i < count; i++) {
	frames.push_back ({ width, height, { pixels + i * size, pixels + (i + 1) * size } });
    }

    stbi_image_free (pixels);
    stbi_image_free (delays);

    return frames;
}

Editor::TextureImage loadTexture (const fs::path& path) {
    const std::string bytes = slurp (path);
    const std::vector<uint8_t> tex (bytes.begin (), bytes.end ());

    if (auto merged = Editor::mergedFrames (tex)) {
	return std::move (*merged);
    }

    auto picture = Editor::previewTexture (tex);

    if (!picture || picture->rgba.empty ()) {
	throw std::runtime_error ("puppet compiler: The compiled puppet texture could not be read.");
    }

    return { picture->width, picture->height, std::move (picture->rgba) };
}

void save (const fs::path& path, const Editor::TextureImage& image) {
    if (stbi_write_png (path.c_str (), image.width, image.height, 4, image.rgba.data (), image.width * 4) == 0) {
	throw std::runtime_error ("cannot write " + path.string ());
    }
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

    const std::string file = slurp (args[0]);
    const auto config = Editor::withSource (Editor::textureOptionsFromJson (settings), { file.begin (), file.end () });

    if (const auto frames = gifFrames (file); frames.size () > 1) {
	std::vector<float> seconds = Editor::gifDelays (config.sourceBytes);

	seconds.resize (frames.size (), 0.0f);
	spit (args[1], Editor::compileSpriteSheet (frames, seconds, config));

	return 0;
    }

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

fs::path projectRoot (const std::string& sourcePath) {
    fs::path root = fs::absolute (sourcePath).parent_path ();

    while (root.has_relative_path () && root.filename () != "models") {
	root = root.parent_path ();
    }

    return root.parent_path ();
}

Editor::PuppetMasks maskPictures (const json& source, const std::string& sourcePath) {
    Editor::PuppetMasks masks;

    if (!source.is_object () || !source.contains ("puppet") || !source["puppet"].is_object ()
	|| !source["puppet"].contains ("clippingmasks") || !source["puppet"]["clippingmasks"].is_array ()) {
	return masks;
    }

    const fs::path root = projectRoot (sourcePath);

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

// the places of the texture channels' pieces are on the whole picture, the compiled ones on the cropped sheet
void moveChannels (json& source, float x, float y) {
    if (!source.contains ("texturechannels") || !source["texturechannels"].is_object ()
	|| !source["texturechannels"].contains ("channels") || !source["texturechannels"]["channels"].is_array ()) {
	return;
    }

    for (auto& channel : source["texturechannels"]["channels"]) {
	if (!channel.is_object () || !channel.contains ("elements") || !channel["elements"].is_array ()) {
	    continue;
	}

	for (auto& element : channel["elements"]) {
	    for (const auto& [key, move] :
		 { std::pair { "posx0", x }, { "posx1", x }, { "posy0", y }, { "posy1", y } }) {
		if (element.is_object () && element.contains (key) && element[key].is_number ()) {
		    element[key] = element[key].get<float> () - move;
		}
	    }
	}
    }
}

struct PuppetSheet {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> alpha;
};

// the sheet of a puppet as the original's compiler sees it: cropped as its .tex-json says and with the
// pictures of the puppet's texture channels, unless their material leaves the alpha alone
PuppetSheet puppetSheet (json& source, const fs::path& root, const fs::path& path) {
    const bool compiled = path.extension () == ".tex";
    Editor::TextureImage sheet = compiled ? loadTexture (path) : load (path);
    const json puppet = source.value ("puppet", json::object ());
    std::vector<Editor::TextureImage> pictures;

    const auto parsed = [] (const fs::path& file) {
	json value = fs::exists (file) ? json::parse (slurp (file), nullptr, false, true) : json::object ();

	return value.is_object () ? value : json::object ();
    };
    auto options = Editor::textureOptionsFromJson (parsed (fs::path (path).replace_extension (".tex-json")));
    const auto crop = std::exchange (options.crop, std::nullopt);

    if (crop && compiled && source.contains ("texturechannels")) {
	throw std::runtime_error ("a cropped sheet with texture channels needs its picture, not the .tex");
    }

    if (crop && !compiled) {
	const int height = sheet.height;

	sheet = Editor::croppedPicture (sheet, *crop);
	moveChannels (
	    source, static_cast<float> (std::max (0, crop->x0 - crop->padding)),
	    static_cast<float> (height - std::min (height, crop->y1 + crop->padding))
	);
    }

    if (!compiled && fs::exists (fs::path (path).replace_extension (".tex-json"))) {
	sheet = Editor::compiledPicture (sheet, options);
    }

    const json channels = source.value ("texturechannels", json::object ());

    if (channels.is_object () && channels.contains ("channels") && channels["channels"].is_array ()) {
	const json material = hasString (channels, "material")
	    ? parsed (root / channels["material"].get<std::string> ())
	    : json::object ();
	const json passes = material.value ("passes", json::array ());
	const bool writesAlpha = !passes.is_array () || passes.empty () || !hasString (passes[0], "alphawriting")
	    || passes[0]["alphawriting"] != "disabled";

	for (const auto& channel : channels["channels"]) {
	    if (writesAlpha && hasString (channel, "texture")
		&& fs::exists (root / channel["texture"].get<std::string> ())) {
		pictures.push_back (load (root / channel["texture"].get<std::string> ()));
	    }
	}
    }

    const json editor = source.value ("editor", json::object ());
    const bool fixed = puppet.contains ("appearancegroups") && puppet.contains ("vertices")
	&& !puppet["vertices"].empty () && puppet.contains ("faces") && !puppet["faces"].empty ();

    if (fixed && (editor.value ("width", 0) != sheet.width || editor.value ("height", 0) != sheet.height)) {
	std::cerr << "Warning: The puppet source sheet size does not match its saved geometry. Geometry still "
		     "references the previous sheet size; restore the source sheet or repair its appearance and "
		     "geometry setup before saving.\n";
    }

    return { sheet.width, sheet.height, Editor::sheetAlpha (sheet, pictures, crop) };
}

int puppet (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool mdl <puppet.json> <out.mdl> [picture]   (the picture or its .tex is "
		     "needed for an "
		     "automatic mesh)\n";
	return 2;
    }

    json source = json::parse (slurp (args[0]));
    const Editor::PuppetMasks masks = maskPictures (source, args[0]);

    if (args.size () > 2) {
	const PuppetSheet sheet = puppetSheet (source, projectRoot (args[0]), args[2]);

	const Editor::PuppetPicture picture { sheet.width, sheet.height, sheet.alpha.data () };

	spit (args[1], Editor::compilePuppet (source, &picture, &masks));

	return 0;
    }

    spit (args[1], Editor::compilePuppet (source, nullptr, &masks));

    return 0;
}

json editedTopology (json source, const Editor::PuppetPicture& picture, const std::vector<std::string>& steps) {
    Editor::PuppetMesh::Mesh mesh = Editor::PuppetMesh::lock (source, picture);

    for (size_t i = 1; i < steps.size (); i++) {
	if (steps[i] == "inner") {
	    Editor::PuppetMesh::removeInnerPoints (mesh, {});
	} else if (steps[i] == "reduce") {
	    Editor::PuppetMesh::reducePoints (mesh, {});
	} else if (steps[i] == "open") {
	    const auto edges = Editor::PuppetMesh::edges (mesh);

	    Editor::PuppetMesh::openEdges (mesh, { edges.begin (), edges.begin () + std::ssize (edges) / 3 });
	} else {
	    throw std::runtime_error ("unknown step " + steps[i]);
	}
    }

    if (mesh.empty ()) {
	throw std::runtime_error ("nothing is left of the mesh");
    }

    source = Editor::PuppetMesh::applied (std::move (source), mesh, picture);

    if (steps[0] != "-") {
	Editor::PuppetMotion::Motion motion = Editor::PuppetMotion::read (json::parse (slurp (steps[0])));

	Editor::PuppetMotion::keepPointsOf (motion, mesh);
	Editor::PuppetMotion::addTo (source, motion);
    }

    return source;
}

// weights <puppet.json> <picture> <out.json> [smooth|normalize|lock|unlock]: the puppet source with `puppet.weights`
// filled the way the editor does when a skeleton is confirmed (automatic mesh of the picture, bones of the source);
// `smooth` and `normalize` are the editor's Smooth all Weights and Normalize all Weights on the weights the source
// already has, `lock` is Lock Geometry for Vertex Editing (the source needs its `puppet.weights`, the output is the
// fixed mesh), `unlock` drops that mesh again, `topology` locks it as Edit Topology does, takes the named steps on it
// (inner, reduce, open) and adds the blend shapes, expressions and clips of a motion node ("-" for none)
int weights (const std::vector<std::string>& args) {
    if (args.size () < 3) {
	std::cerr << "usage: lwe-editor-tool weights <puppet.json> <picture> <out.json> "
		     "[smooth|normalize|lock|unlock|topology "
		     "<motion.json> [step...]]\n";
	return 2;
    }

    const Editor::TextureImage image = load (args[1]);
    const std::vector<uint8_t> alpha = Editor::sheetAlpha (image);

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
    } else if (mode == "topology" && args.size () > 4) {
	source = editedTopology (std::move (source), picture, { args.begin () + 4, args.end () });
    } else if (mode.empty ()) {
	source["puppet"]["weights"] = Editor::automaticPuppetWeights (source, picture);
    } else {
	throw std::runtime_error ("unknown mode " + mode + (mode == "topology" ? " without a motion file" : ""));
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

	// a full disk must not cost the scene that is there
	if (!Data::Utils::writeFileAtomic (
		root / path, std::string_view (reinterpret_cast<const char*> (data.data ()), data.size ())
	    )) {
	    throw std::runtime_error ("cannot write " + (root / path).string ());
	}

	return true;
    });
}

void refuseProject (const fs::path& root) {
    if (fs::exists (root / "scene.json") || fs::exists (root / "project.json")) {
	throw std::runtime_error (root.string () + " has a project already");
    }
}

int created (const std::vector<std::string>& args) {
    if (args.size () < 4) {
	std::cerr << "usage: lwe-editor-tool new <folder> <title> <width> <height>\n";
	return 2;
    }

    refuseProject (args[0]);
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
    const bool vertexColors
	= Editor::skeletalOptionsFromJson (Editor::readText (fs::path (args[0]).replace_extension (".json")))
	      .vertexColors;
    const auto bytes = Editor::compileStaticModel26 (
	model, [&folder] (const std::string& material) { return Editor::defaultMaterialPath (folder, material); },
	vertexColors
    );

    spit (args[1], bytes);

    return 0;
}

int created3D (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr << "usage: lwe-editor-tool new3d <folder> <title>\n";
	return 2;
    }

    refuseProject (args[0]);
    saveProject (args[0], Editor::ProjectBuilder::create3D (args[1]));

    return 0;
}

int addModel3D (const std::vector<std::string>& args) {
    if (args.size () < 2) {
	std::cerr
	    << "usage: lwe-editor-tool add-model3d <project folder> <model.obj|.fbx|.osmodel> [name] [--texture <png>] "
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

    std::optional<Editor::ModelFeatures> features;

    if (const fs::path sidecar = fs::path (file).replace_extension (".features.json"); fs::exists (sidecar)) {
	features = Editor::ModelFeatures::parse (slurp (sidecar));
    }

    if (file.extension () == ".osmodel") {
	const std::string osmodel = slurp (file);
	const std::string uri = json::parse (osmodel).at ("buffers").at (0).at ("uri").get<std::string> ();
	const std::string buffer = slurp (file.parent_path () / uri);
	const auto compiled
	    = Editor::compileOpenSpaceModel (osmodel, { buffer.begin (), buffer.end () }, [] (const std::string& m) {
		  return m;
	      });
	std::map<std::string, Editor::ProjectBuilder::ModelTexture> pictures;

	for (const auto& [label, picture] : compiled.textureOfMaterial) {
	    const auto path = file.parent_path () / picture;

	    if (fs::exists (path) && !pictures.count (picture)) {
		const std::string data = slurp (path);

		pictures[picture] = { std::vector<uint8_t> (data.begin (), data.end ()), load (path.string ()) };
	    }
	}

	auto project = Editor::ProjectBuilder::open (slurp (root / "scene.json"), slurp (root / "project.json"));
	const int id = project.addOpenSpaceModel3D (
	    name, osmodel, { buffer.begin (), buffer.end () }, pictures, options, {}, features ? &*features : nullptr
	);

	saveProject (root, project);
	std::cout << "layer " << id << "\n";

	return 0;
    }

    std::string library, original;
    const std::string text = loadModelSource (file, library, &original);
    std::map<std::string, Editor::ProjectBuilder::ModelTexture> textures;

    for (const auto& [material, info] : Editor::parseObj (text, library).materials) {
	const auto path = Editor::modelFile (file.parent_path (), info.texture);

	if (!path.empty () && !textures.count (info.texture)) {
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
    const int id
	= project.addModel3D (name, text, library, textures, options, picks, original, features ? &*features : nullptr);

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
    const std::string file = slurp (args[1]);
    const Editor::TextureOptions options = Editor::withSource (
	fs::exists (optionsPath) ? Editor::textureOptionsFromJson (json::parse (slurp (optionsPath)))
				 : Editor::importedImageOptions (),
	{ file.begin (), file.end () }
    );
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

// add-effect <folder> <object id> <effect name> <assets folder> [own name]: copies the effect's files into the project
// and adds it to the object, under a name of its own when there is one
int addEffect (const std::vector<std::string>& args) {
    if (args.size () < 4) {
	std::cerr << "usage: lwe-editor-tool add-effect <project folder> <object id> <effect name> <wallpaper engine "
		     "assets folder> [own name]\n";
	return 2;
    }

    const fs::path root = args[0];
    auto project = Editor::ProjectBuilder::open (slurp (root / "scene.json"), slurp (root / "project.json"));
    auto effect = Editor::EffectPackager::makeEffect (args[3], args[2]);

    if (args.size () > 4) {
	auto own = Editor::CustomEffect::duplicate (effect.files, effect.entry["file"].get<std::string> (), args[4]);

	effect.files = std::move (own.files);
	effect.entry["file"] = own.file;
	effect.entry["name"] = args[4];
    }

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

// osmdl <osmodel> <out> <material folder> [options json]: a WE 2.9 OpenSpace model with its buffer (the uri next to
// it)
int openSpaceModel (const std::vector<std::string>& rest) {
    const std::string json = Editor::readText (rest[0]);
    const auto document = nlohmann::json::parse (json);
    const std::string uri = document.at ("buffers").at (0).at ("uri").get<std::string> ();
    const std::string buffer = slurp ((std::filesystem::path (rest[0]).parent_path () / uri).string ());
    const auto model = Editor::compileOpenSpaceModel (
	json, std::vector<uint8_t> (buffer.begin (), buffer.end ()),
	[&rest] (const std::string& material) { return Editor::defaultMaterialPath (rest[2], material); },
	rest.size () > 3 ? Editor::readText (rest[3]) : std::string ()
    );

    spit (rest[1], model.mdl);

    return 0;
}

// psd <file.psd> <out dir>: the sheet and the puppet source the import makes, for the real compiler and for a look
int psdPuppet (const std::vector<std::string>& rest) {
    const std::string bytes = slurp (rest[0]);
    const auto document = Editor::PsdDocument::read ({ bytes.begin (), bytes.end () });
    const auto rig = Editor::PsdPuppet::read (document);
    const auto puppet = Editor::PsdPuppet::build (rig);
    const std::filesystem::path out = rest[1];
    std::vector<std::pair<float, float>> joints;
    std::vector<std::array<float, 2>> shifts;
    std::vector<int> parents;
    std::vector<std::string> names;

    for (const auto& bone : puppet.bones) {
	joints.emplace_back (bone.x, bone.y);
	parents.push_back (bone.parent);
	names.push_back (bone.name);
	shifts.push_back (bone.shift);
	std::cout << bone.name << " parent " << bone.parent << " sheet " << bone.x << " " << bone.y << " assembled "
		  << bone.x + bone.shift[0] << " " << bone.y + bone.shift[1] << " priority " << bone.priority << "\n";
    }

    for (const auto& warning : rig.warnings) {
	std::cout << "warning: " << warning << "\n";
    }

    json source = Editor::ObjectTemplates::skeletonPuppet (joints, parents, 2, 0.0, 0, {}, {}, names);

    if (!puppet.groups.empty ()) {
	source["puppet"]["appearancegroups"] = puppet.groups;
    }

    source["puppet"]["weights"] = Editor::PsdPuppet::weights (source, puppet);
    source["puppet"]["referencepose"] = Editor::PsdPuppet::referencePose (shifts, parents, {});
    source["puppet"]["material"] = "sheet";
    source["materialbasedirectory"] = "materials/";

    for (size_t i = 0; i < puppet.bones.size (); i++) {
	source["puppet"]["bones"][i]["priority"] = puppet.bones[i].priority;
    }

    std::vector<uint8_t> alpha;

    for (size_t i = 3; i < puppet.sheet.rgba.size (); i += 4) {
	alpha.push_back (puppet.sheet.rgba[i]);
    }

    const Editor::PuppetPicture picture { puppet.sheet.width, puppet.sheet.height, alpha.data () };
    const std::string text = Editor::writeStyled (source);

    std::filesystem::create_directories (out / "materials");
    std::filesystem::create_directories (out / "models");
    save (out / "materials/sheet.png", puppet.sheet);
    spit ((out / "models/puppet.json").string (), text);
    spit ((out / "puppet.mdl").string (), Editor::compilePuppet (source, &picture));

    return 0;
}

// maps <assets> <picture> <out dir>: what the Quick Effects read out of the picture, for a look and for
// tools/wecompare/probes/picture_maps.py
int pictureMaps (const std::vector<std::string>& rest) {
    const auto picture = load (rest[1]);
    const std::filesystem::path out = rest[2];
    const float outline = rest.size () > 3 ? std::stof (rest[3]) : 2.0f;
    const auto sky = Editor::PictureMaps::sky (rest[0], picture, { 2 }, 0.05f);

    std::filesystem::create_directories (out);
    save (out / "depth.png", Editor::PictureMaps::depthMap (rest[0], picture, { .outline = outline }));

    for (const auto& [name, image] :
	 { std::pair { "water.png",
		       Editor::PictureMaps::classMask (rest[0], picture, { 21, 26, 60, 109, 128 }, 0.05f, 0.5f) },
	   std::pair { "feathered.png", Editor::PictureMaps::classMask (rest[0], picture, { 2 }, 0.05f, 0.5f) },
	   std::pair { "skymask.png", sky.mask }, std::pair { "skytexture.png", sky.texture } }) {
	if (image.width > 0) {
	    save (out / name, image);
	}
    }

    std::cout << sky.bounds[0] << " " << sky.bounds[1] << " " << sky.bounds[2] << " " << sky.bounds[3] << "\n";

    return 0;
}

// fgsep <assets> <request.json> <foreground.png> <background.png> [<fill.png>]: Foreground Separation like WE 2.9's
// helper, from the same request (src, mask: the painted marks as WE's editor writes them, points, boundingBox*, the
// settings; for a puppet sheet transparentBackground, underlapMask, underlapAmount, backgroundLimb); fill.png is the
// depth fill mask (white, the rebuilt share as alpha)
int foregroundSeparation (const std::vector<std::string>& rest) {
    const json request = json::parse (slurp (rest[1]));
    const auto picture = load (request.at ("src").get<std::string> ());
    std::vector<uint8_t> marks;

    if (const std::string paint = request.value ("mask", ""); !paint.empty ()) {
	const auto painted = load (paint);

	if (painted.width != picture.width || painted.height != picture.height) {
	    throw std::runtime_error ("the mask does not fit the picture");
	}

	marks.resize (static_cast<size_t> (picture.width) * picture.height);

	for (size_t i = 0; i < marks.size (); i++) {
	    const uint8_t* pixel = &painted.rgba[i * 4];

	    if (pixel[3] > 127) {
		marks[i] = static_cast<uint8_t> (
		    pixel[0] > 127 || pixel[1] > 127 || pixel[2] > 127 ? Editor::SeparationMark::Foreground
								       : Editor::SeparationMark::Background
		);
	    }
	}
    }

    std::vector<Editor::SeparationPoint> points;

    for (const auto& point : request.value ("points", json::array ())) {
	points.push_back ({ point.value ("x", 0.0f), point.value ("y", 0.0f), point.value ("foreground", true) });
    }

    std::optional<Editor::SeparationBox> box;

    if (request.value ("hasBoundingBox", false)) {
	box = Editor::SeparationBox { request.value ("boundingBoxX0", 0.0f), request.value ("boundingBoxY0", 0.0f),
				      request.value ("boundingBoxX1", 0.0f), request.value ("boundingBoxY1", 0.0f) };
    }

    Editor::AiSeparationSettings settings;

    settings.maskBias = request.value ("maskBias", 0);
    settings.smoothing = request.value ("maskSmoothing", 0);
    settings.fillGaps = request.value ("fillGaps", 0);
    settings.maskInfluence = request.value ("maskInfluence", 50);
    settings.detail = request.value ("detail", 0) / 10;
    settings.detailSensitivity = request.value ("detailSensitivity", 50);
    settings.automaticPrompts = request.value ("automaticPaintPrompts", true);
    settings.segment = request.value ("calcSegmentation", true);
    settings.sheet = request.value ("transparentBackground", false);

    Editor::AiSeparation separation (rest[0], picture);
    const auto mask = separation.separate (marks, points, box, settings);

    if (settings.sheet) {
	std::vector<uint8_t> underlap;

	if (const std::string path = request.value ("underlapMask", ""); !path.empty ()) {
	    const auto painted = load (path);

	    if (painted.width != picture.width || painted.height != picture.height) {
		throw std::runtime_error ("the underlap mask does not fit the picture");
	    }

	    underlap.resize (static_cast<size_t> (picture.width) * picture.height);

	    for (size_t i = 0; i < underlap.size (); i++) {
		underlap[i] = painted.rgba[i * 4 + 3];
	    }
	}

	Editor::SheetSettings sheet;

	sheet.underlapAmount = request.value ("underlapAmount", 50);
	sheet.backgroundLimb = request.value ("backgroundLimb", false);
	sheet.inpaint = request.value ("inpaintBackground", false);

	const auto layers = separation.sheetLayers (mask, underlap, sheet);

	save (rest[2], layers.foreground);
	save (rest[3], layers.background);

	if (rest.size () > 4) {
	    Editor::TextureImage fill = picture;

	    for (size_t i = 0; i < layers.fill.size (); i++) {
		fill.rgba[i * 4] = fill.rgba[i * 4 + 1] = fill.rgba[i * 4 + 2] = 255;
		fill.rgba[i * 4 + 3] = layers.fill[i];
	    }

	    save (rest[4], fill);
	}

	return 0;
    }
    Editor::TextureImage foreground = separation.image ();

    for (size_t i = 0; i < mask.alpha.size (); i++) {
	foreground.rgba[i * 4 + 3] = std::min (foreground.rgba[i * 4 + 3], mask.alpha[i]);
    }

    save (rest[2], foreground);
    save (rest[3], request.value ("inpaintBackground", false) ? separation.background (mask) : separation.image ());

    return 0;
}

// quickeffects <assets> [<picture> <out dir> <effect,...> [--depth <picture>] [--water <picture>]]: the catalogue, or a
// scene project with the effects on the picture
int quickEffects (const std::vector<std::string>& rest) {
    if (rest.size () < 4) {
	for (const auto& effect : Editor::QuickEffects::catalogue (rest[0])) {
	    std::cout << effect.id
		      << (effect.needsDepth      ? "  (needs --depth)"
			      : effect.usesDepth ? "  (takes --depth)"
						 : "")
		      << (effect.needsWater ? "  (needs --water)" : "")
		      << (effect.needsSky ? "  (needs ONNX Runtime)" : "") << "\n";
	}

	return 0;
    }

    Editor::QuickEffects::Maps maps;
    std::vector<std::string> effects;
    std::stringstream list (rest[3]);

    for (std::string effect; std::getline (list, effect, ',');) {
	effects.push_back (effect);
    }

    for (size_t i = 4; i < rest.size (); i += 2) {
	if ((rest[i] != "--water" && rest[i] != "--depth") || i + 1 == rest.size ()) {
	    throw std::runtime_error ("not --depth <picture> or --water <picture>: " + rest[i]);
	}

	(rest[i] == "--water" ? maps.water : maps.depth) = load (rest[i + 1]);
    }

    const auto picture = load (rest[1]);

    if (Editor::PictureMaps::available (rest[0])) {
	maps = Editor::QuickEffects::makeMaps (rest[0], picture, effects, std::move (maps));
    }

    const std::string file = slurp (rest[1]);
    const auto made = Editor::QuickEffects::build (
	rest[0], std::filesystem::path (rest[1]).stem ().string (), picture, effects, maps,
	{ file.begin (), file.end () }
    );
    const std::filesystem::path out = rest[2];
    const auto write = [&out] (const std::string& path, const auto& bytes) {
	std::filesystem::create_directories ((out / path).parent_path ());
	spit (out / path, bytes);
    };

    for (const auto& [path, bytes] : made.files) {
	write (path, bytes);
    }

    for (const auto& [path, text] : { std::pair { "scene.json", Editor::writeStyled (made.scene) },
				      std::pair { "project.json", Editor::writeStyled (made.project) } }) {
	write (path, text);
    }

    return 0;
}

Editor::SheetRect rectOf (const json& r) {
    return { r[0].get<int> (), r[1].get<int> (), r[2].get<int> (), r[3].get<int> () };
}

std::array<float, 2> pivotOf (const json& pivot) { return { pivot[0].get<float> (), pivot[1].get<float> () }; }

json segmentsOf (const auto& joint) {
    json segments = json::array ();

    for (const auto& g : joint.segments) {
	segments.push_back ({ g.dx, g.dy, g.start, g.low, g.mid, g.midWeight, g.high, g.end, g.width, g.spread });
    }

    return segments;
}

std::vector<Editor::SheetSource> sheetSourcesOf (const json& request) {
    std::vector<Editor::SheetSource> sources;

    for (const auto& item : request.at ("images")) {
	Editor::SheetSource source;

	source.id = item.at ("id").get<std::string> ();
	source.image = load (item.at ("image").get<std::string> ());
	source.anchor = item.value ("anchor", true);

	if (item.contains ("pivot")) {
	    source.pivot = pivotOf (item["pivot"]);
	}

	if (item.contains ("offset")) {
	    source.offsetX = item["offset"][0].get<int> ();
	    source.offsetY = item["offset"][1].get<int> ();
	}

	if (item.contains ("reservation")) {
	    source.reservation = rectOf (item["reservation"]);
	}

	sources.push_back (std::move (source));
    }

    return sources;
}

// sheetpack <request.json> <out.png>: the 2.9 character sheet packer over {"images": [{"id", "image", "pivot": [u, v],
// "anchor", "offset": [x, y], "reservation": [x, y, w, h]}], "locked": {"width", "height", "placements": [...]}};
// prints the placements as JSON
int sheetPack (const std::vector<std::string>& rest) {
    const json request = json::parse (slurp (rest[0]));
    std::vector<Editor::SheetSource> sources = sheetSourcesOf (request);

    std::optional<Editor::LockedSheet> locked;

    if (request.contains ("locked")) {
	locked = Editor::LockedSheet { request["locked"].at ("width").get<int> (),
				       request["locked"].at ("height").get<int> (),
				       {} };

	for (const auto& p : request["locked"].at ("placements")) {
	    locked->placements.push_back (
		{ p.at ("id").get<std::string> (), rectOf (p.at ("source")), rectOf (p.at ("dest")), {}, {} }
	    );
	}
    }

    std::string error;
    const auto sheet = Editor::packSheet (std::move (sources), &error, locked ? &*locked : nullptr);

    if (!sheet) {
	std::cerr << error << std::endl;

	return 1;
    }

    save (rest[1], sheet->image);

    json placements = json::array ();

    for (const auto& p : sheet->placements) {
	json item = { { "id", p.id },
		      { "source", { p.source.x, p.source.y, p.source.width, p.source.height } },
		      { "dest", { p.destination.x, p.destination.y, p.destination.width, p.destination.height } } };

	if (p.pivot) {
	    item["pivot"] = *p.pivot;
	}

	if (p.anchor) {
	    item["anchor"] = *p.anchor;
	}

	placements.push_back (std::move (item));
    }

    std::cout << json { { "border", sheet->border }, { "placements", placements } }.dump () << std::endl;

    return 0;
}

// depthfield <assets> <picture> <out.exr>: the character sheet's source depth (0 far .. 1 near) as WE 2.9 writes it
int depthFieldOf (const std::vector<std::string>& rest) {
    spit (rest[2], Editor::ExrFile::encode (Editor::PictureMaps::depthField (rest[0], load (rest[1]))));

    return 0;
}

// puppet-resize <puppet.json> <width> <height>: the source for a picture of that size
int puppetResize (const std::vector<std::string>& rest) {
    const auto file
	= Editor::PuppetFile::resized (json::parse (slurp (rest[0])), std::stoi (rest[1]), std::stoi (rest[2]));

    if (!file) {
	std::cerr << "the picture is too small for the puppet's appearances" << std::endl;

	return 1;
    }

    std::cout << Editor::writeStyled (*file) << std::endl;

    return 0;
}

// groundmesh <depth picture> <first depth> <most triangles> <0 curtain | 1 sheet> <out.txt>: the triangles the quick
// effects lay over a depth map. More pictures follow as further groups of five. With 0 triangles: the script lists
// rain and snow get. With "fog" in place of the first depth and "<width>x<height>" of the scene in place of the
// triangles: those of the fog, field of view 50. "relief" and the wallpaper's picture in their place: the fog's relief
// picture as a PNG file
int groundMesh (const std::vector<std::string>& rest) {
    for (size_t i = 0; i + 5 <= rest.size (); i += 5) {
	namespace GroundMesh = Editor::GroundMesh;

	if (rest[i + 1] == "fog") {
	    const std::string& size = rest[i + 2];
	    const std::string text = Editor::FogGround::asScript (
		Editor::FogGround::mesh (
		    load (rest[i]), std::stoi (size), std::stoi (size.substr (size.find ('x') + 1)), 50.0
		)
	    );

	    spit (rest[i + 4], text);
	    continue;
	}

	if (rest[i + 1] == "relief") {
	    const auto picture = load (rest[i + 2]);
	    const auto ground = Editor::FogGround::mesh (load (rest[i]), picture.width, picture.height, 50.0);

	    if (!ground.triangles.empty ()) {
		spit (
		    rest[i + 4], Editor::freeImagePng (Editor::FogGround::relief (picture, ground), { .fast = true })
		);
	    }
	    continue;
	}

	if (rest[i + 2] == "0") {
	    const std::string text = GroundMesh::asScript (GroundMesh::forWeather (load (rest[i])));

	    spit (rest[i + 4], text);
	    continue;
	}

	GroundMesh::Mesh mesh;
	const bool made = GroundMesh::fromDepth (
	    load (rest[i]), std::stoi (rest[i + 1]), std::stoi (rest[i + 2]),
	    rest[i + 3] == "1" ? GroundMesh::Kind::Sheet : GroundMesh::Kind::Curtain, mesh
	);
	std::ostringstream out;

	out << "ok " << made << "\nsamples " << mesh.samples.size () << "\n";
	for (const auto& [x, y, z] : mesh.samples) {
	    out << x << ' ' << y << ' ' << z << "\n";
	}

	out << "triangles " << mesh.triangles.size () << "\n";
	for (const auto& [a, b, c] : mesh.triangles) {
	    out << a << ' ' << b << ' ' << c << "\n";
	}

	const std::string text = out.str ();

	spit (rest[i + 4], text);
    }

    return 0;
}

// sheetdepth <request.json>: the 2.9 character sheet depth over {"src", "sourcedepth" (raw float32, the source's
// size), "sheet", "out" (raw float32 of the sheet's size), "images": [{"id", "image", "fills": [...]}], "placements":
// [{"id", "source", "dest"}]}
int sheetDepthMap (const std::vector<std::string>& rest) {
    const json request = json::parse (slurp (rest[0]));
    Editor::SheetDepthInput input;
    const auto source = load (request.at ("src").get<std::string> ());
    const std::string raw = slurp (request.at ("sourcedepth").get<std::string> ());

    input.width = source.width;
    input.height = source.height;
    input.sourceDepth = Editor::ImageOps::Field (source.width, source.height);

    if (raw.size () != input.sourceDepth.at.size () * sizeof (float)) {
	throw std::runtime_error ("the source depth does not fit the picture");
    }

    std::memcpy (input.sourceDepth.at.data (), raw.data (), raw.size ());
    input.sheet = load (request.at ("sheet").get<std::string> ());

    for (const auto& item : request.at ("images")) {
	Editor::SheetDepthImage image { item.at ("id").get<std::string> (),
					load (item.at ("image").get<std::string> ()),
					{} };

	for (const auto& fill : item.value ("fills", json::array ())) {
	    image.fills.push_back (load (fill.get<std::string> ()));
	}

	input.images.push_back (std::move (image));
    }

    for (const auto& p : request.at ("placements")) {
	input.placements.push_back (
	    { p.at ("id").get<std::string> (), rectOf (p.at ("source")), rectOf (p.at ("dest")), {}, {} }
	);
    }

    std::string error;
    const auto depth = Editor::sheetDepth (input, &error);

    if (!depth) {
	std::cerr << error << std::endl;

	return 1;
    }

    const auto* first = reinterpret_cast<const uint8_t*> (depth->at.data ());

    spit (
	request.at ("out").get<std::string> (), std::vector<uint8_t> (first, first + depth->at.size () * sizeof (float))
    );

    if (request.contains ("exr")) {
	spit (request["exr"].get<std::string> (), Editor::ExrFile::encode (*depth));
    }

    return 0;
}

// weightcase <puppet.json> <picture> <out.json>: the automatic weights' mesh, bones and our weights
// (probes/weights29.py)
int weightCase (const std::vector<std::string>& rest) {
    const json source = json::parse (slurp (rest[0]));
    const auto picture = load (rest[1]);
    const std::vector<uint8_t> alpha = Editor::sheetAlpha (picture);

    const std::string text
	= Editor::automaticWeightCase (source, { picture.width, picture.height, alpha.data () }).dump ();

    spit (rest[2], text);

    return 0;
}

// sheetweights <request.json> <out.json>: a puppet sheet's weight case (probes/weights29.py --sheet): the sheetpack
// request plus "width", "height" (the source) and "limbs": [{"id", "parent", "name", "pivot", "background",
// "smooth"}]; writes the mesh, bones, hints, joint blends and our weights
int sheetWeights (const std::vector<std::string>& rest) {
    const json request = json::parse (slurp (rest[0]));
    std::vector<Editor::SheetSource> sources = sheetSourcesOf (request);

    std::vector<Editor::SheetLimb> limbs;

    for (const auto& item : request.at ("limbs")) {
	Editor::SheetLimb limb;

	limb.id = item.at ("id").get<std::string> ();
	limb.parent = item.value ("parent", "");
	limb.name = item.value ("name", limb.id);
	limb.background = item.value ("background", false);
	limb.smoothJointWeights = item.value ("smooth", true);

	if (item.contains ("pivot")) {
	    limb.pivot = pivotOf (item["pivot"]);
	}

	limbs.push_back (std::move (limb));
    }

    std::string error;
    const auto sheet = Editor::packSheet (sources, &error);
    const auto puppet = sheet
	? Editor::sheetPuppet (
	      limbs, *sheet, request.at ("width"), request.at ("height"), &error, request.value ("padding", 0)
	  )
	: std::nullopt;

    if (!puppet) {
	std::cerr << error << std::endl;

	return 1;
    }

    std::vector<std::pair<float, float>> joints;
    std::vector<int> parents;

    for (const auto& bone : puppet->bones) {
	joints.emplace_back (bone.x, bone.y);
	parents.push_back (bone.parent);
    }

    // "extra": bones added by hand, [{"x", "y", "parent", "points": [[x, y, w]...]}], carried over to the new mesh
    std::vector<Editor::AutoWeightCarry> carried;

    for (const auto& item : request.value ("extra", json::array ())) {
	const int parent = item.at ("parent");
	Editor::AutoWeightCarry carry { joints.size (), static_cast<size_t> (parent), {} };

	for (const auto& point : item.at ("points")) {
	    carry.points.push_back ({ point[0].get<float> (), point[1].get<float> (), point[2].get<float> () });
	}

	joints.emplace_back (item.at ("x").get<float> (), item.at ("y").get<float> ());
	parents.push_back (parent);
	carried.push_back (std::move (carry));
    }

    const json source = Editor::ObjectTemplates::skeletonPuppet (joints, parents, 2, 0.0, 0);
    const std::vector<uint8_t> alpha = Editor::sheetAlpha (puppet->sheet);

    json made = Editor::automaticWeightCase (source, { puppet->sheet.width, puppet->sheet.height, alpha.data () });
    const json samples = Editor::PsdPuppet::weights (source, *puppet, carried);

    made["weights"] = json::array ();

    for (const auto& sample : samples) {
	std::istringstream ids (sample["indices"].get<std::string> ()), amounts (sample["weights"].get<std::string> ());
	int b[4] = {};
	float w[4] = {};

	for (int k = 0; k < 4; k++) {
	    ids >> b[k];
	}

	for (int k = 0; k < 4; k++) {
	    amounts >> w[k];
	}

	made["weights"].push_back ({ b[0], b[1], b[2], b[3], w[0], w[1], w[2], w[3] });
    }

    made["hints"] = json::array ();

    for (const auto& hint : puppet->hints) {
	made["hints"].push_back ({ hint.bone, hint.x, hint.y });
    }

    made["carried"] = json::array ();

    for (const auto& carry : carried) {
	made["carried"].push_back ({ { "bone", carry.bone }, { "owner", carry.owner }, { "points", carry.points } });
    }

    made["joints"] = json::array ();

    for (const auto& joint : puppet->joints) {
	made["joints"].push_back (
	    { { "parent", joint.parent },
	      { "child", joint.child },
	      { "x", joint.x },
	      { "y", joint.y },
	      { "outside", joint.outside },
	      { "segments", segmentsOf (joint) } }
	);
    }

    // the joint builder's calls (probes/weights29.py --joints): every limb with a pivot and smoothing against its
    // parent limb, with the raw sheet alpha next to the output
    std::vector<uint8_t> sheetAlpha (static_cast<size_t> (sheet->image.width) * sheet->image.height);

    for (size_t i = 0; i < sheetAlpha.size (); i++) {
	sheetAlpha[i] = sheet->image.rgba[i * 4 + 3];
    }

    spit (rest[1] + ".alpha", sheetAlpha);
    made["sheet"] = { sheet->image.width, sheet->image.height };
    made["source"] = { request.at ("width"), request.at ("height") };
    made["calls"] = json::array ();

    const auto placementOf = [&sheet] (const std::string& id) -> const Editor::SheetPlacement* {
	for (const auto& p : sheet->placements) {
	    if (p.id == id) {
		return &p;
	    }
	}

	return nullptr;
    };
    const auto rect = [] (const Editor::SheetPlacement& p) {
	return json::array (
	    { p.source.x, p.source.y, p.source.width, p.source.height, p.destination.x, p.destination.y }
	);
    };
    const int width = request.at ("width"), height = request.at ("height");

    for (const auto& limb : limbs) {
	const auto* own = placementOf (limb.id);
	const auto* above = placementOf (limb.parent);

	if (!limb.pivot || !limb.smoothJointWeights || !own || !above) {
	    continue;
	}

	const std::array<float, 2> pivot { (*limb.pivot)[0] * static_cast<float> (width),
					   (*limb.pivot)[1] * static_cast<float> (height) };
	const std::array<float, 2> origin { static_cast<float> (sheet->image.width) * -0.5f,
					    static_cast<float> (sheet->image.height) * 0.5f };
	const auto joint
	    = Editor::sheetJoint (sheet->image, *own, *above, pivot, width, height, origin, 0, limb.background);

	made["calls"].push_back (
	    { { "child", rect (*own) },
	      { "parent", rect (*above) },
	      { "pivot", pivot },
	      { "origin", origin },
	      { "background", limb.background },
	      { "made", joint.has_value () },
	      { "x", joint ? joint->x : 0.0f },
	      { "y", joint ? joint->y : 0.0f },
	      { "outside", joint && joint->outside },
	      { "segments", joint ? segmentsOf (*joint) : json::array () } }
	);
    }

    const std::string text = made.dump ();

    spit (rest[1], text);

    return 0;
}

// exr2raw <in.exr> <out.f32>: reads a one channel float EXR (as WE writes the sheet depth) to raw floats
int exrToRaw (const std::vector<std::string>& rest) {
    const std::string bytes = slurp (rest[0]);
    const auto plane = Editor::ExrFile::decode ({ bytes.begin (), bytes.end () });

    if (!plane) {
	std::cerr << "not a readable EXR" << std::endl;

	return 1;
    }

    std::cout << plane->width << " " << plane->height << std::endl;
    spit (
	rest[1],
	std::vector<uint8_t> (
	    reinterpret_cast<const uint8_t*> (plane->at.data ()),
	    reinterpret_cast<const uint8_t*> (plane->at.data () + plane->at.size ())
	)
    );

    return 0;
}

// panels: what the property panels show for a key a file leaves out, by section and element, in 2D and in 3D scenes
int panelDefaults (const std::vector<std::string>&) {
    namespace Schema = Editor::PanelSchema;

    json all;

    for (const std::string section :
	 { "general", "renderer", "emitter", "initializer", "operator", "controlpoint", "children", "layer" }) {
	for (const std::string& name : Schema::namesOf (section)) {
	    all[section][name] = { { "flat", Schema::defaultsOf (section, name, true) },
				   { "deep", Schema::defaultsOf (section, name) } };
	}
    }

    std::cout << all.dump (1) << std::endl;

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
	{ "osmdl", { 3, false, openSpaceModel } },
	{ "new3d", { 0, false, created3D } },
	{ "add-model3d", { 0, false, addModel3D } },
	{ "add-image", { 0, false, addImage } },
	{ "add-preset", { 0, false, addPreset } },
	{ "presets", { 0, false, addPreset } },
	{ "effects", { 0, false, effects } },
	{ "material", { 0, false, material } },
	{ "add-effect", { 0, false, addEffect } },
	{ "quickeffects", { 1, false, quickEffects } },
	{ "maps", { 3, false, pictureMaps } },
	{ "fgsep", { 4, false, foregroundSeparation } },
	{ "psd", { 2, true, psdPuppet } },
	{ "sheetpack", { 2, true, sheetPack } },
	{ "sheetdepth", { 1, true, sheetDepthMap } },
	{ "exr2raw", { 2, true, exrToRaw } },
	{ "weightcase", { 3, true, weightCase } },
	{ "sheetweights", { 2, true, sheetWeights } },
	{ "depthfield", { 3, true, depthFieldOf } },
	{ "groundmesh", { 5, false, groundMesh } },
	{ "add-puppet", { 0, false, addPuppet } },
	{ "puppet-resize", { 3, true, puppetResize } },
	{ "json", { 0, false, format } },
	{ "panels", { 0, true, panelDefaults } },
    };

    return table;
}
}

int main (int argc, char** argv) {
    const std::vector<std::string> args (argv + 1, argv + argc);

    if (args.empty ()) {
	std::cerr << "usage: lwe-editor-tool <command> ..., the commands:";

	for (const auto& [name, entry] : commands ()) {
	    std::cerr << " " << name;
	}

	for (const auto& [name, edit] : sceneEdits ()) {
	    std::cerr << " " << name;
	}

	std::cerr << "\n";

	return 2;
    }

    const std::vector<std::string> rest (args.begin () + 1, args.end ());

    try {
	if (const auto found = commands ().find (args[0]); found != commands ().end ()) {
	    const Entry& entry = found->second;

	    if (entry.exact ? rest.size () == entry.minimum : rest.size () >= entry.minimum) {
		return entry.run (rest);
	    }

	    std::cerr << args[0] << " takes " << entry.minimum << (entry.exact ? "" : " or more") << " arguments, got "
		      << rest.size () << "\n";

	    return 2;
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
