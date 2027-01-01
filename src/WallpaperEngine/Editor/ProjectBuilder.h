#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "ModelCompiler.h"
#include "ModelFeatures.h"
#include "SceneDocument.h"
#include "TextureCompiler.h"

namespace WallpaperEngine::Editor {
// the texture settings WE's importer gives a picture (`imageshaders` of its declarations.json, first format) and an
// animated one (`animatedimageshaders`)
TextureOptions importedImageOptions ();
TextureOptions importedAnimationOptions ();

// materials/<name>.tex, the .tex-json and the picture file it is compiled from. `stored` is the .tex-json so far, its
// `editor` part is kept
std::map<std::string, std::vector<uint8_t>> textureFiles (
    const std::string& name, const TextureImage& image, const TextureOptions& options, const std::string& stored = {}
);

// "Auto scale" and "Place in view" of the import: without them the layer has no transform
struct ModelPlacement {
    bool autoScale = false;
    std::optional<std::array<float, 3>> origin;
};

// A scene project in memory: project.json, scene.json and the files the editor writes when an image is imported, in its
// form; `files ()` goes to the project folder (and, with `package ()`, into a scene.pkg)
class ProjectBuilder {
public:
    static ProjectBuilder create2D (const std::string& title, int width, int height);
    static ProjectBuilder create3D (const std::string& title);

    static ProjectBuilder open (const std::string& sceneText, const std::string& projectText);

    [[nodiscard]] const nlohmann::json& project () const { return m_project; }
    void setProjectValue (const std::string& key, nlohmann::json value);
    [[nodiscard]] bool projectChanged () const { return m_projectChanged; }
    void markProjectSaved () { m_projectChanged = false; }

    [[nodiscard]] ProjectBuilder withoutHistory () const;

    SceneDocument& scene () { return m_scene; }
    [[nodiscard]] const SceneDocument& scene () const { return m_scene; }

    // A picture layer as the importer makes it: the picture file itself (`options.sourceBytes`, else a PNG of `image`)
    // stays in materials/ next to the .tex and its .tex-json, and the material is a `genericimage4` one. `image` is
    // the whole picture, `options.crop` cuts it.
    // `cropOffset` is where a cropped picture's middle lies from the middle of the original picture (y up, the
    // importer's `cropoffset` of the model json: Align with Background moves a layer there)
    int addImage (
	const std::string& name, const TextureImage& image, const TextureOptions& options = importedImageOptions (),
	std::optional<std::pair<float, float>> origin = std::nullopt,
	std::optional<std::pair<float, float>> cropOffset = std::nullopt
    );

    // an animated picture (the frames of a GIF) as one sprite sheet texture (`compileSpriteSheet`, every frame shown
    // for its own `seconds`) and a material with the SPRITESHEET combo; one frame is the plain `addImage`
    int addAnimatedImage (
	const std::string& name, const std::vector<TextureImage>& frames, const std::vector<float>& seconds,
	const TextureOptions& options = {}, std::optional<std::pair<float, float>> origin = std::nullopt
    );

    // a 3D model (an .obj through `parseObj`): models/<name>/<name>.mdl, a `generic2` material (the shader the
    // library's 3D models use, lit by the legacy `point` lights) for each of its materials under
    // materials/models/<name>/ with the textures the .mtl names (`textures` maps that file name to its picture) and a
    // model layer of `size` scene units in the middle of the scene
    int addModel (
	const std::string& name, const ObjModel& model, const std::map<std::string, TextureImage>& textures, float size,
	std::optional<std::pair<float, float>> origin = std::nullopt
    );

    // what the 2.8.42 editor does with an .obj in a 3D scene (File > New from a model, checked on the Windows VM): the
    // original .obj and .mtl are copied to models/<name>/, models/<name>.json says {normals, tangentspace},
    // models/<name>/<name>.mdl is what resourcecompiler64 makes of the .obj (`ObjMode::Compiler`), each material is a
    // `generic4` material under materials/models/<name>/ (`fbx`: the bytes of an .fbx the `obj` text was converted
    // from; it is copied instead of the .obj / .mtl) (a mesh with a texture: the picture, copied with a dxt5 .tex;
    // without one util/white and Alpha / Color constants) and the model layer has no transform (it stands at the
    // origin, scale 1). `textures` maps the .mtl's file names to their bytes and decoded pictures
    struct ModelTexture {
	std::vector<uint8_t> file;
	TextureImage image;
	// the name the picture is written under instead of its key's (an FBX's embedded picture: embedded_<n>.<ext>)
	std::string fileName;
    };

    // the pictures the Import Model window's Select Texture / Select Normal Map gave a material (keys of `textures`):
    // they replace the .mtl's picture, the material keeps its name; a normal map is a second texture ("rg88n", half
    // mipmaps)
    struct ModelMaterialPick {
	std::string diffuse;
	std::string normal;
	std::optional<TextureOptions> options;
    };

