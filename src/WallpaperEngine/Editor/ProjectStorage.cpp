#include "ProjectStorage.h"

#include "WallpaperEngine/Scripting/LocalStorage.h"

namespace WallpaperEngine::Editor::ProjectStorage {
namespace fs = std::filesystem;

namespace {
    bool isStore (const fs::directory_entry& entry) {
	std::error_code ignored;

	return entry.is_regular_file (ignored) && entry.path ().extension () == ".bin";
    }
}

fs::path folderFor (const fs::path& root, const fs::path& project) {
    std::error_code ignored;
    const fs::path absolute = fs::weakly_canonical (project, ignored);

    return root / WallpaperEngine::Scripting::LocalStorage::sha1Hex ((ignored ? project : absolute).generic_string ());
}

std::string identityFor (const fs::path& project) {
    std::error_code ignored;
    const fs::path absolute = fs::weakly_canonical (project, ignored);

    return ((ignored ? project : absolute) / "scene.json").generic_string ();
}

bool hasData (const fs::path& folder) {
    std::error_code ignored;

    for (fs::directory_iterator it (folder, ignored), end; !ignored && it != end; it.increment (ignored)) {
	// an empty store is the file header alone
	if (isStore (*it) && it->file_size (ignored) > 12) {
	    return true;
	}
    }

    return false;
}

int clean (const fs::path& folder) {
    std::error_code ignored;
    int removed = 0;

    for (fs::directory_iterator it (folder, ignored), end; !ignored && it != end; it.increment (ignored)) {
	if (isStore (*it) && fs::remove (it->path (), ignored)) {
	    removed++;
	}
    }

    return removed;
}
}
