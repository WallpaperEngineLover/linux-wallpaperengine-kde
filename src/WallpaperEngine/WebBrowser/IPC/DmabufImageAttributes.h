#pragma once

#include <cstddef>
#include <cstdint>

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "DmabufChannel.h"

namespace WallpaperEngine::WebBrowser::IPC {
constexpr uint64_t DRM_FORMAT_MOD_INVALID = 0x00ffffffffffffffull;
constexpr size_t DMABUF_ATTRIBUTE_COUNT = 7 + 4 * 10 + 1;

inline void
dmabufImageAttributes (const DmabufFrame& frame, const bool modifiers, EGLint (&attributes)[DMABUF_ATTRIBUTE_COUNT]) {
    constexpr EGLint planeAttributes[DmabufFrame::MAX_PLANES][5] = {
	{ EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE0_PITCH_EXT,
	  EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT },
	{ EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT,
	  EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT },
	{ EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT,
	  EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT },
	{ EGL_DMA_BUF_PLANE3_FD_EXT, EGL_DMA_BUF_PLANE3_OFFSET_EXT, EGL_DMA_BUF_PLANE3_PITCH_EXT,
	  EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT },
    };
    int count = 0;
    const auto add = [&] (EGLint name, EGLint value) {
	attributes[count++] = name;
	attributes[count++] = value;
    };

    add (EGL_WIDTH, static_cast<EGLint> (frame.width));
    add (EGL_HEIGHT, static_cast<EGLint> (frame.height));
    add (EGL_LINUX_DRM_FOURCC_EXT, static_cast<EGLint> (frame.fourcc));

    for (int i = 0; i < frame.planeCount; i++) {
	add (planeAttributes[i][0], frame.fd[i]);
	add (planeAttributes[i][1], static_cast<EGLint> (frame.offset[i]));
	add (planeAttributes[i][2], static_cast<EGLint> (frame.stride[i]));

	if (modifiers && frame.modifier != DRM_FORMAT_MOD_INVALID) {
	    add (planeAttributes[i][3], static_cast<EGLint> (frame.modifier & 0xffffffffu));
	    add (planeAttributes[i][4], static_cast<EGLint> (frame.modifier >> 32));
	}
    }

    attributes[count] = EGL_NONE;
}
}
