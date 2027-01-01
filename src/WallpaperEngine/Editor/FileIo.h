#pragma once

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "WallpaperEngine/Data/Utils/FileIo.h"

namespace WallpaperEngine::Editor {
using Data::Utils::readBytes;
using Data::Utils::readText;
using Data::Utils::tryReadBytes;
using Data::Utils::tryReadText;
using Data::Utils::writeBytes;
using Data::Utils::writeText;

// `made` in the place of `target`, which goes only when the new folder is there: a removal that stops half way costs
// neither of them
inline void replaceFolder (const std::filesystem::path& made, const std::filesystem::path& target) {
    std::error_code ignored;
    const std::filesystem::path old = target.parent_path () / ("." + target.filename ().string () + ".old");

    std::filesystem::remove_all (old, ignored);

    const bool existed = std::filesystem::exists (target, ignored);

    if (existed) {
	std::filesystem::rename (target, old);
    }

    try {
	std::filesystem::rename (made, target);
    } catch (...) {
	if (existed) {
	    std::filesystem::rename (old, target, ignored);
	}

	throw;
    }

    std::filesystem::remove_all (old, ignored);
}

// `to` holds afterwards what `from` does, without its hidden entries and `leftOut`: links to the files where the disk
// is the same, else copies, and those only of what changed since the last time. The files right in `from` are always
// copies. Returns what could not be taken over, nothing when all is there
inline std::optional<std::string>
mirrorFolder (const std::filesystem::path& from, const std::filesystem::path& to, const std::string& leftOut) {
    namespace fs = std::filesystem;

    std::error_code error;
    std::set<fs::path> kept;
    const auto same = [] (const fs::path& a, const fs::path& b) {
	std::error_code first, second;

	return fs::is_regular_file (fs::symlink_status (b, first)) && !first
	    && (fs::equivalent (a, b, first)
		|| (fs::file_size (a, first) == fs::file_size (b, second) && !first && !second
		    && fs::last_write_time (a, first) == fs::last_write_time (b, second) && !first && !second));
    };

    for (fs::recursive_directory_iterator it (from, fs::directory_options::follow_directory_symlink, error), end;
	 !error && it != end; it.increment (error)) {
	const fs::path name = it->path ().lexically_relative (from);
	const fs::path target = to / name;
	std::error_code failure;

	if (it->path ().filename ().string ().starts_with (".") || name == leftOut) {
	    it.disable_recursion_pending ();

	    continue;
	}

	if (it->is_directory (failure)) {
	    if (!fs::is_directory (fs::symlink_status (target, failure))) {
		fs::remove (target, failure);
		fs::create_directory (target, failure);
	    }
	} else if (it->is_regular_file (failure) && !same (it->path (), target)) {
	    fs::remove_all (target, failure);

	    if (it.depth () > 0) {
		fs::create_hard_link (it->path (), target, failure);
	    }

	    if (it.depth () == 0 || failure) {
		failure.clear ();
		fs::copy_file (it->path (), target, failure);

		if (!failure) {
		    const auto written = fs::last_write_time (it->path (), failure);

		    fs::last_write_time (target, written, failure);
		}
	    }
	}

	// a link to nothing, or a file that another program took away meanwhile
	if (failure == std::errc::no_such_file_or_directory) {
	    continue;
	}

	if (failure) {
	    return name.string () + ": " + failure.message ();
	}

	kept.insert (name);
    }

    if (error) {
	return from.filename ().string () + ": " + error.message ();
    }

    std::vector<fs::path> gone;

    for (fs::recursive_directory_iterator it (to, error), end; !error && it != end; it.increment (error)) {
	if (!kept.contains (it->path ().lexically_relative (to))) {
	    gone.push_back (it->path ());
	    it.disable_recursion_pending ();
	}
    }

    for (const fs::path& path : gone) {
	fs::remove_all (path, error);
    }

    return std::nullopt;
}
}
