#include "CText.h"
#include "ParallaxClamp.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/Fonts/SystemFonts.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
#include <strings.h>
#include <vector>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/Model/Alignment.h"
#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/Material.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Model/UserSetting.h"
#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/CFBO.h"
#include "WallpaperEngine/Render/Camera.h"
#include "WallpaperEngine/Render/ImageDecoder.h"
#include "WallpaperEngine/Render/TextureProvider.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"

using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Render::Objects::Effects;
using WallpaperEngine::Data::Parsers::MaterialParser;

namespace {
const std::vector<std::string> kFontCandidates = {
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/usr/share/fonts/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
};

struct FontMatch {
    std::string path;
    std::string families;
};

FontMatch fontconfigMatch (const std::string& font) {
    const auto list = Fonts::systemFontFamilies (font);
    std::string family;

    for (const auto& name : list) {
	family += (family.empty () ? "" : ",") + name;
    }

    const std::string output = Fonts::fcMatch (family.empty () ? "sans-serif" : family, "%{family}\\n%{file}");
    const size_t newline = output.find ('\n');

    if (newline == std::string::npos) {
	return {};
    }

    FontMatch match { output.substr (newline + 1), output.substr (0, newline) };

    std::error_code error;

    return !match.path.empty () && std::filesystem::exists (match.path, error) ? match : FontMatch {};
}

std::string installedFamily (const std::vector<std::string>& families) { return Fonts::installedFamilyFile (families); }

const std::vector<std::vector<std::string>> kFallbackBefore = {
    { "Arial", "Liberation Sans", "Arimo" },
    { "Segoe UI Emoji" },
    { "Arial Unicode MS" },
    { "Segoe UI" },
};
const std::vector<std::vector<std::string>> kFallbackAfter = {
    { "Segoe UI Symbol" },
    { "Microsoft YaHei", "Noto Sans CJK SC", "Source Han Sans SC", "WenQuanYi Zen Hei", "Droid Sans Fallback" },
    { "Malgun Gothic", "Noto Sans CJK KR", "Source Han Sans KR" },
};

// WE's fallback fonts: Windows fonts and the assets' Twemoji;
// Windows fonts count when installed under their family (arial.ttf also via metric clones), CJK through the usual Linux
// CJK families
std::shared_ptr<const std::vector<uint8_t>>
sharedFontData (const WallpaperEngine::Assets::AssetLocator& assets, const std::string& path) {
    static std::map<std::pair<const void*, std::string>, std::weak_ptr<const std::vector<uint8_t>>> cache;

    for (auto it = cache.begin (); it != cache.end ();) {
	it = it->second.expired () ? cache.erase (it) : std::next (it);
    }

    auto& slot = cache[{ &assets, path }];

    if (auto data = slot.lock ()) {
	return data;
    }

    auto stream = assets.read (path);
    stream->seekg (0, std::ios::end);
    const auto size = stream->tellg ();
    stream->seekg (0, std::ios::beg);
    std::vector<uint8_t> data (static_cast<size_t> (size));
    stream->read (reinterpret_cast<char*> (data.data ()), size);

    auto shared = std::make_shared<const std::vector<uint8_t>> (std::move (data));
    slot = shared;
    return shared;
}

std::vector<TextFontSource> weFallbackFonts (const WallpaperEngine::Assets::AssetLocator& assets) {
    static std::shared_ptr<const std::vector<uint8_t>> twemoji;
    static bool twemojiRead = false;

    if (!twemojiRead) {
	twemojiRead = true;

	try {
	    auto stream = assets.read ("fonts/TwemojiMozilla.ttf");
	    stream->seekg (0, std::ios::end);
	    const auto size = stream->tellg ();
	    stream->seekg (0, std::ios::beg);
	    std::vector<uint8_t> data (static_cast<size_t> (size));
	    stream->read (reinterpret_cast<char*> (data.data ()), size);
	    twemoji = std::make_shared<const std::vector<uint8_t>> (std::move (data));
	} catch (const std::exception& e) {
	    sLog.error ("CText: cannot read fonts/TwemojiMozilla.ttf: ", e.what ());
	}
    }

    std::vector<TextFontSource> fonts;

    for (const auto& families : kFallbackBefore) {
	if (std::string path = installedFamily (families); !path.empty ()) {
	    fonts.push_back ({ nullptr, std::move (path) });
	}
    }

    if (twemoji != nullptr) {
	fonts.push_back ({ twemoji, "fonts/TwemojiMozilla.ttf" });
    }

    for (const auto& families : kFallbackAfter) {
	if (std::string path = installedFamily (families); !path.empty ()) {
	    fonts.push_back ({ nullptr, std::move (path) });
	}
    }

    return fonts;
}

class TextAtlasTexture final : public WallpaperEngine::Render::TextureProvider {
public:
    TextAtlasTexture () {
	glGenTextures (1, &m_textureID);
	glBindTexture (GL_TEXTURE_2D, m_textureID);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    ~TextAtlasTexture () override { glDeleteTextures (1, &m_textureID); }

    void upload (int size, int channels, const uint8_t* pixels) {
	m_size = static_cast<uint32_t> (size);
	m_channels = channels;
	m_resolution = glm::vec4 (static_cast<float> (size));

	glBindTexture (GL_TEXTURE_2D, m_textureID);
	glPixelStorei (GL_UNPACK_ALIGNMENT, 1);

	if (channels == 4) {
	    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
	} else {
	    glTexImage2D (GL_TEXTURE_2D, 0, GL_R8, size, size, 0, GL_RED, GL_UNSIGNED_BYTE, pixels);
	}
    }

    [[nodiscard]] GLuint getTextureID (uint32_t) const override { return m_textureID; }
    [[nodiscard]] uint32_t getTextureWidth (uint32_t) const override { return m_size; }
    [[nodiscard]] uint32_t getTextureHeight (uint32_t index) const override { return getTextureWidth (index); }
    [[nodiscard]] uint32_t getRealWidth () const override { return m_size; }
    [[nodiscard]] uint32_t getRealHeight () const override { return getRealWidth (); }
    [[nodiscard]] TextureFormat getFormat () const override {
	return m_channels == 4 ? TextureFormat_ARGB8888 : TextureFormat_R8;
    }
    [[nodiscard]] uint32_t getFlags () const override { return TextureFlags_ClampUVs; }
    [[nodiscard]] const std::vector<FrameSharedPtr>& getFrames () const override { return m_frames; }
    [[nodiscard]] const glm::vec4* getResolution () const override { return &m_resolution; }
    [[nodiscard]] bool isAnimated () const override { return false; }

    void incrementUsageCount () const override { }
    void decrementUsageCount () const override { }
    void update () const override { }
    [[nodiscard]] bool isReady () const override { return m_size > 0; }

private:
    std::vector<FrameSharedPtr> m_frames;
    glm::vec4 m_resolution = { 0.0f, 0.0f, 0.0f, 0.0f };
    uint32_t m_size = 0;
    int m_channels = 1;
    GLuint m_textureID = GL_NONE;
};

MaterialUniquePtr buildCompositeMaterial () {
    auto pass = std::make_unique<MaterialPass> (MaterialPass {
	.blending = BlendingMode_Translucent,
	.cullmode = CullingMode_Disable,
	.depthtest = DepthtestMode_Disabled,
	.depthwrite = DepthwriteMode_Disabled,
	.shader = "genericimage",
	.textures = {},
	.usertextures = {},
	.combos = {},
	.constants = {},
    });

    auto material = std::make_unique<Material> ();
    material->filename = "<text/composite>";
    material->passes.push_back (std::move (pass));
    return material;
}

const Material& compositeMaterial () {
    static const MaterialUniquePtr material = buildCompositeMaterial ();
    return *material;
}

// the longest side of a text's buffer: a longer text loses its ends there, without the buffer it would go missing whole
float bufferLimit () { return static_cast<float> (maxImageSide () > 0 ? maxImageSide () : 16384); }

// the property setter looks the string up in a table that starts with "left" and takes that first entry when nothing
// matches
TextAlign parseAlign (const std::string& align) {
    if (align == "center") {
	return TextAlign::Center;
    }
    if (align == "right") {
	return TextAlign::Right;
    }

    return TextAlign::Left;
}
}

std::vector<std::function<void ()>> CText::fontLookups (const std::vector<std::string>& fonts) {
    std::vector<std::function<void ()>> lookups;

    for (const auto* groups : { &kFallbackBefore, &kFallbackAfter }) {
	for (const auto& families : *groups) {
	    for (const auto& family : families) {
		lookups.emplace_back ([family] { (void)Fonts::installedFamilyFile ({ family }); });
	    }
	}
    }

    for (const auto& font : fonts) {
	lookups.emplace_back ([font] { (void)fontconfigMatch (font); });
    }

    return lookups;
}

CText::CText (Wallpapers::CScene& scene, const Text& text) :
    CObject (scene, text), CRenderable (scene, text, compositeMaterial ()), ScriptableObject (scene, text),
    m_text (text), m_font (text.font), m_loadedFont (text.font) {
    // the Steam depot's assets can predate the MSDF font materials (they come with Wallpaper Engine's own updates)
    try {
	(void)this->getScene ().getScene ().project.assetLocator->readString ("materials/fonts/basefont_msdf.json");
    } catch (const std::exception&) {
	m_msdfAssets = false;
	sLog.out ("The assets have no MSDF font materials, texts draw without outline, blur and shadow");
    }

    this->registerProperty ("color", *text.color->value);
    this->registerProperty ("alpha", *text.alpha->value);
    this->registerProperty ("origin", *text.origin->value);
    this->registerProperty ("scale", *text.scale->value);
    this->registerProperty ("text", *text.text->value);
    this->registerProperty ("font", m_font);
    this->registerProperty ("parallaxDepth", *text.parallaxDepth->value);

    // the text object's property table in wallpaper64.exe 2.8.42, same names as ITextLayer
    const std::pair<const char*, const UserSettingUniquePtr&> properties[] = {
	{ "pointsize", text.pointSize },
	{ "padding", text.padding },
	{ "spacing", text.spacing },
	{ "horizontalalign", text.horizontalAlign },
	{ "verticalalign", text.verticalAlign },
	{ "anchor", text.anchor },
	{ "limitwidth", text.limitWidth },
	{ "maxwidth", text.maxWidth },
	{ "limitrows", text.limitRows },
	{ "maxrows", text.maxRows },
	{ "limituseellipsis", text.limitUseEllipsis },
	{ "blockalign", text.blockAlign },
	{ "opaquebackground", text.opaqueBackground },
	{ "backgroundcolor", text.backgroundColor },
	{ "backgroundbrightness", text.backgroundBrightness },
	{ "msdf", text.msdf },
	{ "outline", text.outline },
	{ "outlinethickness", text.outlineThickness },
	{ "outlinecolor", text.outlineColor },
	{ "blur", text.blur },
	{ "blursize", text.blurSize },
	{ "dropshadow", text.dropShadow },
	{ "dropshadowsize", text.dropShadowSize },
	{ "dropshadowopacity", text.dropShadowOpacity },
	{ "dropshadowoffset", text.dropShadowOffset },
	{ "dropshadowcolor", text.dropShadowColor },
	{ "depthtest", text.depthTest },
    };

    for (const auto& [name, setting] : properties) {
	this->registerProperty (name, *setting->value);
    }
    this->registerProperty ("copybackground", *text.copyBackground->value);
    this->registerRenderableProperties (text.renderable, *text.colorBlendMode, *text.brightness);
    this->registerPathDeformProperties (text.pathDeform);
    this->registerProperty ("pathdeformalign", *text.pathDeform.align->value);
    this->registerEffectConstants (text.effects);
}

CText::~CText () {
    if (m_layerHandle != Scripting::kInvalidLayerHandle) {
	this->getScene ().getScriptEngine ().destroyLayer (m_layerHandle);
	m_layerHandle = Scripting::kInvalidLayerHandle;
    }

    this->destroyPasses ();

    for (GLuint* buffer :
	 { &m_glyphPositions, &m_glyphTexcoords, &m_colorGlyphPositions, &m_colorGlyphTexcoords, &m_backgroundPositions,
	   &m_passSpacePosition, &m_compositePosition, &m_quadTexcoords, &m_compositeTexcoords, &m_finalTexcoords }) {
	if (*buffer != 0) {
	    glDeleteBuffers (1, buffer);
	}
    }
}

void CText::destroyPasses () {
    this->releaseEffectMaterials ();

    for (auto* pass : m_passes) {
	delete pass;
    }
    m_passes.clear ();
    m_currentMainFBO = nullptr;
    m_currentSubFBO = nullptr;
}

void CText::updateTextures () const {
    for (const auto* pass : m_passes) {
	pass->updatePlaybackTextures ();
    }
}

void CText::idleVideoTextures () const {
    for (const auto* pass : m_passes) {
	pass->idlePlaybackTextures ();
    }
}

void CText::setup () {
    const bool scripted = m_text.text->value->getScriptSource ().has_value ();
    const auto& text = m_text.text->value->getString ();

    // WE flags a text (object type 4) that another object lists in its dependencies once every object
    // exists, before the first frame
    m_isDependency = std::ranges::any_of (this->getScene ().getScene ().objects, [this] (const auto& object) {
	return object->id != m_text.id
	    && std::ranges::find (object->dependencies, m_text.id) != object->dependencies.end ();
    });

    m_layout.setFallbackFonts (weFallbackFonts (this->getAssetLocator ()));

    if (!loadFont ()) {
	return;
    }

    m_atlas = std::make_shared<TextAtlasTexture> ();
    m_colorAtlas = std::make_shared<TextAtlasTexture> ();
    m_colorTexture = std::make_shared<TextAtlasTexture> ();
    this->m_texture = m_atlas;

    for (GLuint* buffer :
	 { &m_glyphPositions, &m_glyphTexcoords, &m_colorGlyphPositions, &m_colorGlyphTexcoords, &m_backgroundPositions,
	   &m_passSpacePosition, &m_compositePosition, &m_quadTexcoords, &m_compositeTexcoords, &m_finalTexcoords }) {
	glGenBuffers (1, buffer);
    }

    const GLfloat passSpacePosition[] = { -1.0f, 1.0f, 0.0f, -1.0f, -1.0f, 0.0f, 1.0f, 1.0f,  0.0f,
					  1.0f,  1.0f, 0.0f, -1.0f, -1.0f, 0.0f, 1.0f, -1.0f, 0.0f };
    const GLfloat quadTexcoords[] = { 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f };

    glBindBuffer (GL_ARRAY_BUFFER, m_passSpacePosition);
    glBufferData (GL_ARRAY_BUFFER, sizeof (passSpacePosition), passSpacePosition, GL_STATIC_DRAW);
    glBindBuffer (GL_ARRAY_BUFFER, m_quadTexcoords);
    glBufferData (GL_ARRAY_BUFFER, sizeof (quadTexcoords), quadTexcoords, GL_STATIC_DRAW);
    // the text buffer's rows run top down like WE's (v 0 at the top of the box), the composite quad's y runs down
    const GLfloat compositeTexcoords[] = { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
    glBindBuffer (GL_ARRAY_BUFFER, m_compositeTexcoords);
    glBufferData (GL_ARRAY_BUFFER, sizeof (compositeTexcoords), compositeTexcoords, GL_STATIC_DRAW);

    // a text may start out empty, a space keeps the layout alive until its own script, another layer's (2955378002's
    // volume) or a user property fills it
    this->relayout (text.empty () ? std::string (" ") : text);

    if (scripted) {
	initScriptLayer ();
    }

    CRenderable::setup ();

    m_passLayout = this->currentPassLayout ();
    this->uploadGeometry ();
    buildPasses ();
    m_initialized = true;
}

namespace {
void warnAboutSubstitute (const std::string& font, const std::string& matchedFamilies) {
    static std::set<std::string> said;
    static const std::set<std::string> clones = { "Liberation Sans", "Arimo", "Carlito", "Caladea" };
    const auto wanted = Fonts::systemFontFamilies (font);

    if (wanted.empty () || wanted.front () == "sans-serif" || !said.insert (font).second) {
	return;
    }

    std::stringstream names (matchedFamilies);
    std::string name;
    std::string first;

    while (std::getline (names, name, ',')) {
	if (first.empty ()) {
	    first = name;
	}

	if (strcasecmp (name.c_str (), wanted.front ().c_str ()) == 0 || clones.contains (name)) {
	    return;
	}
    }

    sLog.out (
	"Warning: the font \"", wanted.front (), "\" is not installed, texts use \"", first,
	"\" instead. Add the font in ", Fonts::userFontDirectory ().string (), " (we_manager: Add font)"
    );
}
}

bool CText::loadFont () {
    // wallpapers packed in .pkg don't expose physical paths, so the font is read into memory
    if (!m_loadedFont.empty () && !m_loadedFont.starts_with ("systemfont_")) {
	try {
	    if (m_layout.setPrimaryFont (sharedFontData (getAssetLocator (), m_loadedFont), m_loadedFont)) {
		return true;
	    }
	} catch (const std::exception& e) {
	    sLog.error ("CText: cannot read font '", m_loadedFont, "': ", e.what ());
	}
    }

    // a font WE can't load falls back to arial.ttf
    const bool systemFont = m_loadedFont.starts_with ("systemfont_");

    const FontMatch match = fontconfigMatch (systemFont ? m_loadedFont : std::string ("systemfont_arial"));
    std::string fontPath = match.path;

    if (systemFont && !fontPath.empty ()) {
	warnAboutSubstitute (m_loadedFont, match.families);
    }

    if (fontPath.empty ()) {
	for (const auto& candidate : kFontCandidates) {
	    if (std::filesystem::exists (candidate)) {
		fontPath = candidate;
		break;
	    }
	}
    }

    if (fontPath.empty () || !m_layout.setPrimaryFont ({}, fontPath)) {
	sLog.error ("CText: no usable font found for ", m_text.name);
	return false;
    }

    return true;
}

void CText::initScriptLayer () {
    const auto& script = m_text.text->value->getScriptSource ();

    if (!script.has_value ()) {
	return;
    }

    // a script already running as a regular property module drives the value itself
    if (this->getScene ().getScriptEngine ().hasScript (*m_text.text->value)) {
	return;
    }

    m_layerHandle = this->getScene ().getScriptEngine ().createLayerScript (
	*script, m_text.text->value->getProperties (), m_text.text->value->getString ()
    );

    if (m_layerHandle == Scripting::kInvalidLayerHandle) {
	sLog.error ("CText: createLayerScript failed for '", m_text.name, "'");
    }
}

TextLayoutParams CText::currentParams () const {
    // any of the glyph effects switches the whole text to MSDF glyphs
    const bool msdf = m_msdfAssets
	&& (m_text.msdf->value->getBool () || m_text.outline->value->getBool () || m_text.blur->value->getBool ()
	    || m_text.dropShadow->value->getBool ());

    return {
	.size = std::clamp (m_text.pointSize->value->getFloat (), 1.0f, 256.0f),
	.spacing = m_text.spacing->value->getVec2 (),
	.msdf = msdf,
	.align = parseAlign (m_text.horizontalAlign->value->getString ()),
	.maxWidth = m_text.limitWidth->value->getBool () ? m_text.maxWidth->value->getFloat () : 0.0f,
	.maxRows = m_text.limitRows->value->getBool () ? m_text.maxRows->value->getInt () : 0,
	.ellipsis = m_text.limitUseEllipsis->value->getBool (),
	.blockAlign = m_text.blockAlign->value->getBool (),
	.pathGroups = this->pathMode (),
	.verticalAlign = this->pathMode () == 0                     ? 1
	    : m_text.verticalAlign->value->getString () == "top"    ? 2
	    : m_text.verticalAlign->value->getString () == "bottom" ? 0
								    : 1,
    };
}

// WE groups the glyphs for a path whenever pathdeform is on in mode 3 or 4, with or without a path object to put them
// on
int CText::pathMode () const {
    if (!this->pathDeformActive ()) {
	return 0;
    }

    const int mode = m_text.pathDeform.mode->value->getInt ();
    return mode == 3 ? 1 : mode == 4 ? 2 : 0;
}

bool CText::pathDeformActive () const { return m_text.pathDeform.enabled->value->getBool (); }

bool CText::pathRibbon () const { return this->pathDeformActive () && this->pathMode () == 0; }

const PathCurve* CText::pathDeformCurve () const {
    const auto& source = m_text.pathDeform.source;

    return source.has_value () ? this->getScene ().pathCurve (*source) : nullptr;
}

glm::vec4 CText::textBox () const {
    // WE pads the path box for a buffered text and for an opaque background
    if (m_onPath) {
	return this->pathBox (m_passLayout.buffered || m_text.opaqueBackground->value->getBool ());
    }

    return { m_result.minX, m_result.bottom, m_result.maxX, m_result.top };
}

// WE: the path's extent grown by the farthest glyph corner, then by the padding and what a distance field adds past
// that; at least 2 wide and high
glm::vec4 CText::pathBox (bool padded) const {
    const glm::vec2 padding = padded ? this->currentPadding () : glm::vec2 (0.0f);
    const float reach = m_result.pathRadius;
    const glm::vec2 grow = glm::max (glm::vec2 (0.0f), glm::vec2 (m_result.pathFieldRadius - reach) + padding);
    glm::vec4 box = m_pathBounds + glm::vec4 (-reach - grow.x, -reach - grow.y, reach + grow.x, reach + grow.y);

    box.z = std::max (box.z, box.x + 2.0f);
    box.w = std::max (box.w, box.y + 2.0f);
    return box;
}

bool CText::updatePath () {
    const auto& deform = m_text.pathDeform;
    const PathCurve* curve = m_result.valid && m_params.pathGroups != 0 ? this->pathDeformCurve () : nullptr;

    // without a path object the glyphs stay where the layout put them and the box is the text's own
    if (curve == nullptr) {
	const bool changed = m_onPath;
	m_onPath = false;
	m_placedCurve = 0;
	m_pathPlacements.clear ();
	return changed;
    }

    const PathTextSettings settings {
	.progress = deform.progress->value->getFloat (),
	.alignStart = deform.alignStart->value->getBool (),
	.alignEnd = deform.alignEnd->value->getBool (),
	.turn = deform.align->value->getBool (),
    };

    if (m_placedCurve == curve->serial () && settings == m_pathSettings) {
	return false;
    }

    m_pathSettings = settings;
    m_placedCurve = curve->serial ();

    std::vector<PathTextPlacement> placements = placePathText (*curve, m_result, m_pathSettings);
    const glm::vec4 bounds = pathBounds (*curve);
    const bool changed = !m_onPath || placements != m_pathPlacements || bounds != m_pathBounds;

    m_onPath = true;
    m_pathPlacements = std::move (placements);
    m_pathBounds = bounds;
    return changed;
}

glm::vec2 CText::measuredSize () const {
    if (!m_result.valid) {
	return { 2.0f, 2.0f };
    }

    if (m_onPath) {
	const glm::vec4 box = this->textBox ();
	return glm::ceil (glm::vec2 (box.z - box.x, box.w - box.y));
    }

    const glm::vec2 padding = m_passLayout.buffered ? this->currentPadding () : glm::vec2 (0.0f);
    return { m_result.maxX - m_result.minX + padding.x * 2.0f, m_result.top - m_result.bottom + padding.y * 2.0f };
}

glm::vec2 CText::currentPadding () const {
    const glm::vec2 padding = m_text.padding->value->getVec2 ();
    return { std::min (padding.x, 512.0f), std::min (padding.y, 512.0f) };
}

// the margins WE computes: how much of the scene the output crops off each edge (negative
// when it letterboxes), so a text anchored to an edge or corner keeps its distance to what is actually visible there
glm::vec2 CText::screenAnchorOffset () const {
    // WE skips the anchor while pathdeform is on
    if (this->pathDeformActive ()) {
	return { 0.0f, 0.0f };
    }

    const std::string& name = m_text.anchor->value->getString ();
    const auto flags = Data::Model::alignmentFlags (name);
    const auto& state = this->getScene ().getState ();

    if (!flags.has_value () || state.getViewportWidth () <= 0 || state.getViewportHeight () <= 0) {
	return { 0.0f, 0.0f };
    }

    const auto& camera = this->getScene ().getCamera ();
    const glm::vec4 margins = this->getScene ().getVisibleMargins ();
    const float overhangX = (camera.getCanvasWidth () - camera.getWidth ()) * 0.5f;
    const float overhangY = (camera.getCanvasHeight () - camera.getHeight ()) * 0.5f;
    const float left = margins.x - overhangX;
    const float right = margins.y - overhangX;
    const float bottom = margins.z - overhangY;
    const float top = margins.w - overhangY;

    const auto axis = [] (int side, float low, float high) {
	// low is the left/bottom margin, high the right/top one; y is up
	return side < 0 ? low : side > 0 ? -high : (low - high) * 0.5f;
    };

    const int sideX = (*flags & Data::Model::ImageAlignment_Right) != 0 ? 1
	: (*flags & Data::Model::ImageAlignment_Left) != 0              ? -1
									: 0;
    const int sideY = (*flags & Data::Model::ImageAlignment_Top) != 0 ? 1
	: (*flags & Data::Model::ImageAlignment_Bottom) != 0          ? -1
								      : 0;

    return { axis (sideX, left, right), axis (sideY, bottom, top) };
}

CText::PassLayout CText::currentPassLayout () const {
    const auto& debug = this->getScene ().getContext ().getApp ().getContext ().settings.render.debug;
    const bool dropShadow = m_text.dropShadow->value->getBool ();
    PassLayout layout {
	.msdf = m_params.msdf,
	.outline = m_params.msdf && m_text.outline->value->getBool (),
	.blur = m_params.msdf && m_text.blur->value->getBool (),
	.dropShadow = m_params.msdf && dropShadow,
	.background = m_text.opaqueBackground->value->getBool (),
	.color = !m_result.colorQuads.empty (),
	// the _depth materials outside orthographic scenes (renderer flag 0x400) unless depthtest is "disabled" (+1440,
	// enum table "disabled" 1 / "enabled" 0, any other string is the first entry)
	.depth = this->getScene ().getCamera ().isPerspective () && m_text.depthTest->value->getString () == "enabled",
	.blendMode = m_text.colorBlendMode->value->getInt (),
	.onPath = m_onPath,
	.pathTarget = this->pathDeformActive (),
	.ribbon = this->pathRibbon (),
    };

    // a blend mode other than 0 and 31 composites through effectpassthrough like effects do, and so does
    // fog; image flag 0x100 is never set in 2.8.42, dependency texts get 0x1010
    const bool fog = this->getScene ().hasFog ();
    layout.passthrough = (layout.blendMode != 0 && layout.blendMode != 31) || fog || m_isDependency;
    // WE needs the buffer for the path deformation modes 0..2 too: the buffer goes onto the scene as a ribbon through
    // the same composite material, with PATHDEFORMATION
    layout.passthrough = layout.passthrough || layout.ribbon;
    // buffered for visible effects or flag 0x10
    layout.buffered
	= (std::ranges::any_of (m_text.effects, [] (const auto& effect) { return effect->visible->value->getBool (); })
	   || layout.passthrough)
	&& !debug.baseOnly;

    if (layout.buffered) {
	for (const auto& effect : m_text.effects) {
	    layout.effects.push_back (effect->visible->value->getBool ());
	}
    }

    // text with effects renders into a buffer of its box plus padding on every side
    if (layout.buffered && m_result.valid && m_onPath) {
	const glm::vec4 box = this->pathBox (true);
	layout.bufferSize
	    = glm::min (glm::ivec2 (glm::ceil (glm::vec2 (box.z - box.x, box.w - box.y))), glm::ivec2 (8192));
    } else if (layout.buffered && m_result.valid) {
	const glm::vec2 padding = this->currentPadding ();

	layout.bufferSize = {
	    static_cast<int> (std::clamp (padding.x * 2.0f + (m_result.maxX - m_result.minX), 1.0f, bufferLimit ())),
	    static_cast<int> (std::clamp (padding.y * 2.0f + (m_result.top - m_result.bottom), 1.0f, bufferLimit ())),
	};
    }

    return layout;
}

void CText::relayout (const std::string& text) {
    m_params = this->currentParams ();
    m_result = m_layout.layout (text, m_params);
    m_placedCurve = 0;
    m_lastRenderedText = text;
    this->updatePath ();

    if (m_layout.takeAtlasChanged ()) {
	static_cast<TextAtlasTexture*> (m_atlas.get ())
	    ->upload (m_layout.getAtlasSize (), m_layout.getAtlasChannels (), m_layout.getAtlasPixels ().data ());
    }

    if (m_layout.takeColorAtlasChanged ()) {
	static_cast<TextAtlasTexture*> (m_colorAtlas.get ())
	    ->upload (m_layout.getColorAtlasSize (), 4, m_layout.getColorAtlasPixels ().data ());

	if (m_layout.getColorScale () > 0) {
	    static_cast<TextAtlasTexture*> (m_colorTexture.get ())
		->upload (
		    m_layout.getColorAtlasSize () * m_layout.getColorScale (), 4,
		    m_layout.getColorTexturePixels ().data ()
		);
	}
    }

    this->uploadGeometry ();
}

void CText::uploadGeometry () {
    const auto upload = [this] (const std::vector<TextGlyphQuad>& quads, GLuint positionBuffer, GLuint texcoordBuffer) {
	std::vector<GLfloat> positions;
	std::vector<GLfloat> texcoords;
	positions.reserve (quads.size () * 18);
	texcoords.reserve (quads.size () * 12);

	// two triangles per glyph, WE's index order 0 2 1 / 1 2 3 over top left, top right, bottom left, bottom right
	for (const auto& quad : quads) {
	    const auto [x0, y0, x1, y1] = std::array { quad.rect.x, quad.rect.y, quad.rect.z, quad.rect.w };
	    const auto [u0, v0, u1, v1] = std::array { quad.uv.x, quad.uv.y, quad.uv.z, quad.uv.w };
	    std::array corners { glm::vec2 (x0, y1), glm::vec2 (x0, y0), glm::vec2 (x1, y1), glm::vec2 (x1, y0) };

	    // on a path every glyph moves with its group, a hidden group collapses to a point
	    if (m_onPath && quad.group < m_pathPlacements.size ()) {
		for (auto& corner : corners) {
		    corner = pathTextVertex (
			m_result.pathGroups[quad.group], m_pathPlacements[quad.group], corner, m_result.pathLineOffset
		    );
		}
	    }

	    const auto [tl, bl, tr, br] = corners;

	    positions.insert (
		positions.end (),
		{ tl.x, tl.y, 0.0f, bl.x, bl.y, 0.0f, tr.x, tr.y, 0.0f, tr.x, tr.y, 0.0f, bl.x, bl.y, 0.0f, br.x, br.y,
		  0.0f }
	    );
	    texcoords.insert (texcoords.end (), { u0, v0, u0, v1, u1, v0, u1, v0, u0, v1, u1, v1 });
	}

	glBindBuffer (GL_ARRAY_BUFFER, positionBuffer);
	glBufferData (
	    GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (positions.size () * sizeof (GLfloat)), positions.data (),
	    GL_DYNAMIC_DRAW
	);
	glBindBuffer (GL_ARRAY_BUFFER, texcoordBuffer);
	glBufferData (
	    GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (texcoords.size () * sizeof (GLfloat)), texcoords.data (),
	    GL_DYNAMIC_DRAW
	);

	return static_cast<GLsizei> (quads.size () * 6);
    };

    m_glyphVertexCount = upload (m_result.quads, m_glyphPositions, m_glyphTexcoords);
    m_colorGlyphVertexCount = upload (m_result.colorQuads, m_colorGlyphPositions, m_colorGlyphTexcoords);

    // the opaque background covers the text box plus padding
    const glm::vec2 padding = m_onPath ? glm::vec2 (0.0f) : this->currentPadding ();
    glm::vec4 box = this->textBox ();

    // on a path WE draws it around the box's middle at the layer's size, which is the box rounded up
    if (m_onPath) {
	const glm::vec2 middle ((box.x + box.z) * 0.5f, (box.y + box.w) * 0.5f);
	const glm::vec2 half = glm::ceil (glm::vec2 (box.z - box.x, box.w - box.y)) * 0.5f;
	box = glm::vec4 (middle - half, middle + half);
    }

    const float bx0 = box.x - padding.x;
    const float by0 = box.y - padding.y;
    const float bx1 = box.z + padding.x;
    const float by1 = box.w + padding.y;
    const GLfloat background[]
	= { bx0, by1, 0.0f, bx0, by0, 0.0f, bx1, by1, 0.0f, bx1, by1, 0.0f, bx0, by0, 0.0f, bx1, by0, 0.0f };

    glBindBuffer (GL_ARRAY_BUFFER, m_backgroundPositions);
    glBufferData (GL_ARRAY_BUFFER, sizeof (background), background, GL_DYNAMIC_DRAW);

    // composite quad: centered, the buffer's truncated size
    const float hx = std::max (1.0f, static_cast<float> (m_passLayout.bufferSize.x)) * 0.5f;
    const float hy = std::max (1.0f, static_cast<float> (m_passLayout.bufferSize.y)) * 0.5f;
    const GLfloat composite[]
	= { -hx, -hy, 0.0f, -hx, hy, 0.0f, hx, -hy, 0.0f, hx, -hy, 0.0f, -hx, hy, 0.0f, hx, hy, 0.0f };

    glBindBuffer (GL_ARRAY_BUFFER, m_compositePosition);
    glBufferData (GL_ARRAY_BUFFER, sizeof (composite), composite, GL_DYNAMIC_DRAW);

    // 0.15 texel in from every edge
    const glm::vec2 inset = 0.15000001f / glm::max (glm::vec2 (m_passLayout.bufferSize), glm::vec2 (1.0f));
    const GLfloat finalTexcoords[]
	= { inset.x,        inset.y, inset.x, 1.0f - inset.y, 1.0f - inset.x, inset.y,
	    1.0f - inset.x, inset.y, inset.x, 1.0f - inset.y, 1.0f - inset.x, 1.0f - inset.y };

    glBindBuffer (GL_ARRAY_BUFFER, m_finalTexcoords);
    glBufferData (GL_ARRAY_BUFFER, sizeof (finalTexcoords), finalTexcoords, GL_DYNAMIC_DRAW);
}

// g_RenderVar0..3 of materials/fonts/font.frag in atlas pixels (32 per em), clamped like WE
void CText::updateRenderVars () {
    const bool outline = m_text.outline->value->getBool ();
    const bool blur = m_text.blur->value->getBool ();
    const bool dropShadow = m_text.dropShadow->value->getBool ();
    const float thickness = m_text.outlineThickness->value->getFloat ();
    const float outlineWidth = outline ? (thickness <= 1.0f ? 1.0f : thickness) : 0.0f;
    const float blurRadius = blur ? std::max (m_text.blurSize->value->getFloat (), 0.01f) : 0.0f;
    const float shadowRadius = dropShadow ? std::max (m_text.dropShadowSize->value->getFloat (), 0.01f) : 0.0f;
    const glm::vec2 shadowOffset = dropShadow ? m_text.dropShadowOffset->value->getVec2 () : glm::vec2 (0.0f);
    const float toAtlas = 32.0f / m_params.size * 0.24f;
    constexpr float kMaxOutlineAndBlur = 5.1000004f;

    m_renderVars[0] = {
	24.0f,
	std::min (kMaxOutlineAndBlur, toAtlas * outlineWidth),
	std::min (6.0f, toAtlas * blurRadius),
	std::min (6.0f, toAtlas * shadowRadius),
    };
    m_renderVars[1] = glm::vec4 (m_text.outlineColor->value->getVec3 (), std::min (6.0f, toAtlas * shadowOffset.x));
    m_renderVars[2] = glm::vec4 (m_text.dropShadowColor->value->getVec3 (), std::min (6.0f, toAtlas * shadowOffset.y));
    m_renderVars[3] = { m_text.dropShadowOpacity->value->getFloat (), 0.0f, 0.0f, 0.0f };

    if (m_renderVars[0].z + m_renderVars[0].y > kMaxOutlineAndBlur) {
	m_renderVars[0].y = std::max (kMaxOutlineAndBlur - m_renderVars[0].z, 0.0f);
    }
}

CPass* CText::createFontPass (const std::shared_ptr<const CFBO>& destination, const glm::mat4* mvp, bool color) {
    const Material& material = color ? *m_colorFontMaterial : *m_fontMaterial;
    auto* pass = new CPass (
	*this, std::make_shared<FBOProvider> (this), **material.passes.begin (), m_fontOverride, std::nullopt,
	std::nullopt
    );
    pass->setDestination (destination);
    pass->setInput (color ? m_colorAtlas : m_atlas);
    pass->setPosition (color ? m_colorGlyphPositions : m_glyphPositions);
    pass->setTexCoord (color ? m_colorGlyphTexcoords : m_glyphTexcoords);
    pass->setModelMatrix (&m_modelMatrix);
    pass->setViewProjectionMatrix (&m_viewProjectionMatrix);
    pass->setModelViewProjectionMatrix (mvp);
    pass->setModelViewProjectionMatrixInverse (mvp);

    if (color) {
	// the MSDF colour material samples the colours from g_Texture1 (the atlas' +48 texture)
	if (m_passLayout.msdf) {
	    pass->setTexture (1, m_colorTexture);
	}

	pass->setGeometryCallback (
	    nullptr, [this] () { DrawStats::arrays (GL_TRIANGLES, 0, m_colorGlyphVertexCount); }, nullptr
	);
    } else {
	pass->setGeometryCallback (
	    nullptr, [this] () { DrawStats::arrays (GL_TRIANGLES, 0, m_glyphVertexCount); }, nullptr
	);
    }

    for (int i = 0; i < 4; i++) {
	pass->addUniform ("g_RenderVar" + std::to_string (i), &m_renderVars[i]);
    }

    return pass;
}

// WE picks the material by atlas kind and the depth flag (params +25), colour glyphs get the rgba
// variants. False when a material can't be loaded
bool CText::loadFontMaterials () {
    const auto& project = this->getScene ().getScene ().project;
    const PassLayout& layout = m_passLayout;
    const std::string depthSuffix = layout.depth ? "_depth" : "";
    const std::string msdfSuffix = layout.msdf ? "_msdf" : "";

    try {
	m_fontMaterial
	    = MaterialParser::load (project, "materials/fonts/basefont" + msdfSuffix + depthSuffix + ".json");
	m_colorFontMaterial = layout.color
	    ? MaterialParser::load (project, "materials/fonts/basefontrgba" + msdfSuffix + depthSuffix + ".json")
	    : nullptr;
	m_backgroundMaterial = layout.background
	    ? MaterialParser::load (project, "materials/fonts/fontbackground" + depthSuffix + ".json")
	    : nullptr;
	m_clearAlphaMaterial = layout.buffered && !layout.background && !layout.pathTarget
	    ? MaterialParser::load (project, "materials/util/composelayer_clearalpha.json")
	    : nullptr;
	m_pathPassthroughMaterial = layout.buffered && layout.pathTarget
	    ? MaterialParser::load (project, "materials/util/passthrough.json")
	    : nullptr;

	if (m_pathPassthroughMaterial != nullptr) {
	    for (const auto& pass : m_pathPassthroughMaterial->passes) {
		pass->combos["UNPREMULTIPLY"] = 1;
		// its _rt_FullFrameBuffer would win over the path target as the input
		pass->textures.erase (0);
	    }
	}
	// genericimage4 for scene version 3+
	// with pathdeform on WE takes effectpassthrough_4 whatever the scene version
	m_passthroughMaterial = !layout.buffered || !layout.passthrough ? nullptr
	    : layout.pathTarget ? MaterialParser::load (project, "materials/util/effectpassthrough_4.json")
				: MaterialParser::loadPassthrough (project);
    } catch (const std::exception& e) {
	sLog.error ("CText: cannot load the font materials for ", m_text.name, ": ", e.what ());
	return false;
    }

    // in 3D scenes the composite's material gets depthtest "enabled" unless the text disables it
    if (m_passthroughMaterial != nullptr && layout.depth) {
	for (const auto& pass : m_passthroughMaterial->passes) {
	    pass->depthtest = DepthtestMode_Enabled;
	}
    }

    return true;
}

// no effects: background and glyphs go straight into the scene
void CText::buildDirectPasses () {
    const PassLayout& layout = m_passLayout;

    if (m_backgroundMaterial != nullptr) {
	auto* background = new CPass (
	    *this, std::make_shared<FBOProvider> (this), **m_backgroundMaterial->passes.begin (), std::nullopt,
	    std::nullopt, std::nullopt
	);
	background->setDestination (this->getScene ().getFBO ());
	// the flat shader samples nothing, but passes without an input are skipped
	background->setInput (m_atlas);
	background->setPosition (m_backgroundPositions);
	background->setTexCoord (m_quadTexcoords);
	background->setModelMatrix (&m_modelMatrix);
	background->setViewProjectionMatrix (&m_viewProjectionMatrix);
	background->setModelViewProjectionMatrix (&m_glyphSceneMatrix);
	background->setModelViewProjectionMatrixInverse (&m_glyphSceneMatrixInverse);
	background->addUniform ("g_Color", &m_backgroundColor);
	background->addUniform ("g_Alpha", &m_backgroundAlpha);
	background->addUniform ("g_Color4", &m_backgroundColor4);

	// colorBlendMode 31 draws the text and its background additively
	if (layout.blendMode == 31) {
	    background->setBlendingMode (BlendingMode_Additive);
	}

	m_passes.push_back (background);
    }

    auto* glyphs = this->createFontPass (this->getScene ().getFBO (), &m_glyphSceneMatrix, false);

    if (layout.blendMode == 31) {
	glyphs->setBlendingMode (BlendingMode_Additive);
    }

    m_passes.push_back (glyphs);

    // WE draws the colour glyphs' buffer after the others
    if (layout.color) {
	auto* colorGlyphs = this->createFontPass (this->getScene ().getFBO (), &m_glyphSceneMatrix, true);

	if (layout.blendMode == 31) {
	    colorGlyphs->setBlendingMode (BlendingMode_Additive);
	}

	m_passes.push_back (colorGlyphs);
    }
}

void CText::buildBufferedBase (const glm::vec2& fboSize) {
    const PassLayout& layout = m_passLayout;

    // same buffers as image layers (shared vtable slot 23): _rt_imageLayerComposite_<id>_a/_b, RGBA16F
    // in HDR, stable across box resizes
    const TextureFormat format = this->getScene ().isHDR () ? TextureFormat_RGBA16161616f : TextureFormat_ARGB8888;
    const std::string id = std::to_string (this->getId ());
    const auto sceneBuffer = [this, fboSize] (const std::string& name, const TextureFormat format) {
	auto& scene = this->getScene ();

	if (auto existing = scene.find (name); existing != nullptr && existing->getFormat () == format) {
	    existing->resize (static_cast<uint32_t> (fboSize.x), static_cast<uint32_t> (fboSize.y));
	    return existing;
	}

	return scene.create (name, format, TextureFlags_ClampUVs, 1.0f, fboSize, fboSize);
    };

    this->m_currentMainFBO = sceneBuffer ("_rt_imageLayerComposite_" + id + "_a", format);
    this->m_currentSubFBO = sceneBuffer ("_rt_imageLayerComposite_" + id + "_b", format);

    // on a path WE draws the glyphs into _rt_PathText_ with alpha over blending and copies that through passthrough
    // UNPREMULTIPLY (with the text's alpha) into the buffer, which has no background then
    if (m_pathPassthroughMaterial != nullptr) {
	const auto pathTarget = sceneBuffer ("_rt_PathText_" + id, TextureFormat_ARGB8888);

	for (const bool color : { false, true }) {
	    if (color && !layout.color) {
		continue;
	    }

	    auto* glyphs = this->createFontPass (pathTarget, &m_glyphBufferMatrix, color);
	    glyphs->setBlendingMode (BlendingMode_AlphaOver);
	    glyphs->addUniform ("g_Color4", &m_pathGlyphColor4);

	    if (color) {
		glyphs->setKeepDestination (true);
	    } else {
		glyphs->setClearColor (&m_transparent);
	    }

	    m_passes.push_back (glyphs);
	}

	auto* copy = new CPass (
	    *this, std::make_shared<FBOProvider> (this), **m_pathPassthroughMaterial->passes.begin (), std::nullopt,
	    std::nullopt, std::nullopt
	);

	// an opaque background stays under the glyphs (live WE 2.9: the same box as drawn directly)
	if (layout.background) {
	    copy->setClearColor (&m_backgroundColor4);
	    copy->setBlendingMode (BlendingMode_AlphaOver);
	}

	copy->setDestination (m_currentMainFBO);
	copy->setInput (pathTarget);
	copy->setPosition (m_passSpacePosition);
	copy->setTexCoord (m_quadTexcoords);
	copy->setModelMatrix (&m_modelMatrix);
	copy->setViewProjectionMatrix (&m_viewProjectionMatrix);
	copy->setModelViewProjectionMatrix (&m_modelViewProjectionPass);
	copy->setModelViewProjectionMatrixInverse (&m_modelViewProjectionPass);
	copy->addUniform ("g_Color4", &m_pathColor4);
	m_passes.push_back (copy);
	return;
    }

    // the buffer starts out as the opaque background, or as the scene behind the text with alpha 0
    // (composelayer_clearalpha), so the glyphs' translucent edges blend towards what they will be drawn over
    auto* base = this->createFontPass (m_currentMainFBO, &m_glyphBufferMatrix, false);

    if (layout.background) {
	base->setClearColor (&m_backgroundColor4);
    } else if (m_clearAlphaMaterial != nullptr) {
	auto* clear = new CPass (
	    *this, std::make_shared<FBOProvider> (this), **m_clearAlphaMaterial->passes.begin (), std::nullopt,
	    std::nullopt, std::nullopt
	);
	clear->setDestination (m_currentMainFBO);
	clear->setInput (this->getScene ().getFBO ());
	clear->setPosition (m_compositePosition);
	clear->setTexCoord (m_compositeTexcoords);
	clear->setModelMatrix (&m_modelMatrix);
	clear->setViewProjectionMatrix (&m_viewProjectionMatrix);
	clear->setModelViewProjectionMatrix (&m_compositeMatrix);
	clear->setModelViewProjectionMatrixInverse (&m_compositeMatrixInverse);
	// under a passthrough layer WE samples its scene copy through the layer's matrices, at the text's place in
	// the layer buffer
	clear->setFollowLayerTarget (true);
	m_passes.push_back (clear);
	base->setKeepDestination (true);
    }

    m_passes.push_back (base);

    if (layout.color) {
	auto* colorGlyphs = this->createFontPass (m_currentMainFBO, &m_glyphBufferMatrix, true);
	colorGlyphs->setKeepDestination (true);
	m_passes.push_back (colorGlyphs);
    }
}

void CText::buildEffectPasses (
    const glm::vec2& fboSize, std::shared_ptr<const TextureProvider>& asInput, Effects::CPass*& lastEffectPass,
    bool& lastWritesToTarget
) {
    for (const auto& effect : m_text.effects) {
	if (!effect->visible->value->getBool ()) {
	    continue;
	}

	const auto fboProvider = std::make_shared<FBOProvider> (this);
	EffectBuffers buffers;

	for (const auto& fbo : effect->effect->fbos) {
	    if (fbo->conditions.holds (effect->combos)) {
		buffers.emplace_back (fbo.get (), fboProvider->create (*fbo, fboSize, this->getScene ().isHDR ()));
	    }
	}

	this->registerEffectBuffers (*effect, std::move (buffers));

	bool inTargetSequence = false;
	std::shared_ptr<const TextureProvider> sequenceInput = nullptr;

	for (size_t passIndex = 0; passIndex < effect->effect->passes.size (); passIndex++) {
	    const auto& effectPass = effect->effect->passes[passIndex];

	    // command-only passes aren't supported for text, overrides go by pass index
	    if (!effectPass->material.has_value () || !effectPass->conditions.holds (effect->combos)) {
		continue;
	    }

	    const auto override = passIndex < effect->passOverrides.size ()
		? std::optional<std::reference_wrapper<const ImageEffectPassOverride>> (
		      *effect->passOverrides[passIndex]
		  )
		: std::nullopt;

	    const TextureMap binds = effectPass->activeBinds (effect->combos);

	    for (auto& matPass : effectPass->material.value ()->passes) {
		const auto target = effectPass->target.has_value ()
		    ? *effectPass->target
		    : std::optional<std::reference_wrapper<std::string>> (std::nullopt);

		auto* cpass = new CPass (*this, fboProvider, *matPass, override, binds, target);
		std::shared_ptr<const CFBO> drawTo = this->m_currentSubFBO;
		bool writesToTarget = false;

		if (target.has_value ()) {
		    std::shared_ptr<const CFBO> resolved = fboProvider->find (target->get ());

		    if (resolved == nullptr) {
			resolved = this->getScene ().find (target->get ());
		    }

		    if (resolved != nullptr) {
			if (!inTargetSequence) {
			    sequenceInput = asInput;
			    inTargetSequence = true;
			}

			drawTo = resolved;
			writesToTarget = true;
		    } else {
			sLog.error (
			    "Text pass target FBO '", target->get (), "' could not be resolved for ", m_text.name
			);
		    }
		}

		cpass->setDestination (drawTo);
		cpass->setInput (asInput);
		cpass->setPreviousInput (inTargetSequence ? sequenceInput : nullptr);
		cpass->setPosition (m_passSpacePosition);
		cpass->setTexCoord (m_quadTexcoords);
		cpass->setModelMatrix (&m_modelMatrix);
		cpass->setViewProjectionMatrix (&m_viewProjectionMatrix);
		cpass->setModelViewProjectionMatrix (&m_modelViewProjectionPass);
		cpass->setModelViewProjectionMatrixInverse (&m_modelViewProjectionPass);
		m_passes.push_back (cpass);
		this->registerEffectMaterial (*effect, passIndex, cpass);
		lastEffectPass = cpass;
		lastWritesToTarget = writesToTarget;

		asInput = drawTo;

		if (!writesToTarget) {
		    std::swap (this->m_currentMainFBO, this->m_currentSubFBO);
		    inTargetSequence = false;
		    sequenceInput = nullptr;
		}
	    }
	}
    }
}

// without flag 0x10 the last effect pass draws onto the scene, depth tested only for 3D text
void CText::redirectLastEffectPass (Effects::CPass* lastEffectPass) {
    lastEffectPass->setDestination (this->getScene ().getFBO ());
    lastEffectPass->setPosition (m_compositePosition);
    lastEffectPass->setTexCoord (m_finalTexcoords);
    lastEffectPass->setModelViewProjectionMatrix (&m_compositeMatrix);
    lastEffectPass->setModelViewProjectionMatrixInverse (&m_compositeMatrixInverse);
    lastEffectPass->setBlendingMode (BlendingMode_Translucent);
    lastEffectPass->setDepthState (
	std::make_pair (
	    m_passLayout.depth ? DepthtestMode_Enabled : DepthtestMode_Disabled, lastEffectPass->getPass ().depthwrite
	)
    );
    m_compositePassCount = 1;
}

// flag 0x10: effectpassthrough with BLENDMODE in white, translucent or additive for mode 31
void CText::addCompositePasses (const std::shared_ptr<const TextureProvider>& asInput) {
    const PassLayout& layout = m_passLayout;

    m_passthroughOverride.combos.clear ();

    if (m_passthroughMaterial != nullptr) {
	m_passthroughOverride.combos.emplace ("BLENDMODE", layout.blendMode == 31 ? 0 : layout.blendMode);
	m_passthroughOverride.combos.emplace ("FOG_COMPUTED", 1);

	if (layout.ribbon) {
	    m_passthroughOverride.combos.emplace ("PATHDEFORMATION", 1);
	}
    }

    const Material& finalMaterial = m_passthroughMaterial != nullptr ? *m_passthroughMaterial : compositeMaterial ();

    for (const auto& pass : finalMaterial.passes) {
	auto* cpass = m_passthroughMaterial != nullptr
	    ? new CPass (
		  *this, std::make_shared<FBOProvider> (this), *pass, m_passthroughOverride, std::nullopt, std::nullopt
	      )
	    : new CPass (*this, std::make_shared<FBOProvider> (this), *pass, std::nullopt, std::nullopt, std::nullopt);

	if (m_passthroughMaterial != nullptr) {
	    cpass->setBlendingMode (layout.blendMode == 31 ? BlendingMode_Additive : BlendingMode_Translucent);
	    cpass->addUniform ("g_Color4", &m_white);
	    cpass->addUniform ("g_EyePosition", &this->getScene ().getFog ().eyeLocal);
	} else if (layout.blendMode == 31) {
	    cpass->setBlendingMode (BlendingMode_Additive);
	}

	cpass->setDestination (this->getScene ().getFBO ());
	cpass->setInput (asInput);
	cpass->setPosition (m_compositePosition);
	cpass->setTexCoord (m_finalTexcoords);
	// the fog of the composite measures where the text is in the scene
	cpass->setModelMatrix (m_passthroughMaterial != nullptr ? &m_compositeModel : &m_modelMatrix);
	cpass->setViewProjectionMatrix (&m_viewProjectionMatrix);
	cpass->setModelViewProjectionMatrix (&m_compositeMatrix);
	cpass->setModelViewProjectionMatrixInverse (&m_compositeMatrixInverse);

	if (layout.ribbon && m_passthroughMaterial != nullptr) {
	    m_pathRibbon.attach (*cpass);
	}

	m_passes.push_back (cpass);
	m_compositePassCount++;
    }
}

void CText::buildPasses () {
    this->destroyPasses ();

    const PassLayout& layout = m_passLayout;

    if (!this->loadFontMaterials ()) {
	return;
    }

    m_compositePassCount = 0;

    m_fontOverride.combos.clear ();

    if (layout.outline) {
	m_fontOverride.combos.emplace ("OUTLINE_ENABLED", 1);
    }
    if (layout.blur) {
	m_fontOverride.combos.emplace ("BLUR_ENABLED", 1);
    }
    if (layout.dropShadow) {
	m_fontOverride.combos.emplace ("DROP_SHADOW_ENABLED", 1);
    }

    if (!layout.buffered) {
	this->buildDirectPasses ();
	return;
    }

    if (layout.bufferSize.x <= 0 || layout.bufferSize.y <= 0) {
	return;
    }

    const glm::vec2 fboSize = { static_cast<float> (layout.bufferSize.x), static_cast<float> (layout.bufferSize.y) };

    this->buildBufferedBase (fboSize);

    std::shared_ptr<const TextureProvider> asInput = m_currentMainFBO;
    CPass* lastEffectPass = nullptr;
    bool lastWritesToTarget = false;

    this->buildEffectPasses (fboSize, asInput, lastEffectPass, lastWritesToTarget);

    if (m_passthroughMaterial == nullptr && lastEffectPass != nullptr && !lastWritesToTarget) {
	this->redirectLastEffectPass (lastEffectPass);
	return;
    }

    this->addCompositePasses (asInput);
}

void CText::render () {
    if (!m_initialized) {
	return;
    }
    const auto visibility = this->getScene ().visibilityOverride (*this);
    const bool visible = visibility.value_or (m_text.visible->value->getBool ());

    // like images, a hidden text other layers depend on still fills its buffer, only the composite is left out
    if (!visible && (visibility.has_value () || !m_isDependency)) {
	return;
    }

    std::string renderedText;
    if (m_layerHandle != Scripting::kInvalidLayerHandle) {
	auto& se = this->getScene ().getScriptEngine ();
	se.tickLayer (
	    m_layerHandle, this->getScene ().getSceneSeconds (),
	    static_cast<double> (this->getScene ().getDeltaTime ()), static_cast<double> (this->getScene ().getFps ())
	);
	// a script in the middle of the drawing
	this->getScene ().forgetLightCookie ();
	const std::string current = se.layerText (m_layerHandle);
	renderedText = current.empty () ? std::string (" ") : current;
    } else {
	const std::string current = m_text.text->value->getString ();
	renderedText = current.empty () ? std::string (" ") : current;
    }

    const std::string& requestedFont = m_font.getString ().empty () ? m_text.font : m_font.getString ();
    bool fontChanged = false;
    if (requestedFont != m_loadedFont) {
	m_loadedFont = requestedFont;
	fontChanged = true;

	if (!loadFont ()) {
	    return;
	}
    }

    if (!m_layout.hasFont ()) {
	return;
    }

    if (fontChanged || renderedText != m_lastRenderedText || this->currentParams () != m_params) {
	this->relayout (renderedText);
    } else if (this->updatePath ()) {
	this->uploadGeometry ();
    }

    const PassLayout passLayout = this->currentPassLayout ();
    if (passLayout != m_passLayout) {
	m_passLayout = passLayout;
	this->uploadGeometry ();

	// a script or a user property can turn on an effect that does not work, that must not end the wallpaper
	try {
	    this->buildPasses ();
	} catch (const std::exception& e) {
	    sLog.error ("Cannot draw text ", m_text.name, " (", this->getId (), "): ", e.what ());
	    this->destroyPasses ();
	}
    }

    if (!m_result.valid || m_passes.empty ()) {
	return;
    }

    this->updateRenderVars ();

    const float alpha = m_text.alpha->value->getFloat ();
    m_pathGlyphColor4 = glm::vec4 (this->getColor (), 1.0f);
    m_pathColor4 = glm::vec4 (1.0f, 1.0f, 1.0f, alpha);
    // backgroundbrightness only counts in WE's HDR scene rendering
    m_backgroundColor = m_text.backgroundColor->value->getVec3 ()
	* (this->getScene ().isHDR () ? m_text.backgroundBrightness->value->getFloat () : 1.0f);
    m_backgroundAlpha = alpha;
    m_backgroundColor4 = glm::vec4 (m_backgroundColor, alpha);

    // live WE 2.9 draws nothing of a text laid out for a path (modes 3 and 4) that has no path object to follow
    if (m_params.pathGroups != 0 && !m_onPath) {
	return;
    }

    this->updateTransform ();
    this->updatePathRibbon ();

    glColorMask (true, true, true, true);
    glDisable (GL_DEPTH_TEST);

#if !NDEBUG
    std::string str = "Text " + this->getObject ().name + " (" + std::to_string (this->getId ()) + ")";
    glPushDebugGroup (GL_DEBUG_SOURCE_APPLICATION, 0, -1, str.c_str ());
#endif

    const size_t passCount
	= visible ? m_passes.size () : m_passes.size () - std::min (m_passes.size (), m_compositePassCount);

    // no alpha writes into the scene target
    for (size_t i = 0; i < passCount; i++) {
	glColorMask (true, true, true, m_passes[i]->getDestination () != this->getScene ().getFBO ());
	m_passes[i]->render ();
    }

    glColorMask (true, true, true, true);

#if !NDEBUG
    glPopDebugGroup ();
#endif
}

glm::vec2 CText::alignmentAnchor () const {
    // on a path the world matrix moves to the middle of the box instead, the glyphs keep the path's coordinates
    if (m_onPath) {
	const glm::vec4 box = this->textBox ();
	return { (box.x + box.z) * 0.5f, (box.y + box.w) * 0.5f };
    }

    // the box is centered on the object, then moved by an anchor offset from the alignment
    // (y up): left/right put that edge on the origin, top puts the first line's ascender there, bottom the last
    // line's descender, center the middle between the first ascender and the last baseline
    const float boxWidth = m_result.maxX - m_result.minX;
    const float boxHeight = m_result.top - m_result.bottom;
    const float boxCenter = m_result.top - boxHeight * 0.5f;
    const float extraLines = static_cast<float> (m_result.lines - 1) * m_result.pitch;
    glm::vec2 anchor (0.0f);

    if (m_params.align == TextAlign::Left) {
	anchor.x = boxWidth * 0.5f;
    } else if (m_params.align == TextAlign::Right) {
	anchor.x = -boxWidth * 0.5f;
    }

    const std::string& verticalAlign = m_text.verticalAlign->value->getString ();

    if (verticalAlign == "bottom") {
	anchor.y = boxCenter - (m_result.descender - extraLines);
    } else if (verticalAlign == "top") {
	anchor.y = boxCenter - m_result.ascender;
    } else {
	anchor.y = boxCenter - (m_result.ascender - extraLines) * 0.5f;
    }

    return anchor;
}

glm::mat4 CText::worldMatrix () const {
    const glm::mat4 world = this->pathDeformActive () ? getScene ().bentWorldMatrix (m_text, m_text.pathDeform)
						      : getScene ().objectWorldMatrix (m_text);

    // a ribbon has no alignment
    return this->pathRibbon () ? world : glm::translate (world, glm::vec3 (this->alignmentAnchor (), 0.0f));
}

void CText::updateTransform () {
    const glm::vec3 scale = m_text.scale->value->getVec3 ();

    // the text's world matrix is the object's full one (parents, all three angles) moved by the
    // alignment anchor in its own scaled and rotated space. The screen anchor goes on the matrix stack in front of it,
    // in scene units
    const glm::vec2 screenAnchor = this->screenAnchorOffset ();
    const glm::mat4 world = glm::translate (glm::mat4 (1.0f), glm::vec3 (screenAnchor, 0.0f)) * this->worldMatrix ();
    const glm::vec4 box = this->textBox ();
    const float boxWidth = box.z - box.x;
    const float boxHeight = box.w - box.y;

    const auto& camera = getScene ().getCamera ();
    // layout space is y up, first baseline at 0; WE centers the box: x - w/2 - min(minX, 0), y + h/2 - top
    const glm::vec3 center = m_onPath
	? glm::vec3 (-this->alignmentAnchor (), 0.0f)
	: glm::vec3 (-boxWidth * 0.5f - std::min (m_result.minX, 0.0f), boxHeight * 0.5f - m_result.top, 0.0f);
    const glm::mat4 flipY = glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f));

