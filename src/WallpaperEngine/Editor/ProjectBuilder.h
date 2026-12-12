#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "ModelCompiler.h"
#include "SceneDocument.h"
#include "TextureCompiler.h"

namespace WallpaperEngine::Editor {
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

    SceneDocument& scene () { return m_scene; }
    [[nodiscard]] const SceneDocument& scene () const { return m_scene; }

    // `cropOffset` is where a cropped picture's middle lies from the middle of the original picture (y up, the
    // importer's `cropoffset` of the model json: Align with Background moves a layer there)
    int addImage (
	const std::string& name, const TextureImage& image, const TextureOptions& options = {},
	std::optional<std::pair<float, float>> origin = std::nullopt,
	std::optional<std::pair<float, float>> cropOffset = std::nullopt
    );

    // an animated picture (the frames of a GIF) as one sprite sheet texture (`compileSpriteSheet`, every frame shown
    // for `frameSeconds`) and a material with the SPRITESHEET combo; one frame is the plain `addImage`
    int addAnimatedImage (
	const std::string& name, const std::vector<TextureImage>& frames, float frameSeconds,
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
    };

    // the pictures the Import Model window's Select Texture / Select Normal Map gave a material (keys of `textures`):
    // they replace the .mtl's picture, the material keeps its name; a normal map is a second texture ("rg88n", half
    // mipmaps)
    struct ModelMaterialPick {
	std::string diffuse;
	std::string normal;
    };

    int addModel3D (
	const std::string& name, const std::string& obj, const std::string& mtl,
	const std::map<std::string, ModelTexture>& textures, const TextureOptions& options = {},
	const std::map<std::string, ModelMaterialPick>& picks = {}, const std::string& fbx = {}
    );

    // imports an image as a puppet layer: like `addImage` plus models/<name>_puppet.mdl compiled from `source`
    // (PUED0002; its puppet gets the layer's material), the model's `puppet` key and an animation layer for the first
    // animation
    int addPuppet (
	const std::string& name, const TextureImage& image, nlohmann::json source, const TextureOptions& options = {},
	std::optional<std::pair<float, float>> origin = std::nullopt
    );

    void addFile (const std::string& path, std::vector<uint8_t> data);

    [[nodiscard]] std::optional<std::vector<uint8_t>> file (const std::string& path) const;
    [[nodiscard]] bool hasFile (const std::string& path) const { return m_files.contains (path); }
    [[nodiscard]] std::optional<std::string> fileText (const std::string& path) const;
    void removeFile (const std::string& path);

    [[nodiscard]] std::map<std::string, std::vector<uint8_t>> files () const;
    bool forEachFile (const std::function<bool (const std::string&, const std::vector<uint8_t>&)>& visit) const;
    [[nodiscard]] const std::map<std::string, std::vector<uint8_t>>& assetFiles () const { return m_files; }
    [[nodiscard]] std::vector<std::string> filePaths () const;
    // the project as a scene.pkg: scene.json and what it uses (project.json stays outside, like the editor's)
    [[nodiscard]] std::vector<uint8_t> package () const;

private:
    int addImageFiles (
	const std::string& name, std::vector<uint8_t> texture, int width, int height, bool spriteSheet,
	std::optional<std::pair<float, float>> origin, std::optional<std::pair<float, float>> cropOffset = std::nullopt
    );

    SceneDocument m_scene = SceneDocument::blank2D (1920, 1080);
    nlohmann::json m_project;
    bool m_projectChanged = false;
    std::map<std::string, std::vector<uint8_t>> m_files;
    int m_width = 1920;
    int m_height = 1080;
};
}
