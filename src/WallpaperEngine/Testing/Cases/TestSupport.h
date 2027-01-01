#pragma once

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>
#include <unistd.h>
#include <vector>

#include "WallpaperEngine/Data/Utils/Fnv1a.h"

namespace WallpaperEngine::Testing {
inline uint64_t fnv (const std::vector<uint8_t>& bytes) {
    return Data::Utils::fnv1a ({ reinterpret_cast<const char*> (bytes.data ()), bytes.size () });
}

class EnvGuard {
public:
    EnvGuard (const char* name, const char* value) : m_name (name) {
	const char* old = std::getenv (name);

	this->m_had = old != nullptr;
	this->m_old = this->m_had ? old : "";

	if (value != nullptr) {
	    setenv (name, value, 1);
	} else {
	    unsetenv (name);
	}
    }

    EnvGuard (const char* name, const std::string& value) : EnvGuard (name, value.c_str ()) { }

    ~EnvGuard () {
	if (this->m_had) {
	    setenv (this->m_name.c_str (), this->m_old.c_str (), 1);
	} else {
	    unsetenv (this->m_name.c_str ());
	}
    }

    EnvGuard (const EnvGuard&) = delete;
    EnvGuard& operator= (const EnvGuard&) = delete;

private:
    std::string m_name;
    std::string m_old;
    bool m_had = false;
};

struct TempDir {
    std::filesystem::path root;

    explicit TempDir (const std::string& name) :
	root (std::filesystem::temp_directory_path () / (name + "-" + std::to_string (getpid ()))) {
	std::filesystem::remove_all (root);
	std::filesystem::create_directories (root);
    }

    ~TempDir () {
	std::error_code ignored;

	std::filesystem::remove_all (root, ignored);
    }

    TempDir (const TempDir&) = delete;
    TempDir& operator= (const TempDir&) = delete;
};

inline std::string readFile (const std::filesystem::path& path) {
    std::ifstream in (path, std::ios::binary);

    return { std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char> () };
}

inline void writeFile (const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories (path.parent_path ());
    std::ofstream (path, std::ios::binary) << text;
}

inline void writeSolidLayerFixtures (const std::filesystem::path& root) {
    writeFile (
	root / "models/util/solidlayer.json", R"({ "material": "materials/util/solidlayer.json", "solidlayer": true })"
    );
    writeFile (
	root / "materials/util/solidlayer.json",
	R"({ "passes": [ { "shader": "flat", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled", "blending": "translucent" } ] })"
    );
}

inline std::string hexOf (const uint8_t* bytes, const size_t count) {
    static const char* DIGITS = "0123456789abcdef";
    std::string out;

    for (size_t i = 0; i < count; i++) {
	out += DIGITS[bytes[i] >> 4];
	out += DIGITS[bytes[i] & 15];
    }

    return out;
}

inline std::string hexOf (const std::vector<uint8_t>& bytes) { return hexOf (bytes.data (), bytes.size ()); }

template <typename Byte = uint8_t> std::vector<Byte> bytesOfHex (const std::string& hex) {
    std::vector<Byte> out;

    for (size_t i = 0; i + 1 < hex.size (); i += 2) {
	out.push_back (static_cast<Byte> (std::stoi (hex.substr (i, 2), nullptr, 16)));
    }

    return out;
}

inline bool waitUntil (
    const std::function<bool ()>& condition, const std::chrono::milliseconds timeout = std::chrono::seconds (5)
) {
    const auto end = std::chrono::steady_clock::now () + timeout;

    while (!condition ()) {
	if (std::chrono::steady_clock::now () >= end) {
	    return false;
	}

	std::this_thread::sleep_for (std::chrono::milliseconds (10));
    }

    return true;
}
}