    // 3D scenes: the world matrix goes through the scene camera like models and image layers,
    // "perspective" texts through the perspective layer camera. WE's camera parallax only exists in orthographic scenes
    if (camera.isPerspective ()) {
	const glm::mat4 viewProjection = m_text.perspective->value->getBool ()
	    ? camera.getPerspectiveLayerViewProjection ()
	    : getScene ().getWorldViewProjection ();

	m_glyphSceneMatrix = viewProjection * glm::translate (world, center);
	m_glyphSceneMatrixInverse = glm::inverse (m_glyphSceneMatrix);
	m_compositeModel = world * flipY;
	m_compositeMatrix = viewProjection * m_compositeModel;
	m_compositeMatrixInverse = glm::inverse (m_compositeMatrix);
	this->updateBufferMatrix ();
	return;
    }

    // WE's world is y up from the bottom left, this space is centered and y down; the layout below is y up too
    const float scene_w = camera.getWidth ();
    const float scene_h = camera.getHeight ();
    glm::mat4 model
	= flipY * glm::translate (glm::mat4 (1.0f), glm::vec3 (-scene_w * 0.5f, -scene_h * 0.5f, 0.0f)) * world * flipY;

    // like CImage's parallax, WE moves the view so the offset lands outside the text's rotation and scale;
    // disableparallax is already folded in
    if (this->getScene ().getScene ().camera.parallax.enabled->value->getBool ()) {
	glm::vec2 parallaxOffset = this->getScene ().getParallaxOffset (m_text);

	// same clamp as CImage, or the text drifts away from a same-depth image behind it
	if (this->getScene ().getContext ().getApp ().getContext ().settings.mouse.clampParallaxToImageSize) {
	    const float scaledHalfWidth = boxWidth * 0.5f * scale.x;
	    const float scaledHalfHeight = boxHeight * 0.5f * scale.y;
	    const float baseX = model[3].x;
	    const float baseY = model[3].y;
	    const glm::vec4 visible = getScene ().getVisibleCanvasRegion ();
	    parallaxOffset.x = clampParallaxAxis (
		parallaxOffset.x, baseX - scaledHalfWidth, baseX + scaledHalfWidth, visible.x, visible.y
	    );
	    parallaxOffset.y = clampParallaxAxis (
		parallaxOffset.y, baseY - scaledHalfHeight, baseY + scaledHalfHeight, visible.z, visible.w
	    );
	}

	model = glm::translate (glm::mat4 (1.0f), glm::vec3 (parallaxOffset, 0.0f)) * model;
    }

