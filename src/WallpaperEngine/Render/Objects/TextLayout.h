#pragma once

#include <cstdint>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

struct FT_LibraryRec_;
struct FT_FaceRec_;
typedef struct FT_LibraryRec_* FT_Library;
typedef struct FT_FaceRec_* FT_Face;
struct hb_font_t;

namespace WallpaperEngine::Render::Objects {

enum class TextAlign { Left = 0, Center = 1, Right = 2 };

struct TextLayoutParams {
    /** pointsize clamped to [1, 256], glyphs are rasterized at size * 300 / 72 pixels */
    float size = 32.0f;
    glm::vec2 spacing = { 0.0f, 0.0f };
    bool msdf = false;
    TextAlign align = TextAlign::Center;
    /** 0 = no wrapping */
    float maxWidth = 0.0f;
    /** 0 = no limit */
    int maxRows = 0;
    bool ellipsis = false;
    bool blockAlign = false;
    /** path deformation: 0 none, 1 every glyph on its own, 2 word by word */
    int pathGroups = 0;
    /** path deformation only: 0 bottom, 1 center, 2 top */
    int verticalAlign = 1;

    bool operator== (const TextLayoutParams&) const = default;
};

struct TextGlyphQuad {
    /** x0, y0, x1, y1 in raster pixels, y up, first baseline at 0 */
    glm::vec4 rect;
    /** u0, v0 (top), u1, v1 (bottom) */
    glm::vec4 uv;
    uint32_t group = 0;
};

/** glyphs that move along a path together: their horizontal extent and line */
struct TextPathGroup {
    float start = std::numeric_limits<float>::max ();
    float end = -std::numeric_limits<float>::max ();
    float lineY = 0.0f;
};

struct TextLayoutResult {
    std::vector<TextGlyphQuad> quads;
    std::vector<TextGlyphQuad> colorQuads;
    float minX = 0.0f;
    float bottom = 0.0f;
    float maxX = 0.0f;
    float top = 0.0f;
    float pitch = 0.0f;
    int lines = 0;
    float ascender = 0.0f;
    float descender = 0.0f;
    bool valid = false;

    std::vector<TextPathGroup> pathGroups;
    /** extent of every group together, 0 included */
    float pathStart = 0.0f;
    float pathEnd = 0.0f;
    float pathLineOffset = 0.0f;
    /** farthest glyph corner from its group's centre on the path, plus the line's distance */
    float pathRadius = 0.0f;
    /** the same with the distance field's margin, equal to pathRadius without one */
    float pathFieldRadius = 0.0f;
};

struct TextFontSource {
    std::shared_ptr<const std::vector<uint8_t>> data;
    std::string path;
};

// 2.8.42 text layout: HarfBuzz runs per font, wrapping, row limit with ellipsis, justification, an R8
// coverage or RGBA MSDF atlas (32 px per em + 12 px range); colour glyphs go to a second RGBA atlas, distance fields
// plus a colour texture in MSDF mode. Raster pixels, before the object's scale
class TextLayout {
public:
    TextLayout ();
    ~TextLayout ();

    TextLayout (const TextLayout&) = delete;
    TextLayout& operator= (const TextLayout&) = delete;

    bool setPrimaryFont (std::shared_ptr<const std::vector<uint8_t>> data, const std::string& path);
    void setFallbackFonts (std::vector<TextFontSource> fonts);
    [[nodiscard]] bool hasFont () const { return !m_faces.empty (); }

    TextLayoutResult layout (const std::string& utf8, const TextLayoutParams& params);

    /** a path group index per character of a line: a new group starts at a cluster (or run) start that is not a
     * mark, joiner, skin tone or tag; word by word only where whitespace begins or ends */
    static std::vector<uint32_t>
    pathGroupIds (const std::u32string& line, const std::vector<size_t>& clusterStarts, int mode);

    [[nodiscard]] int getAtlasSize () const { return m_atlas.size; }
    [[nodiscard]] int getAtlasChannels () const { return m_atlas.channels; }
    [[nodiscard]] const std::vector<uint8_t>& getAtlasPixels () const { return m_atlas.pixels; }
    bool takeAtlasChanged ();

