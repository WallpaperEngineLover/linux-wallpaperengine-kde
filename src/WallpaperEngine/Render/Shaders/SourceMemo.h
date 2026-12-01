#pragma once

#include "WallpaperEngine/Data/Utils/Fnv1a.h"
#include "WallpaperEngine/Debugging/ThreadSafety.h"
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace WallpaperEngine::Render::Shaders {
inline std::string sourceDigest (const std::initializer_list<std::string_view> parts) {
    uint64_t fnv = Data::Utils::FNV1A_BASIS;
    uint64_t mix = 0x9e3779b97f4a7c15ull;
    uint64_t length = 0;

    for (const auto part : parts) {
	fnv = Data::Utils::fnv1a (part, fnv);

	for (const char c : part) {
	    const auto byte = static_cast<unsigned char> (c);

	    mix = (mix ^ byte) * 0x94d049bb133111ebull;
	    mix ^= mix >> 29;
	}

	// part boundaries count: ("ab", "c") is not ("a", "bc")
	fnv = (fnv ^ 0x1f) * Data::Utils::FNV1A_PRIME;
	mix = (mix ^ 0x1f) * 0x94d049bb133111ebull;
	length += part.size () + 1;
    }

    char out[49];
    snprintf (
	out, sizeof (out), "%016llx%016llx%016llx", static_cast<unsigned long long> (fnv),
	static_cast<unsigned long long> (mix), static_cast<unsigned long long> (length)
    );
    return out;
}

template <typename Value> class SourceMemo {
public:
    explicit SourceMemo (const size_t budget) : m_budget (budget) { }

    [[nodiscard]] std::optional<Value> find (const std::string& key) {
	const Debugging::LockGuard lock (m_mutex);

	if (const auto it = m_entries.find (key); it != m_entries.end ()) {
	    return it->second;
	}

	return std::nullopt;
    }

    void insert (std::string key, Value value, const size_t bytes) {
	const Debugging::LockGuard lock (m_mutex);

	if (m_bytes + bytes > m_budget) {
	    m_entries.clear ();
	    m_bytes = 0;
	}

	if (m_entries.emplace (std::move (key), std::move (value)).second) {
	    m_bytes += bytes;
	}
    }

private:
    Debugging::Mutex m_mutex;
    std::unordered_map<std::string, Value> m_entries LWE_GUARDED_BY (m_mutex);
    size_t m_bytes LWE_GUARDED_BY (m_mutex) = 0;
    size_t m_budget;
};
}