    // "perspective" text gets the perspective layer camera
    const glm::mat4 viewProjection = m_text.perspective->value->getBool ()
	? camera.getPerspectiveLayerViewProjection ()
	: camera.getProjection () * camera.getLookAt ();

    m_glyphSceneMatrix = viewProjection * glm::translate (glm::scale (model, glm::vec3 (1.0f, -1.0f, 1.0f)), center);
    m_glyphSceneMatrixInverse = glm::inverse (m_glyphSceneMatrix);
    m_compositeMatrix = viewProjection * model;
    m_compositeModel = model;
    m_compositeMatrixInverse = glm::inverse (m_compositeMatrix);
    this->updateBufferMatrix ();
}

// path deformation modes 0..2: the buffer goes onto the scene as a ribbon along the path in the text's own space, a
// width or length of 0 takes the buffer's size; nothing is drawn without a path object
void CText::updatePathRibbon () {
    if (!m_passLayout.ribbon) {
	return;
    }

    const auto& deform = m_text.pathDeform;
    const PathCurve* curve = this->pathDeformCurve ();
    const Camera& camera = this->getScene ().getCamera ();
    const glm::mat4 flipY = glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f));
    const auto settings = pathRibbonSettings (deform, camera, [this] { return this->worldMatrix (); });

    m_pathRibbon.mvp = m_compositeMatrix * flipY;
    m_pathRibbon.model = this->worldMatrix ();
    m_pathRibbon.uvScale = glm::vec2 (1.0f);
    m_pathRibbon.update (curve, settings, glm::vec2 (m_passLayout.bufferSize));
}

