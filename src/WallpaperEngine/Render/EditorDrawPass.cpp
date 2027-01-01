#include "EditorDrawPass.h"

#include <cstddef>
#include <optional>

#include <glm/gtc/type_ptr.hpp>

#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/Helpers/ShaderCompile.h"
#include "WallpaperEngine/Render/Objects/CRenderable.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"

using namespace WallpaperEngine::Render;

namespace {
const char* kVertex = R"(#version 330
layout (location = 0) in vec4 a_Clip;
layout (location = 1) in vec4 a_Color;
layout (location = 2) in vec3 a_World;
layout (location = 3) in vec3 a_Normal;
out vec4 v_Color;
out vec3 v_World;
out vec3 v_Normal;

void main () {
    v_Color = a_Color;
    v_World = a_World;
    v_Normal = a_Normal;
    gl_Position = a_Clip;
}
)";

const char* kFragment = R"(#version 330
in vec4 v_Color;
in vec3 v_World;
in vec3 v_Normal;
uniform vec3 u_Ambient;
uniform vec3 u_Skylight;
uniform vec3 u_LightPosition[4];
uniform vec4 u_LightColorRadius[4];
out vec4 o_Color;

void main () {
    vec3 light = vec3 (1.0);

    if (dot (v_Normal, v_Normal) > 0.0) {
	vec3 normal = normalize (v_Normal);

	light = mix (u_Skylight, u_Ambient, normal.y * 0.5 + 0.5);

	for (int i = 0; i < 4; i++) {
	    vec3 delta = u_LightPosition[i] - v_World;
	    float away = max (length (delta), 0.0001);
	    float fade = clamp (1.0 - away / max (u_LightColorRadius[i].w, 0.0001), 0.0, 1.0);

	    light += u_LightColorRadius[i].rgb * clamp (dot (delta / away, normal), 0.0, 1.0) * fade * fade;
	}
    }

    o_Color = vec4 (v_Color.rgb * light, v_Color.a);
}
)";

const Data::Model::Object& noObject () {
    static const Data::Model::Object object { Data::Model::ObjectData {} };

    return object;
}
}

/** the shaded shapes, with WE's own material: a lit mesh in the scene's lights */
class EditorDrawPass::Lit final : public Objects::CRenderable {
public:
    Lit (Wallpapers::CScene& scene, Data::Model::MaterialUniquePtr material, const GLuint buffer) :
	CObject (scene, noObject ()), CRenderable (scene, noObject (), *material), m_own (std::move (material)) {
	this->detectTexture ();
	CRenderable::setup ();

	this->m_pass = std::make_unique<Objects::Effects::CPass> (
	    *this, std::make_shared<FBOProvider> (this), *this->m_own->passes.front (), std::nullopt, std::nullopt,
	    std::nullopt
	);
	this->m_pass->setDestination (scene.getFBO ());
	this->m_pass->setInput (this->getTexture ());
	this->m_pass->setModelMatrix (&this->m_model);
	this->m_pass->setViewProjectionMatrix (&this->m_viewProjection);
	this->m_pass->setModelViewProjectionMatrix (&this->m_viewProjection);
	this->m_pass->setModelViewProjectionMatrixInverse (&this->m_inverse);
	this->m_pass->addUniform ("g_NormalModelMatrix", &this->m_normal);
	this->m_pass->addUniform ("g_EyePosition", &this->m_eye);

	glGenVertexArrays (1, &this->m_vao);
	glBindVertexArray (this->m_vao);
	glBindBuffer (GL_ARRAY_BUFFER, buffer);

	for (const auto& [name, offset] : { std::pair { "a_Position", offsetof (EditorDrawing::Vertex, world) },
					    std::pair { "a_Normal", offsetof (EditorDrawing::Vertex, normal) } }) {
	    if (const GLint at = glGetAttribLocation (this->m_pass->getProgramID (), name); at >= 0) {
		glEnableVertexAttribArray (at);
		glVertexAttribPointer (
		    at, 3, GL_FLOAT, GL_FALSE, sizeof (EditorDrawing::Vertex), reinterpret_cast<const void*> (offset)
		);
	    }
	}

	this->m_pass->setGeometryCallback (
	    [this] { glBindVertexArray (this->m_vao); },
	    [this] {
		// the shapes leave their far sides out themselves
		glDisable (GL_CULL_FACE);
		glDrawArrays (GL_TRIANGLES, this->m_first, this->m_count);
	    },
	    [] { }
	);
    }

    ~Lit () override { glDeleteVertexArrays (1, &this->m_vao); }

    [[nodiscard]] bool usable () const { return this->m_pass->getProgramID () != GL_NONE; }

