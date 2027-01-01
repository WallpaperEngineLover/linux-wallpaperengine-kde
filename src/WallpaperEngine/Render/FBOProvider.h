#pragma once

#include <atomic>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <string_view>

#include "CFBO.h"
#include "WallpaperEngine/Data/Model/Effect.h"

namespace WallpaperEngine::Render {
using namespace WallpaperEngine::Data::Model;

class FBOProvider {
public:
    explicit FBOProvider (const FBOProvider* parent);

    /** An effect.json buffer for an object of the given size */
    std::shared_ptr<CFBO> create (const FBO& base, glm::vec2 objectSize, bool hdr);
    std::shared_ptr<CFBO> create (
	const std::string& name, TextureFormat format, uint32_t flags, float scale, glm::vec2 realSize,
	glm::vec2 textureSize, const glm::vec4& borderColor = { 0.0f, 0.0f, 0.0f, 1.0f }, uint32_t mipLevels = 1
    );
    std::shared_ptr<CFBO> alias (const std::string& newName, const std::string& original);
    [[nodiscard]] std::shared_ptr<CFBO> find (const std::string& name) const;
    void remove (const std::string& name);
    /** Drops the buffers whose name starts like this and that nobody but the provider holds any more */
    void removeUnused (std::string_view prefix);

    // counts every create, alias and remove of any provider: a pointer found earlier is still the one `find` gives
    // while this has not moved
    [[nodiscard]] static uint64_t generation () { return s_generation.load (std::memory_order_relaxed); }

private:
    static inline std::atomic<uint64_t> s_generation { 0 };

    const FBOProvider* m_parent;
    std::map<std::string, std::shared_ptr<CFBO>> m_fbos = {};
};
}
