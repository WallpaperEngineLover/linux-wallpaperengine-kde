#pragma once

#include <vector>

#include <nlohmann/json.hpp>

// "Mark Edges to Open" of the original: a locked mesh stays whole in the file, the marked edges (`spliceedges`) and
// what they do to each point (`adjacentvertexids`, `duplicatedvertices`) are carried out by the compiler
namespace WallpaperEngine::Editor::PuppetSplice {
// the puppet with its marked edges open: the copies of the points at the end of `vertices`, the faces on their own
// side; `origins` gets the place of the point each copy was cut from
nlohmann::json opened (nlohmann::json puppet, std::vector<size_t>* origins = nullptr);
}
