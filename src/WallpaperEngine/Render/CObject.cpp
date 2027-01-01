#include "CObject.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Render::Wallpapers;

CObject::CObject (Wallpapers::CScene& scene, const Object& object) :
    Helpers::ContextAware (&scene), m_scene (scene), m_object (object), m_name (object.name), m_scriptId (object.id) { }

void CObject::setup () { }
void CObject::render () { }
void CObject::updateTextures () const { }
void CObject::idleVideoTextures () const { }

Wallpapers::CScene& CObject::getScene () const { return this->m_scene; }

const AssetLocator& CObject::getAssetLocator () const { return this->getScene ().getAssetLocator (); }

int CObject::getId () const { return this->m_object.id; }

int CObject::getScriptId () const { return this->m_scriptId; }

void CObject::setScriptId (const int id) { this->m_scriptId = id; }

const Object& CObject::getObject () const { return this->m_object; }
const std::string& CObject::getName () const { return this->m_name; }

void CObject::setName (std::string name) { this->m_name = std::move (name); }