    void draw (const EditorDrawing::View& view, const std::vector<EditorDrawing::Vertex>& vertices) {
	this->m_viewProjection = view.viewProjection;
	this->m_inverse = glm::inverse (view.viewProjection);
	this->m_eye = view.perspective ? view.eye : this->getScene ().getFog ().eyeWorld;

	for (size_t first = 0; first < vertices.size ();) {
	    size_t last = first;

	    while (last < vertices.size () && vertices[last].color == vertices[first].color) {
		last++;
	    }

	    const glm::vec4 color = vertices[first].color;

	    if (auto* tint = this->m_pass->getScriptConstant ("color")) {
		tint->update (glm::vec3 (color), Data::Model::DynamicValue::UpdateSource::Script);
	    }

	    if (auto* alpha = this->m_pass->getScriptConstant ("alpha")) {
		alpha->update (color.a, Data::Model::DynamicValue::UpdateSource::Script);
	    }

	    this->m_first = static_cast<GLint> (first);
	    this->m_count = static_cast<GLsizei> (last - first);
	    this->m_pass->render ();
	    first = last;
	}
    }

    [[nodiscard]] const float& getBrightness () const override { return this->m_one; }
    [[nodiscard]] const float& getUserAlpha () const override { return this->m_one; }
    [[nodiscard]] const float& getAlpha () const override { return this->m_one; }
    [[nodiscard]] const glm::vec3& getColor () const override { return this->m_white; }
    [[nodiscard]] const glm::vec4& getColor4 () const override { return this->m_white4; }
    [[nodiscard]] const glm::vec3& getCompositeColor () const override { return this->m_white; } //-V524
    [[nodiscard]] bool isModel () const override { return true; }

private:
    Data::Model::MaterialUniquePtr m_own;
    std::unique_ptr<Objects::Effects::CPass> m_pass;
    GLuint m_vao = GL_NONE;
    GLint m_first = 0;
    GLsizei m_count = 0;
    glm::mat4 m_model { 1.0f };
    glm::mat3 m_normal { 1.0f };
    glm::mat4 m_viewProjection { 1.0f };
    glm::mat4 m_inverse { 1.0f };
    glm::vec3 m_eye { 0.0f };
    float m_one = 1.0f;
    glm::vec3 m_white { 1.0f };
    glm::vec4 m_white4 { 1.0f };
};

EditorDrawPass::EditorDrawPass (Wallpapers::CScene& scene) : m_scene (scene) { }

EditorDrawPass::~EditorDrawPass () {
    if (this->m_program != GL_NONE) {
	glDeleteProgram (this->m_program);
	glDeleteVertexArrays (1, &this->m_vao);
	glDeleteBuffers (1, &this->m_buffer);
    }
}

EditorDrawing::View EditorDrawPass::view (const glm::vec2 size) const {
    const auto& camera = this->m_scene.getCamera ();
    EditorDrawing::View view { .viewProjection = this->m_scene.getWorldViewProjection (), .viewport = size };

    if (camera.isPerspective ()) {
	const glm::mat4 world = glm::inverse (camera.getView ());

	view.eye = camera.getEye ();
	view.forward = -glm::normalize (glm::vec3 (world[2]));
	view.up = glm::normalize (glm::vec3 (world[1]));
	view.perspective = true;
    }

    return view;
}

bool EditorDrawPass::prepare () {
    if (this->m_failed || this->m_program != GL_NONE) {
	return !this->m_failed;
    }

    this->m_program = Helpers::linkLogged (kVertex, kFragment, "editorDraw shader");

    if (this->m_program == GL_NONE) {
	this->m_failed = true;

	return false;
    }

    glGenVertexArrays (1, &this->m_vao);
    glGenBuffers (1, &this->m_buffer);
    glBindVertexArray (this->m_vao);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_buffer);

    using Vertex = EditorDrawing::Vertex;

    for (const auto& [index, components, offset] :
	 { std::tuple { 0, 4, offsetof (Vertex, clip) }, std::tuple { 1, 4, offsetof (Vertex, color) },
	   std::tuple { 2, 3, offsetof (Vertex, world) }, std::tuple { 3, 3, offsetof (Vertex, normal) } }) {
	glEnableVertexAttribArray (index);
	glVertexAttribPointer (
	    index, components, GL_FLOAT, GL_FALSE, sizeof (Vertex), reinterpret_cast<const void*> (offset)
	);
    }

    return true;
}

EditorDrawPass::Lit* EditorDrawPass::lit (const bool depthTest) {
    auto& made = this->m_lit[depthTest ? 1 : 0];

    if (!made.has_value ()) {
	const auto& project = this->m_scene.getScene ().project;
	const std::string file
	    = depthTest ? "materials/editor/scriptshaded.json" : "materials/editor/scriptshadedoverlay.json";

	made.emplace ();

	// assets from before 2.9 have none, the plain lights do then
	try {
	    static_cast<void> (project.assetLocator->readString (file));

	    auto shapes = std::make_unique<Lit> (
		this->m_scene, Data::Parsers::MaterialParser::load (project, file), this->m_buffer
	    );

	    if (shapes->usable ()) {
		*made = std::move (shapes);
	    }
	} catch (const std::exception& e) {
	    sLog.out ("editorDraw shapes are lit by the plain lights only: ", e.what ());
	}
    }

    return made->get ();
}

