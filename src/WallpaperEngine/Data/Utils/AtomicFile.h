#pragma once

#include <atomic>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>
#include <system_error>

#include <unistd.h>

namespace WallpaperEngine::Data::Utils {
// writes the chunks to a sibling file and renames it over the target, so a reader never sees half of it; the sibling's
// name holds the pid and a counter so two writers of one file (threads or processes) do not share it. A short write
// leaves the target as it was
inline bool writeFileAtomic (const std::filesystem::path& target, std::initializer_list<std::string_view> chunks) {
    static std::atomic<unsigned> counter = 0;

    std::filesystem::path partial = target;
    partial += "." + std::to_string (getpid ()) + "." + std::to_string (counter++) + ".tmp";

    std::error_code error;

    {
	std::ofstream file (partial, std::ios::binary | std::ios::trunc);

	for (const std::string_view chunk : chunks) {
	    file.write (chunk.data (), static_cast<std::streamsize> (chunk.size ()));
	}

	file.flush ();

	if (!file) {
	    file.close ();
	    std::filesystem::remove (partial, error);

	    return false;
	}
    }

    std::filesystem::rename (partial, target, error);

    if (error) {
	std::filesystem::remove (partial, error);

	return false;
    }

    return true;
}

inline bool writeFileAtomic (const std::filesystem::path& target, std::string_view bytes) {
    return writeFileAtomic (target, { bytes });
}
}
