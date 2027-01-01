#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// `models/<name>_puppet.json`, the original editor's source of a puppet. There bones have ids from the editor's
// counter; here they are named by their position in the list
namespace WallpaperEngine::Editor::PuppetFile {
struct Picture {
    int width = 0;
    int height = 0;
    std::string material;
    std::string texture;
};

std::string pathFor (const std::string& mdl);

// an id for every bone: the ones there are stay, 0 or a repeated one gets the next free one from `next` on
std::vector<int> bonesIds (std::vector<int> ids, size_t bones, int next);

// `own` is what only this editor knows. It comes with a digest of the rest, so it no longer counts once the original's
// editor has changed the file
nlohmann::json
written (nlohmann::json source, const std::vector<int>& ids, const Picture& picture, const nlohmann::json& own);

// null when there is none or the file was changed since
nlohmann::json ownPart (const nlohmann::json& file);

std::vector<int> idsOf (const nlohmann::json& file);

// an expression from before WE 2.9: shapes without a matrix are shown at 1, a neutral cell (0, 0) of a plain 0 to 1
// expression goes into the cell at 1 and one of a wider expression stays only with `modifydefault`
nlohmann::json expressionFromBefore29 (nlohmann::json expression);

// the source for a picture of another size, which keeps what it showed at its top left: the geometry moves with it and
// the poses and clips against it, so the puppet stays where it is. With appearances only the texture coordinates and
// `editor.textureorigin` follow. Nothing when a smaller picture no longer holds them all
std::optional<nlohmann::json> resized (nlohmann::json file, int width, int height);

// a source whose `editor.textureorigin` is not the middle of its picture (the sheet of its appearances grew), with the
// geometry measured from the middle
nlohmann::json centred (nlohmann::json file);

// the source with bones by position, in the units of the current version
nlohmann::json numbered (nlohmann::json file);
}
