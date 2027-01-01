#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "TextureCompiler.h"

namespace WallpaperEngine::Editor {
// The layers of a Photoshop file: their tree, place and pixels. 8 bit RGB and greyscale documents, what the puppet
// import takes
class PsdDocument {
public:
    struct Channel {
	int id = 0;
	size_t offset = 0;
	size_t size = 0;
    };

    struct Layer {
	std::string name;
	// Photoshop's own number of the layer, it stays when the layer is renamed or moved
	std::optional<uint32_t> id;
	int left = 0;
	int top = 0;
	int right = 0;
	int bottom = 0;
	std::array<char, 4> blend { 'n', 'o', 'r', 'm' };
	uint8_t opacity = 255;
	bool visible = true;
	bool group = false;
	bool clipping = false;
	bool mask = false;
	bool vector = false;
	// text, adjustments, smart objects and layer effects
	bool live = false;
	// Blend If, fill opacity or knockout
	bool mixing = false;
	std::vector<Channel> channels;
	// the topmost first
	std::vector<size_t> children;

	[[nodiscard]] bool hasPixels () const { return !group && right > left && bottom > top; }
    };

    static PsdDocument read (std::vector<uint8_t> bytes);

    [[nodiscard]] TextureImage pixels (const Layer& layer) const;

    int width = 0;
    int height = 0;
    bool grey = false;
    std::vector<Layer> layers;
    std::vector<size_t> top;

private:
    std::vector<uint8_t> m_bytes;
};
}