void EditorDrawPass::draw (
    const std::vector<EditorDrawing::Vertex>& vertices, const GLenum mode, const bool depthTest, const bool depthWrite,
    const bool blend
) {
    const auto& colors = this->m_scene.getScene ().colors;
    const auto at = [this] (const char* name) { return glGetUniformLocation (this->m_program, name); };

    glBindVertexArray (this->m_vao);
    glUseProgram (this->m_program);
    glUniform3fv (at ("u_Ambient"), 1, glm::value_ptr (colors.ambient->value->getVec3 ()));
    glUniform3fv (at ("u_Skylight"), 1, glm::value_ptr (colors.skylight->value->getVec3 ()));
    glUniform3fv (at ("u_LightPosition"), 4, glm::value_ptr (this->m_scene.getLightsPosition ()[0]));
    glUniform4fv (at ("u_LightColorRadius"), 4, glm::value_ptr (this->m_scene.getLightsColorRadius ()[0]));

    glDisable (GL_CULL_FACE);
    (blend ? glEnable : glDisable) (GL_BLEND);
    glBlendEquation (GL_FUNC_ADD);
    glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    (depthTest ? glEnable : glDisable) (GL_DEPTH_TEST);
    glDepthFunc (DepthRange::depthFunc (GL_LEQUAL));
    glDepthMask (depthWrite ? GL_TRUE : GL_FALSE);
    glDrawArrays (mode, 0, static_cast<GLsizei> (vertices.size ()));
}

void EditorDrawPass::upload (const std::vector<EditorDrawing::Vertex>& vertices) const {
    glBindBuffer (GL_ARRAY_BUFFER, this->m_buffer);
    glBufferData (
	GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (vertices.size () * sizeof (EditorDrawing::Vertex)), vertices.data (),
	GL_STREAM_DRAW
    );
}

namespace {
class KeepState {
public:
    KeepState () {
	glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &this->m_array);
	glGetIntegerv (GL_CURRENT_PROGRAM, &this->m_program);
    }
    ~KeepState () {
	glDisable (GL_DEPTH_TEST);
	glDepthFunc (GL_LESS);
	glDepthMask (GL_TRUE);
	glDisable (GL_BLEND);
	glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glBindBuffer (GL_ARRAY_BUFFER, GL_NONE);
	glUseProgram (static_cast<GLuint> (this->m_program));
	glBindVertexArray (static_cast<GLuint> (this->m_array));
    }
    KeepState (const KeepState&) = delete;
    KeepState& operator= (const KeepState&) = delete;

private:
    GLint m_array = 0;
    GLint m_program = 0;
};
}

void EditorDrawPass::renderFloor (const glm::vec2 size) {
    if (!this->m_scene.getCamera ().isPerspective ()) {
	return;
    }

    const KeepState state;

    if (!this->prepare ()) {
	return;
    }

    const EditorDrawing::View now = this->view (size);
    const glm::vec3 background = this->m_scene.getScene ().colors.clear->value->getVec3 ();
    const auto grid = EditorDrawing::floorGrid (now, background);
    const auto axes = EditorDrawing::floorAxes (now, background);

    this->upload (grid);
    this->draw (grid, GL_LINES, true, true, false);
    this->upload (axes);
    this->draw (axes, GL_LINES, false, false, true);
}

void EditorDrawPass::render (const glm::vec2 size) {
    const EditorDrawing::View now = this->view (size);

    this->m_drawing.beginFrame (now);
    this->m_scene.getScriptEngine ().editorDraw (this->m_drawing);

    if (this->m_drawing.empty ()) {
	return;
    }

    const KeepState state;

    if (!this->prepare ()) {
	return;
    }

    for (const bool depthTest : { true, false }) {
	for (int group = 0; group < EditorDrawing::GroupCount; group++) {
	    const auto& vertices = this->m_drawing.vertices (static_cast<EditorDrawing::Group> (group), depthTest);

	    if (vertices.empty ()) {
		continue;
	    }

	    auto* shapes = group == EditorDrawing::Shaded ? this->lit (depthTest) : nullptr;

	    this->upload (vertices);

	    if (shapes != nullptr) {
		shapes->draw (now, vertices);

		continue;
	    }

	    this->draw (
		vertices, group == EditorDrawing::Wires ? GL_LINES : GL_TRIANGLES, depthTest,
		depthTest && group != EditorDrawing::Wires, true
	    );
	}
    }
}
