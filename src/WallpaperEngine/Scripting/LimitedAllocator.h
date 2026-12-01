#pragma once

#include <cstddef>
#include <memory>

#include <v8-array-buffer.h>

namespace WallpaperEngine::Scripting {
std::unique_ptr<v8::ArrayBuffer::Allocator> makeLimitedAllocator (size_t limit);
}
