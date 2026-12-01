#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace WallpaperEngine::Data::Utils {
inline constexpr uint64_t FNV1A_BASIS = 0xcbf29ce484222325ULL;
inline constexpr uint64_t FNV1A_PRIME = 0x100000001b3ULL;

[[nodiscard]] constexpr uint64_t fnv1a (const std::string_view data, uint64_t hash = FNV1A_BASIS) noexcept {
    for (const char c : data) {
	hash = (hash ^ static_cast<unsigned char> (c)) * FNV1A_PRIME;
    }

    return hash;
}

[[nodiscard]] inline std::string fnv1aHex (const std::string_view data) {
    char name[17];
    std::snprintf (name, sizeof (name), "%016llx", static_cast<unsigned long long> (fnv1a (data)));

    return name;
}
}
