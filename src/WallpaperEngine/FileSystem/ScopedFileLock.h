#pragma once

#include <filesystem>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace WallpaperEngine::FileSystem {
// an exclusive flock on a file (made when missing) for the life of the object; when the file cannot be opened nothing
// is locked and the caller goes on without. `followLinks` false refuses a link as the lock file
class ScopedFileLock {
public:
    explicit ScopedFileLock (const std::filesystem::path& file, const bool followLinks = true) {
	this->m_fd = ::open (file.c_str (), O_RDWR | O_CREAT | O_CLOEXEC | (followLinks ? 0 : O_NOFOLLOW), 0600);

	if (this->m_fd >= 0) {
	    flock (this->m_fd, LOCK_EX);
	}
    }

    ~ScopedFileLock () {
	if (this->m_fd >= 0) {
	    flock (this->m_fd, LOCK_UN);
	    close (this->m_fd);
	}
    }

    ScopedFileLock (const ScopedFileLock&) = delete;
    ScopedFileLock& operator= (const ScopedFileLock&) = delete;

private:
    int m_fd = -1;
};
}
