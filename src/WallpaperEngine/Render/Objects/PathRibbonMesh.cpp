#include "PathRibbonMesh.h"

#include <glm/gtc/matrix_transform.hpp>

#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Render/Camera.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/Objects/Effects/CPass.h"

using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Render::Objects;

PathRibbonSettings WallpaperEngine::Render::Objects::pathRibbonSettings (
    const Data::Model::PathDeformData& deform, const Camera& camera, const std::function<glm::mat4 ()>& world
) {
    const bool facing = deform.orientation->value->getInt () == 1 && !camera.isOrthogonal ();

    return { .mode = deform.mode->value->getInt (),
	     .progress = deform.progress->value->getFloat (),
	     .alignStart = deform.alignStart->value->getBool (),
	     .alignEnd = deform.alignEnd->value->getBool (),
	     .width = deform.width->value->getFloat (),
	     .length = deform.length->value->getFloat (),
	     .feather = deform.feather->value->getFloat (),
	     .facing = facing ? std::optional (PathRibbonFacing { world (), camera.getEye () }) : std::nullopt };
}

PathRibbonMesh::~PathRibbonMesh () {
    glDeleteBuffers (1, &this->m_vertices);
    glDeleteBuffers (1, &this->m_indices);
}

void PathRibbonMesh::update (const PathCurve* curve, const PathRibbonSettings& settings, const glm::vec2& size) {
    if (curve == nullptr) {
	this->m_count = 0;
	this->m_ribbon = {};
	this->m_builtFor = 0;
	this->m_builtWith.reset ();
	return;
    }

    if (this->m_builtFor == curve->serial () && this->m_builtWith == settings && this->m_builtSize == size) {
	return;
    }

    this->m_ribbon = buildPathRibbon (*curve, settings, size);
    const PathRibbon& ribbon = this->m_ribbon;
    this->m_builtFor = curve->serial ();
    this->m_builtWith = settings;
    this->m_builtSize = size;
    this->reveal = ribbon.reveal;
    this->m_count = static_cast<GLsizei> (ribbon.indices.size ());

    if (this->m_vertices == GL_NONE) {
	glGenBuffers (1, &this->m_vertices);
	glGenBuffers (1, &this->m_indices);
    }

    glBindBuffer (GL_ARRAY_BUFFER, this->m_vertices);
    glBufferData (
	GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (ribbon.vertices.size () * sizeof (PathRibbonVertex)),
	ribbon.vertices.data (), GL_DYNAMIC_DRAW
    );
    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_indices);
    glBufferData (
	GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr> (ribbon.indices.size () * sizeof (uint32_t)),
	ribbon.indices.data (), GL_DYNAMIC_DRAW
    );
}

std::optional<glm::vec2> PathRibbonMesh::pick (const glm::vec2& ndc) const {
    return this->m_ribbon.pick (this->mvp, ndc);
}

void PathRibbonMesh::attach (Effects::CPass& pass, const bool overBuffer) {
    pass.setModelMatrix (&this->model);
    pass.setModelViewProjectionMatrix (&this->mvp);
    pass.addUniform ("g_PathDeformationUVScale", overBuffer ? &this->m_bufferScale : &this->uvScale);
    pass.addUniform ("g_PathDeformationReveal", &this->reveal);
    this->setGeometry (pass);
}

void PathRibbonMesh::attachPrelight (Effects::CPass& pass) {
    // the shader puts every vertex at its texture coordinate
    this->m_flatProjection = DepthRange::toClip (glm::ortho (0.0f, 1.0f, 0.0f, 1.0f));

    pass.setModelViewProjectionMatrix (&this->m_flatProjection);
    pass.addUniform ("g_PathDeformationUVScale", &this->uvScale);
    this->setGeometry (pass);
}

void PathRibbonMesh::setGeometry (Effects::CPass& pass) {
    Effects::CPass* target = &pass;

    pass.setGeometryCallback (
	[this, target] () {
	    if (this->m_vertices == GL_NONE) {
		return;
	    }

	    const GLuint program = target->getProgramID ();
	    const auto attribute = [&] (const char* name, GLint components, size_t offset) {
		const GLint location = glGetAttribLocation (program, name);

		if (location < 0) {
		    return;
		}

		glEnableVertexAttribArray (location);
		glVertexAttribPointer (
		    location, components, GL_FLOAT, GL_FALSE, sizeof (PathRibbonVertex),
		    reinterpret_cast<const void*> (offset)
		);
	    };

	    glBindBuffer (GL_ARRAY_BUFFER, this->m_vertices);
	    attribute ("a_Position", 3, offsetof (PathRibbonVertex, position));
	    attribute ("a_Normal", 3, offsetof (PathRibbonVertex, normal));
	    attribute ("a_Tangent4", 4, offsetof (PathRibbonVertex, tangent));
	    attribute ("a_TexCoord", 2, offsetof (PathRibbonVertex, texCoord));
	    attribute ("a_TexCoordC1", 2, offsetof (PathRibbonVertex, pathDistance));
	    glDisable (GL_CULL_FACE);
	},
	[this] () {
	    if (this->m_count == 0) {
		return;
	    }

	    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_indices);
	    DrawStats::elements (GL_TRIANGLES, this->m_count, GL_UNSIGNED_INT, nullptr);
	},
	[target] () {
	    const GLuint program = target->getProgramID ();

	    for (const char* name : { "a_Position", "a_Normal", "a_Tangent4", "a_TexCoord", "a_TexCoordC1" }) {
		if (const GLint location = glGetAttribLocation (program, name); location >= 0) {
		    glDisableVertexAttribArray (location);
		}
	    }
	}
    );
}
