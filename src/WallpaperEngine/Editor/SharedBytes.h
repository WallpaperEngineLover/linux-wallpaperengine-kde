#pragma once

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

namespace WallpaperEngine::Editor {
// a file's bytes that never change: the project and the steps of the undo list hold the same ones
class SharedBytes {
public:
    SharedBytes () : SharedBytes (std::vector<uint8_t> {}) { }
    SharedBytes (std::initializer_list<uint8_t> bytes) : SharedBytes (std::vector<uint8_t> (bytes)) { }
    SharedBytes (std::vector<uint8_t> bytes) :
	m_bytes (std::make_shared<const std::vector<uint8_t>> (std::move (bytes))) { }

    operator const std::vector<uint8_t>&() const { return *m_bytes; }
    [[nodiscard]] const std::vector<uint8_t>& get () const { return *m_bytes; }
    [[nodiscard]] const uint8_t* data () const { return m_bytes->data (); }
    [[nodiscard]] size_t size () const { return m_bytes->size (); }
    [[nodiscard]] auto begin () const { return m_bytes->begin (); }
    [[nodiscard]] auto end () const { return m_bytes->end (); }

    friend bool operator== (const SharedBytes& a, const SharedBytes& b) {
	return a.m_bytes == b.m_bytes || *a.m_bytes == *b.m_bytes;
    }

private:
    std::shared_ptr<const std::vector<uint8_t>> m_bytes;
};
}
