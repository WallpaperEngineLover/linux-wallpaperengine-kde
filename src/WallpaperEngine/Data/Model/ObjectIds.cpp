#include "ObjectIds.h"

#include "Model.h"
#include "Object.h"
#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"

using namespace WallpaperEngine::Data::Model;

int ObjectIds::allocate () {
    do {
	++this->m_counter;
    } while (this->m_taken.contains (this->m_counter));

    return this->m_counter;
}

void ObjectIds::take (int id) { this->m_taken.insert (id); }

int ObjectIds::place (const Object& object, bool hasJsonId) {
    if (hasJsonId && object.id != 0) {
	this->take (object.id);
	return object.id;
    }

    return this->allocate ();
}

void ObjectIds::material (const std::string& file) {
    if (!file.empty () && this->m_materials.insert (file).second) {
	this->allocate ();
    }
}

void ObjectIds::loadsOf (const Object& object, const WallpaperEngine::Assets::AssetLocator* assets) {
    if (object.is<Image> ()) {
	const auto* image = object.as<Image> ();

	if (image->model != nullptr && image->model->material != nullptr) {
	    this->material (image->model->material->filename);
	}
	for (const auto& effect : image->effects) {
	    if (effect != nullptr && effect->id != 0) {
		this->take (effect->id);
	    }
	}
    } else if (object.is<Mesh> ()) {
	const auto* mesh = object.as<Mesh> ();

	// every mesh's materials in the file's order, live WE 2.9.74 (probes/layer_ids.py model, model2)
	if (assets != nullptr && mesh->model.ends_with (".mdl") && this->m_models.insert (mesh->model).second) {
	    try {
		const std::string file = assets->readString (mesh->model);
		const auto meshes = Render::Objects::readMdlvMeshes (std::vector<char> (file.begin (), file.end ()));

		for (const auto& record : meshes.meshes) {
		    for (const auto& name : record.materials) {
			this->material (name);
		    }
		}
	    } catch (const std::exception&) {
		// a model that does not load loads no materials
	    }
	}
    } else if (object.is<Particle> ()) {
	const auto* particle = object.as<Particle> ();

	if (particle->material != nullptr && particle->material->material != nullptr) {
	    this->material (particle->material->material->filename);
	}
	this->allocate ();
    }
}

void ObjectIds::finishLoad (bool hasText) {
    if (hasText) {
	this->material ("materials/util/basefont.json");
    }
    for (const char* post : { "materials/util/combine_ldr.json", "materials/util/downsample_quarter_bloom.json",
			      "materials/util/downsample_eighth_blur_v.json", "materials/util/blur_h_bloom.json" }) {
	this->material (post);
    }
}
