#pragma once

#include <atomic>
#include <cerrno>
#include <climits>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <system_error>

#include "FileIo.h"

#include <fcntl.h>
#include <unistd.h>

namespace WallpaperEngine::Data::Utils {
// writes the chunks to a sibling file and renames it over the target, so a reader never sees half of it; the sibling's
// name holds the pid and a counter so two writers of one file (threads or processes) do not share it. A short write
// leaves the target as it was. The sibling is created new and never followed through a link: in a shared directory
// like /tmp another user could otherwise plant one under the predictable name
inline bool writeFileAtomic (const std::filesystem::path& target, std::initializer_list<std::string_view> chunks) {
    static std::atomic<unsigned> counter = 0;

    const std::string mark = "." + std::to_string (getpid ()) + "." + std::to_string (counter++) + ".tmp";
    std::filesystem::path partial = target;
    partial += mark;

    // no room behind a name that is as long as names can be
    if (partial.filename ().native ().size () > NAME_MAX) {
	partial.replace_filename (mark);
    }

    std::error_code error;
    constexpr int flags = O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC;
    int fd = ::open (partial.c_str (), flags, 0644);

    // a leftover of an earlier process with the same pid
    if (fd < 0 && errno == EEXIST && std::filesystem::remove (partial, error)) {
	fd = ::open (partial.c_str (), flags, 0644);
    }

    if (fd < 0) {
	return false;
    }

    bool written = true;

    for (const std::string_view chunk : chunks) {
	written = written && writeAll (fd, chunk);
    }

    written = ::close (fd) == 0 && written;

    if (!written) {
	std::filesystem::remove (partial, error);

	return false;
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
