#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace WallpaperEngine::Data::Utils {
namespace FileIoDetail {
    // a regular file in one read; a stream that has no size (or says 0, like a /proc file) is read to its end
    template <typename Container> Container readAll (std::ifstream& in) {
	in.seekg (0, std::ios::end);
	const std::streamoff size = in.tellg ();
	in.clear ();
	in.seekg (0, std::ios::beg);

	if (size <= 0) {
	    return Container (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char> ());
	}

	Container out;

	out.resize (static_cast<size_t> (size));

	in.read (reinterpret_cast<char*> (out.data ()), size);
	out.resize (static_cast<size_t> (in.gcount ()));

	return out;
    }

    // a folder opens as a stream too, and some file systems answer its end offset with a huge number
    inline std::ifstream openForRead (const std::filesystem::path& path) {
	std::error_code ignored;

	if (std::filesystem::is_directory (path, ignored)) {
	    return {};
	}

	return std::ifstream (path, std::ios::binary);
    }
}

// the whole file, nothing when it cannot be opened
inline std::optional<std::string> tryReadText (const std::filesystem::path& path) {
    std::ifstream in = FileIoDetail::openForRead (path);

    if (!in.is_open ()) {
	return std::nullopt;
    }

    return FileIoDetail::readAll<std::string> (in);
}

// the whole file, empty when it cannot be opened
inline std::string readText (const std::filesystem::path& path) { return tryReadText (path).value_or (std::string ()); }

// the whole file, nothing when it cannot be opened
inline std::optional<std::vector<uint8_t>> tryReadBytes (const std::filesystem::path& path) {
    std::ifstream in = FileIoDetail::openForRead (path);

    if (!in.is_open ()) {
	return std::nullopt;
    }

    return FileIoDetail::readAll<std::vector<uint8_t>> (in);
}

// the whole file, throws when it cannot be opened
inline std::vector<uint8_t> readBytes (const std::filesystem::path& path) {
    std::ifstream in = FileIoDetail::openForRead (path);

    if (!in.is_open ()) {
	throw std::runtime_error ("cannot read " + path.string ());
    }

    return FileIoDetail::readAll<std::vector<uint8_t>> (in);
}

inline bool writeBytes (const std::filesystem::path& path, const void* data, size_t size) {
    std::ofstream out (path, std::ios::binary | std::ios::trunc);

    out.write (static_cast<const char*> (data), static_cast<std::streamsize> (size));

    return static_cast<bool> (out);
}

inline bool writeBytes (const std::filesystem::path& path, const std::vector<uint8_t>& bytes) {
    return writeBytes (path, bytes.data (), bytes.size ());
}

inline bool writeText (const std::filesystem::path& path, std::string_view text) {
    return writeBytes (path, text.data (), text.size ());
}
}