void CText::updateBufferMatrix () {
    if (m_passLayout.buffered) {
	// inside the buffer the box starts at the padding, its top on the buffer's first row like any
	// layer buffer (what dependent layers and orientation dependent effects sample)
	const glm::vec2 padding = this->currentPadding ();
	const glm::vec2 size = m_passLayout.bufferSize;

	// what does not fit is cut off at both ends, the middle stays where it belongs
	const glm::vec2 wanted
	    = padding * 2.0f + glm::vec2 (m_result.maxX - m_result.minX, m_result.top - m_result.bottom);
	const glm::vec2 cut = glm::max (wanted - bufferLimit (), glm::vec2 (0.0f)) * 0.5f;

	// on a path WE puts the box's middle on the buffer's
	const glm::vec3 offset = m_onPath
	    ? glm::vec3 (size * 0.5f - this->alignmentAnchor (), 0.0f)
	    : glm::vec3 (padding.x - std::min (m_result.minX, 0.0f) - cut.x, padding.y - m_result.bottom - cut.y, 0.0f);

	m_glyphBufferMatrix
	    = glm::translate (DepthRange::toClip (glm::ortho<float> (0.0f, size.x, size.y, 0.0f)), offset);
    }
}

// WE's hit box in the text's own space (size +752): the layout box, plus the padding on every side when the text
// goes through its buffer
glm::vec2 CText::hitBoxHalf () const {
    if (m_onPath) {
	return this->measuredSize () * 0.5f;
    }

    const glm::vec2 half = { (m_result.maxX - m_result.minX) * 0.5f, (m_result.top - m_result.bottom) * 0.5f };

    return m_passLayout.buffered ? half + this->currentPadding () : half;
}