    [[nodiscard]] int getColorAtlasSize () const { return m_colorAtlas.size; }
    [[nodiscard]] const std::vector<uint8_t>& getColorAtlasPixels () const { return m_colorAtlas.pixels; }
    /** MSDF mode only: the glyphs' colours at getColorScale () times the colour atlas' resolution */
    [[nodiscard]] int getColorScale () const { return m_colorAtlas.colorScale; }
    [[nodiscard]] const std::vector<uint8_t>& getColorTexturePixels () const { return m_colorAtlas.colorPixels; }
    bool takeColorAtlasChanged ();

private:
    struct Face {
	FT_Face face = nullptr;
	hb_font_t* font = nullptr;
	std::shared_ptr<const std::vector<uint8_t>> data;
	std::string path;
	bool color = false;
    };

    struct GlyphBox {
	int x0 = 0;
	int y0 = 0;
	int x1 = 0;
	int y1 = 0;
    };

    struct AtlasGlyph {
	int width = 0;
	int height = 0;
	std::vector<uint8_t> pixels;
	std::vector<uint8_t> colorPixels;
	int x = -1;
	int y = -1;
	bool color = false;
	GlyphBox bitmapBox;
    };

    struct Atlas {
	int size = 512;
	int channels = 1;
	/** colour texture size = size * colorScale, 0 when there is none */
	int colorScale = 0;
	std::vector<uint8_t> pixels;
	std::vector<uint8_t> colorPixels;
	std::vector<uint64_t> packOrder;
	int shelfY = 0;
	int shelfHeight = 0;
	int shelfX = 0;
	bool changed = true;
    };

    struct ShapedGlyph {
	uint64_t key = 0;
	uint32_t cluster = 0;
	char32_t codepoint = 0;
	float advance = 0.0f;
	float yAdvance = 0.0f;
	float x0 = 0.0f;
	float y0 = 0.0f;
	float x1 = 0.0f;
	float y1 = 0.0f;
	float pad = 0.0f;
	bool color = false;
    };

    struct Run {
	size_t face = 0;
	size_t start = 0;
	std::u32string text;
    };

    bool addFace (std::shared_ptr<const std::vector<uint8_t>> data, const std::string& path);
    void clearFaces ();
    void applySize (float size);
    int faceFor (char32_t codepoint);
    std::vector<Run> itemize (const std::u32string& line);
    std::vector<ShapedGlyph> shape (const std::u32string& line, const TextLayoutParams& params);
    /** right edge of the last glyph of a shaped string, what WE measures an ellipsis candidate by */
    float measureRight (const std::u32string& line);

    struct LayoutLine {
	std::vector<ShapedGlyph> glyphs;
	float width;
	std::vector<uint32_t> groups;
    };
    struct LineExtent {
	float minX, minY, maxX, maxY;
    };
    struct Overflow {
	bool reshape;
	bool lastLine;
    };
    static std::vector<std::u32string> splitLines (const std::u32string& text, const TextLayoutParams& params);
    static LineExtent measureLine (
	std::vector<ShapedGlyph>& kept, const std::u32string& line, bool wrapped, const TextLayoutParams& params
    );
    Overflow wrapAtOverflow (
	std::vector<std::u32string>& lines, std::vector<bool>& wrapped, std::vector<ShapedGlyph>& kept, size_t i,
	const ShapedGlyph& glyph, size_t finishedRows, const TextLayoutParams& params
    );
    void placeQuads (
	const std::vector<LayoutLine>& finished, float widest, float pitch, const TextLayoutParams& params,
	TextLayoutResult& result
    );
    void measurePathGroups (
	const std::vector<LayoutLine>& finished, const TextLayoutParams& params, TextLayoutResult& result
    );
    const GlyphBox* glyphBox (size_t face, uint32_t glyph);
    AtlasGlyph* atlasGlyph (size_t face, uint32_t glyph);
    static bool renderPlainGlyph (FT_Face face, uint32_t glyph, AtlasGlyph& out);
    static bool renderMsdfGlyph (FT_Face face, uint32_t glyph, AtlasGlyph& out);
    bool renderColorMsdfGlyph (FT_Face face, uint32_t glyph, AtlasGlyph& out);
    bool pack (Atlas& atlas, uint64_t key, AtlasGlyph& glyph);
    void repackAtlas (Atlas& atlas, int size);
    void resetAtlases ();

    FT_Library m_library = nullptr;
    std::vector<std::unique_ptr<Face>> m_faces;
    std::vector<TextFontSource> m_fallbackSources;
    bool m_fallbacksLoaded = false;
    std::set<char32_t> m_fallbackTried;
    float m_size = 0.0f;
    bool m_msdf = false;

    std::unordered_map<uint64_t, GlyphBox> m_boxes;
    std::unordered_map<uint64_t, AtlasGlyph> m_glyphs;

    Atlas m_atlas;
    Atlas m_colorAtlas;
    bool m_atlasFull = false;
};
}
