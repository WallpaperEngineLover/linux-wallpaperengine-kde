#pragma once

#include <string>

// GPU sharing (dma-bufs between processes and APIs) is only trusted on AMD and Intel: NVIDIA's proprietary driver is
// picky about modifiers and EGL imports. These are the one place that tells which GPU is in use
namespace WallpaperEngine::Render::GpuVendor {
// NVIDIA's kernel driver is loaded, known before any GL context exists
bool nvidiaDriverLoaded ();
// a GL_VENDOR string names NVIDIA
bool nvidiaVendor (const char* vendor);
// the current GL context draws on NVIDIA's driver
bool nvidiaContext ();
// a DRM render node (/dev/dri/renderD128) belongs to NVIDIA's driver
bool nvidiaNode (const std::string& renderNode);
bool amdOrIntelPresent ();
}