bool CText::hitTest (const glm::vec2& ndc) {
    if (!m_result.valid) {
	return false;
    }

    this->updateTransform ();

    if (m_passLayout.ribbon) {
	this->updatePathRibbon ();
	return m_pathRibbon.pick (ndc).has_value ();
    }

    return Wallpapers::CScene::quadContainsPoint (m_compositeMatrix, this->hitBoxHalf (), ndc);
}

glm::vec2 CText::cursorLocalPosition (const glm::vec2& ndc) {
    if (!m_result.valid) {
	return glm::vec2 (0.0f);
    }

    this->updateTransform ();

    if (m_passLayout.ribbon) {
	this->updatePathRibbon ();
	return m_pathRibbon.pick (ndc).value_or (glm::vec2 (0.0f)) * glm::vec2 (m_passLayout.bufferSize);
    }

    const auto point = Wallpapers::CScene::quadPlanePoint (m_compositeMatrix, ndc);

    return point.has_value () ? point.value () + this->hitBoxHalf () : glm::vec2 (0.0f);
}

const float& CText::getBrightness () const {
    static constexpr float kUnitBrightness = 1.0f;
    return kUnitBrightness;
}

const float& CText::getUserAlpha () const { return this->getAlpha (); }

const float& CText::getAlpha () const { return m_text.alpha->value->getFloat (); }

const glm::vec3& CText::getColor () const {
    // brightness only scales the color in HDR scene rendering (renderer flag 0x2000)
    m_colorCache
	= m_text.color->value->getVec3 () * (this->getScene ().isHDR () ? m_text.brightness->value->getFloat () : 1.0f);
    return m_colorCache;
}

const glm::vec4& CText::getColor4 () const {
    m_color4Cache = glm::vec4 (this->getColor (), m_text.alpha->value->getFloat ());
    return m_color4Cache;
}

const glm::vec3& CText::getCompositeColor () const { return m_text.color->value->getVec3 (); }
