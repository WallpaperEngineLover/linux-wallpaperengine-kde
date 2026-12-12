#pragma once

#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <glm/vec4.hpp>
#include <optional>
#include <string>

#include "TextureProvider.h"

namespace WallpaperEngine::Render {
using namespace WallpaperEngine::Data::Assets;
class WallpaperState {
public:
    enum class TextureUVsScaling : uint8_t {
	DefaultUVs,
	ZoomFitUVs,
	ZoomFillUVs,
	StretchUVs,
	CenterUVs,
	FreeUVs,
    };

    struct Alignment {
	float position = 0.5f;
	float x = 0.5f;
	float y = 0.5f;
	/** Free zoom, 0..2, 1 is the native size */
	float zoom = 1.0f;

	bool operator== (const Alignment&) const = default;
    };

    static std::optional<TextureUVsScaling> parseScalingMode (const std::string& value);
    /** an alignment setting (0-100, zoom 0-200) as WE keeps it: times its float 0.01, so 20 is a hair under 0.2 */
    static float alignmentFraction (float percent) { return percent * 0.0099999998f; }

    WallpaperState (const TextureUVsScaling& textureUVsMode, const uint32_t& clampMode);

    [[nodiscard]] bool hasChanged (
	const glm::ivec4& viewport, const bool& vflip, const int& projectionWidth, const int& projectionHeight
    ) const;

    void resetUVs ();
    /**
     * The canvas units the output leaves out on each side (left, right, bottom, top, negative where it letterboxes)
     * for WE's alignment mode (0 cover, 1 fit, 2 stretch, 3 center, 4 free)
     */
    [[nodiscard]] glm::vec4 alignmentMargins (int mode) const;
    void setMargins (const glm::vec4& margins);

    [[nodiscard]] auto getTextureUVs () const { return m_UVs; };
    [[nodiscard]] bool isVFlipped () const { return m_vflip; }

    template <WallpaperState::TextureUVsScaling> void updateTextureUVs ();

    void updateState (
	const glm::ivec4& viewport, const bool& vflip, const int& projectionWidth, const int& projectionHeight
    );

    [[nodiscard]] TextureUVsScaling getTextureUVsScaling () const;
    [[nodiscard]] uint32_t getClampingMode () const;

    // safe while rendering (hotswap), the next updateUVs() recomputes even with an unchanged viewport
    void setTextureUVsStrategy (TextureUVsScaling strategy);

    [[nodiscard]] float getZoom () const;

    // on top of the scaling mode: > 1 crops tighter, < 1 shows more past [0,1] (border clamping); clamped, live like
    // setTextureUVsStrategy()
    void setZoom (float zoom);

    [[nodiscard]] float getOffsetX () const;
    [[nodiscard]] float getOffsetY () const;

    void setOffset (float offsetX, float offsetY);
    // the hotswap zoom and offset over UVs (ustart, uend, vstart, vend) that already show the whole frame
    [[nodiscard]] glm::vec4 zoomedAndOffset (glm::vec4 uvs) const;

    void setAlignment (const Alignment& alignment);
    [[nodiscard]] const Alignment& getAlignment () const { return m_alignment; }

    [[nodiscard]] int getViewportWidth () const;
    [[nodiscard]] int getViewportHeight () const;
    [[nodiscard]] int getProjectionWidth () const;
    [[nodiscard]] int getProjectionHeight () const;

private:
    struct {
	float ustart;
	float uend;
	float vstart;
	float vend;
    } m_UVs {};

    struct {
	int width;
	int height;
    } m_viewport {};

    struct {
	int width;
	int height;
    } m_projection {};

    bool m_vflip = false;

    TextureUVsScaling m_textureUVsMode = TextureUVsScaling::DefaultUVs;
    uint32_t m_clampingMode = TextureFlags_NoFlags;
    float m_zoom = 1.0f;
    float m_offsetX = 0.0f;
    float m_offsetY = 0.0f;
    Alignment m_alignment = {};
    bool m_uvsDirty = false;
};
}
