#pragma once

#include <memory>
#include <vector>

#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/Path.h"
#include "WallpaperEngine/Data/Model/Types.h"

namespace WallpaperEngine::Data::Parsers {
std::shared_ptr<const Model::PathData> parsePath (const WallpaperEngine::Data::JSON::JSON& it);
/** What of its points can change: every position, the free handles and the outgoing one of mirrored handles */
std::vector<Model::PathValue>
parsePathValues (const WallpaperEngine::Data::JSON::JSON& it, const Model::Properties& properties);
}
