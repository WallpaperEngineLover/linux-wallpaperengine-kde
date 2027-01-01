#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "WallpaperEngine/Editor/PuppetAttachments.h"

namespace Editor {
// what the overlays and lists show of a puppet's compiled file, read when it is first asked for
class PuppetFacts {
public:
    PuppetFacts () = default;
    explicit PuppetFacts (std::vector<uint8_t> mdl) : m_mdl (std::move (mdl)) { }

    [[nodiscard]] const std::vector<uint8_t>& mdl () const { return m_mdl; }
    [[nodiscard]] const auto& outline () const { return once (m_outline, WallpaperEngine::Editor::puppetOutline); }
    [[nodiscard]] const auto& capsules () const { return once (m_capsules, WallpaperEngine::Editor::boneCapsules); }
    [[nodiscard]] const auto& clips () const { return once (m_clips, WallpaperEngine::Editor::clipNames); }

    [[nodiscard]] const std::optional<glm::mat4>& attachment (const std::string& name) const {
	const auto known = m_attachments.find (name);

	return known != m_attachments.end ()
	    ? known->second
	    : m_attachments.emplace (name, WallpaperEngine::Editor::attachmentPlace (m_mdl, name)).first->second;
    }

private:
    template <typename Value, typename Read>
    [[nodiscard]] const Value& once (std::optional<Value>& value, const Read& read) const {
	if (!value) {
	    value = read (m_mdl);
	}

	return *value;
    }

    std::vector<uint8_t> m_mdl;
    mutable std::optional<WallpaperEngine::Editor::PuppetOutline> m_outline;
    mutable std::optional<std::vector<WallpaperEngine::Editor::BoneCapsule>> m_capsules;
    mutable std::optional<std::vector<std::pair<int, std::string>>> m_clips;
    mutable std::map<std::string, std::optional<glm::mat4>> m_attachments;
};
}
