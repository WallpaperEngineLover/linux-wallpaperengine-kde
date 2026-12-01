#pragma once

#include <cstdint>
#include <tuple>

#include <sys/eventfd.h>
#include <unistd.h>

namespace WallpaperEngine::Desktop {
class WakeFd {
public:
    WakeFd () : m_fd (eventfd (0, EFD_CLOEXEC | EFD_NONBLOCK)) { }

    ~WakeFd () {
	if (this->m_fd >= 0) {
	    close (this->m_fd);
	}
    }

    WakeFd (const WakeFd&) = delete;
    WakeFd& operator= (const WakeFd&) = delete;

    [[nodiscard]] int fd () const { return this->m_fd; }

    void wake () const {
	if (this->m_fd >= 0) {
	    const uint64_t one = 1;
	    std::ignore = write (this->m_fd, &one, sizeof (one));
	}
    }

    void drain () const {
	uint64_t value;
	std::ignore = read (this->m_fd, &value, sizeof (value));
    }

private:
    int m_fd = -1;
};
}
