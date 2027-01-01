#pragma once

#include <GL/glew.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace WallpaperEngine::Render::DrawStats {
struct Totals {
    uint64_t draws = 0;
    uint64_t primitives = 0;
    uint64_t copies = 0;
    uint64_t targetChanges = 0;
    uint64_t programs = 0;
    uint64_t particles = 0;
    uint64_t particleCapacity = 0;
    uint64_t particleBytes = 0;
    double particleMilliseconds = 0.0;
    double scriptMilliseconds = 0.0;
    uint64_t clippingPasses = 0;
};

struct ParticleGauge {
    uint64_t alive = 0;
    uint64_t capacity = 0;
    uint64_t bytes = 0;
    double milliseconds = 0.0;
    int layer = -1;
    /** around the living particles in scene coordinates, low then high; what a click in the editor takes */
    std::optional<std::array<float, 6>> box;
};

inline std::atomic<uint64_t> g_draws { 0 };
inline std::atomic<uint64_t> g_primitives { 0 };
inline std::atomic<uint64_t> g_copies { 0 };
inline std::atomic<uint64_t> g_targetChanges { 0 };
inline std::atomic<GLuint> g_drawTarget { 0 };
inline std::atomic<uint64_t> g_clippingPasses { 0 };

// the program set, the particle gauges and the timers behind them cost a lock or a clock read per draw or object, and
// only LWE_SCREENSHOT_STATS reads them
inline std::atomic<bool> g_collect { std::getenv ("LWE_SCREENSHOT_STATS") != nullptr };

inline bool collecting () { return g_collect.load (std::memory_order_relaxed); }

inline void clippingPass () { g_clippingPasses.fetch_add (1, std::memory_order_relaxed); }
inline std::mutex g_programsMutex;
inline std::unordered_set<GLuint> g_programs;
inline std::atomic<uint64_t> g_scriptNanoseconds { 0 };
inline std::mutex g_particleMutex;
inline std::unordered_map<const void*, ParticleGauge> g_particleSystems;

inline void scriptTime (uint64_t nanoseconds) {
    g_scriptNanoseconds.fetch_add (nanoseconds, std::memory_order_relaxed);
}

inline void particleSystem (const void* owner, const ParticleGauge& gauge) {
    if (!collecting ()) {
	return;
    }

    std::lock_guard lock (g_particleMutex);

    g_particleSystems[owner] = gauge;
}

inline std::vector<std::pair<int, std::array<float, 6>>> particleBoxes () {
    std::lock_guard lock (g_particleMutex);
    std::vector<std::pair<int, std::array<float, 6>>> boxes;

    for (const auto& [owner, gauge] : g_particleSystems) {
	if (gauge.box) {
	    boxes.emplace_back (gauge.layer, *gauge.box);
	}
    }

    return boxes;
}

inline void forgetParticleSystem (const void* owner) {
    std::lock_guard lock (g_particleMutex);

    g_particleSystems.erase (owner);
}

inline uint64_t primitivesOf (GLenum mode, GLsizei count) {
    if (count <= 0) {
	return 0;
    }

    switch (mode) {
	case GL_TRIANGLES:
	    return static_cast<uint64_t> (count) / 3;
	case GL_TRIANGLE_STRIP:
	case GL_TRIANGLE_FAN:
	    return count >= 3 ? static_cast<uint64_t> (count) - 2 : 0;
	case GL_LINES:
	    return static_cast<uint64_t> (count) / 2;
	case GL_LINE_STRIP:
	    return count >= 2 ? static_cast<uint64_t> (count) - 1 : 0;
	default:
	    return static_cast<uint64_t> (count);
    }
}

inline void note (GLenum mode, GLsizei count, GLsizei instances) {
    g_draws.fetch_add (1, std::memory_order_relaxed);
    g_primitives.fetch_add (
	primitivesOf (mode, count) * static_cast<uint64_t> (instances > 0 ? instances : 0), std::memory_order_relaxed
    );
}

inline void arrays (GLenum mode, GLint first, GLsizei count) {
    note (mode, count, 1);
    glDrawArrays (mode, first, count);
}

inline void arraysInstanced (GLenum mode, GLint first, GLsizei count, GLsizei instances) {
    note (mode, count, instances);
    glDrawArraysInstanced (mode, first, count, instances);
}

inline void elements (GLenum mode, GLsizei count, GLenum type, const void* indices) {
    note (mode, count, 1);
    glDrawElements (mode, count, type, indices);
}

inline void elementsInstanced (GLenum mode, GLsizei count, GLenum type, const void* indices, GLsizei instances) {
    note (mode, count, instances);
    glDrawElementsInstanced (mode, count, type, indices, instances);
}

inline void bindFramebuffer (GLenum target, GLuint framebuffer) {
    if ((target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER)
	&& g_drawTarget.exchange (framebuffer, std::memory_order_relaxed) != framebuffer) {
	g_targetChanges.fetch_add (1, std::memory_order_relaxed);
    }

    glBindFramebuffer (target, framebuffer);
}

inline void useProgram (GLuint program) {
    if (program != 0 && collecting ()) {
	std::lock_guard lock (g_programsMutex);

	g_programs.insert (program);
    }

    glUseProgram (program);
}

template <typename... Arguments> void blit (Arguments... arguments) {
    g_copies.fetch_add (1, std::memory_order_relaxed);
    glBlitFramebuffer (arguments...);
}

template <typename... Arguments> void copyImage (Arguments... arguments) {
    g_copies.fetch_add (1, std::memory_order_relaxed);
    glCopyImageSubData (arguments...);
}

inline Totals take () {
    Totals totals;

    totals.draws = g_draws.exchange (0, std::memory_order_relaxed);
    totals.primitives = g_primitives.exchange (0, std::memory_order_relaxed);
    totals.copies = g_copies.exchange (0, std::memory_order_relaxed);
    totals.targetChanges = g_targetChanges.exchange (0, std::memory_order_relaxed);
    totals.clippingPasses = g_clippingPasses.exchange (0, std::memory_order_relaxed);
    totals.scriptMilliseconds
	= static_cast<double> (g_scriptNanoseconds.exchange (0, std::memory_order_relaxed)) / 1.0e6;

    {
	std::lock_guard lock (g_particleMutex);

	for (const auto& [owner, gauge] : g_particleSystems) {
	    totals.particles += gauge.alive;
	    totals.particleCapacity += gauge.capacity;
	    totals.particleBytes += gauge.bytes;
	    totals.particleMilliseconds += gauge.milliseconds;
	}
    }

    std::lock_guard lock (g_programsMutex);

    totals.programs = g_programs.size ();
    g_programs.clear ();

    return totals;
}
}