    // `features`: the model's `<model>.features.json` (WE 2.9) when it has one: blending, culling, fog and scrolling
    // of the materials it names, clamp / mirror of the textures. The model json has WE 2.9's keys (separatematerials,
    // hasvertexcolors, vertexcolors when the model has colours and `vertexColors` asks for them: then the .mdl
    // carries them and the materials get VERTEXCOLOR)
    int addModel3D (
	const std::string& name, const std::string& obj, const std::string& mtl,
	const std::map<std::string, ModelTexture>& textures, const TextureOptions& options = {},
	const std::map<std::string, ModelMaterialPick>& picks = {}, const std::string& fbx = {},
	const ModelFeatures* features = nullptr, bool vertexColors = true, const ModelPlacement& placement = {}
    );

    // WE 2.9's import of an OpenSpace model: models/<name>/<name>.osmodel with its buffer next to it under the name
    // its `buffers[0].uri` gives, models/<name>/<name>.json (separatematerials, normals, tangentspace,
    // hasvertexcolors and, with `vertexColors`, vertexcolors), the .mdl from compileOpenSpaceModel, a `generic4`
    // material per label (VERTEXCOLOR with `vertexColors`; a billboard submesh's `<texture>_billboard` material is
    // billboard4 with RECEIVESHADOWS 0) and a layer at the origin playing the first animation. Throws for a model the
    // compiler refuses
    int addOpenSpaceModel3D (
	const std::string& name, const std::string& osmodel, const std::vector<uint8_t>& buffer,
	const std::map<std::string, ModelTexture>& textures, const TextureOptions& options = {},
	const std::map<std::string, ModelMaterialPick>& picks = {}, const ModelFeatures* features = nullptr,
	bool vertexColors = true, const ModelPlacement& placement = {}
    );

    // imports an image as a puppet layer: like `addImage` plus models/<name>_puppet.mdl compiled from `source`
    // (PUED0003; its puppet gets the layer's material), the model's `puppet` key and an animation layer for the first
    // animation
    int addPuppet (
	const std::string& name, const TextureImage& image, nlohmann::json source,
	const TextureOptions& options = importedImageOptions (),
	std::optional<std::pair<float, float>> origin = std::nullopt
    );

    // WE 2.9's Add Sprite (3D scenes only): the picture as materials/<name>.tex (rgba8888, clamped, half mipmaps: the
    // `imageshaders` template's texture settings), without one WE's sprites/sunsprite_greyscale; a billboard4
    // material materials/<name>[_n]_sprite.json (first free n) and a layer {name, sprite} at the origin. `taken` says
    // which files there are besides the ones held here (the open folder's)
    int addSprite (
	const std::string& name, const std::optional<TextureImage>& image,
	const std::function<bool (const std::string&)>& taken = {}
    );

    void addFile (const std::string& path, SharedBytes data);

    [[nodiscard]] std::optional<std::vector<uint8_t>> file (const std::string& path) const;
    [[nodiscard]] std::optional<SharedBytes> sharedFile (const std::string& path) const;
    [[nodiscard]] bool hasFile (const std::string& path) const { return m_files.contains (path); }
    [[nodiscard]] bool perspective () const;
    [[nodiscard]] std::optional<std::string> fileText (const std::string& path) const;
    void removeFile (const std::string& path);
    // a file taken away in the editor: the folder still has it until the next save
    void deleteFile (const std::string& path);
    [[nodiscard]] bool isDeleted (const std::string& path) const { return m_deleted.contains (path); }
    [[nodiscard]] const std::set<std::string>& deletedFiles () const { return m_deleted; }
    // everything is in the folder: from now on it is read from there, also what other programs change in it
    void markFilesSaved () {
	m_files.clear ();
	m_deleted.clear ();
    }

    // puts the project on disk: every file goes to `write`, the deleted ones leave `root`. False when a file could not
    // be written or its name leads out of the folder, `failed` is that name
    bool applyTo (
	const std::filesystem::path& root, std::string& failed,
	const std::function<bool (const std::string&, const std::vector<uint8_t>&)>& write
    ) const;

    [[nodiscard]] std::map<std::string, std::vector<uint8_t>> files () const;
    bool forEachFile (const std::function<bool (const std::string&, const std::vector<uint8_t>&)>& visit) const;
    [[nodiscard]] const std::map<std::string, SharedBytes>& assetFiles () const { return m_files; }
    [[nodiscard]] std::vector<std::string> filePaths () const;
    // the project as a scene.pkg: scene.json and what it uses (project.json stays outside, like the editor's)
    [[nodiscard]] std::vector<uint8_t> package () const;

private:
    [[nodiscard]] std::pair<float, float> middle () const;
    int addImageFiles (
	const std::string& name, int width, int height, bool spriteSheet, std::optional<std::pair<float, float>> origin,
	std::optional<std::pair<float, float>> cropOffset = std::nullopt
    );

    SceneDocument m_scene = SceneDocument::blank2D (1920, 1080);
    nlohmann::json m_project;
    bool m_projectChanged = false;
    std::map<std::string, SharedBytes> m_files;
    std::set<std::string> m_deleted;
};
}
