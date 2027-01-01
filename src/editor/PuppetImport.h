#pragma once

#include <functional>
#include <string>

#include <QImage>
#include <QStringList>

#include "PuppetWarpDialog.h"

// a puppet source of the original's editor (`models/<name>_puppet.json`) as the settings of Edit Puppet Warp
namespace Editor::PuppetImport {
using TextureReader = std::function<QImage (const std::string& texture)>;
using JsonReader = std::function<nlohmann::json (const std::string& path)>;

PuppetWarpDialog::Settings settingsOf (
    const nlohmann::json& original, const WallpaperEngine::Editor::TextureImage& picture, const TextureReader& texture,
    const JsonReader& document, QStringList* left = nullptr
);
}
