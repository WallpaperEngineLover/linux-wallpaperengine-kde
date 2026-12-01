#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <thread>

#include "WallpaperEngine/Desktop/WakeFd.h"

namespace WallpaperEngine::Desktop {
std::optional<bool> sysfsOnBattery (const std::filesystem::path& powerSupplies);

class PowerMonitor {
public:
    PowerMonitor ();
    ~PowerMonitor ();

    PowerMonitor (const PowerMonitor&) = delete;
    PowerMonitor& operator= (const PowerMonitor&) = delete;

    [[nodiscard]] bool onBattery () const { return this->m_onBattery; }
    [[nodiscard]] bool idle () const { return this->m_idle; }

    /** 0 turns idle detection off */
    void setIdleTimeout (int minutes);

    struct Sources;

private:
    void run ();
    void openSources (Sources& sources);
    void checkBattery (Sources& sources);
#ifdef ENABLE_WAYLAND
    void applyIdleTimeout (Sources& sources, int minutes);
#endif
    void pollIdleTime (Sources& sources, int minutes, std::chrono::milliseconds& wait);
    void waitForEvents (Sources& sources, std::chrono::milliseconds wait);

    std::atomic<bool> m_onBattery = false;
    std::atomic<bool> m_idle = false;
    std::atomic<int> m_idleMinutes = 0;
    std::atomic<bool> m_stop = false;
    WakeFd m_wake;
    std::unique_ptr<Sources> m_sources;
    std::thread m_thread;
};
}
