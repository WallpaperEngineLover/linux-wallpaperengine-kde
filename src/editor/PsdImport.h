#pragma once

#include <string>
#include <vector>

#include "PuppetWarpDialog.h"
#include "WallpaperEngine/Editor/PsdPuppet.h"
#include "WallpaperEngine/Editor/SheetPuppet.h"

namespace Editor::PsdImport {
// the puppet of the document as the Puppet Warp window's settings. `before` are the ones of the layer it is imported
// into again: what was set for its joints stays, joints added by hand keep their place in the artwork. A puppet sheet
// keeps its root, and the joints added by hand keep their weights (moved with their limb by `move`, like WE 2.9)
PuppetWarpDialog::Settings settingsOf (
    const WallpaperEngine::Editor::PsdPuppet::Puppet& puppet, const std::string& file,
    const PuppetWarpDialog::Settings* before = nullptr, const WallpaperEngine::Editor::SheetMove* move = nullptr
);

// a puppet WE's editor imported from a PSD: what its sheet's .tex-json says about the document (`psdsource`) becomes
// the settings' `psd` and the joints' layers. `weights` are the ones in the puppet's file. False without such data
bool takeSource (
    const nlohmann::json& sheetSettings, const nlohmann::json& weights, PuppetWarpDialog::Settings& settings
);

// the locked mesh can follow its artwork: every painting is still there and none is new
bool keepsMesh (const WallpaperEngine::Editor::PsdPuppet::Puppet& puppet, const PuppetWarpDialog::Settings& before);

std::vector<std::string> changes (
    const WallpaperEngine::Editor::PsdPuppet::Rig& rig, const WallpaperEngine::Editor::PsdPuppet::Puppet& puppet,
    const PuppetWarpDialog::Settings& before
);
}
