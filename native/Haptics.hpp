#pragma once

// Non-blocking Linux EV_FF haptic feedback for TB323FU's dual aw86927-haptics
// linear motors. Deferred out of PLUGIN_INIT via doLater (runs on main thread
// once at startup, reading /sys/class/input/event*/device/name first so unrelated
// input devices are never opened). Touch handlers only issue non-blocking write(),
// DOUBLE's second pulse uses Hyprland's CEventLoopTimer (cleaned up on exit), and
// FF_GAIN is never modified so Device Helper's Vibration Strength governs it.
// Gracefully no-ops without rescanning on hardware without aw86927-haptics.

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>

#include "Touch.hpp"

namespace TouchInput { namespace {

    class CHaptics {
      public:
        static constexpr size_t   MAX_MOTORS      = 4;
        static constexpr uint32_t RESCAN_DELAY_MS = 5000;
        static constexpr uint32_t DOUBLE_GAP_MS   = 40;

        void init() {
            m_exited = false;
            if (g_pEventLoopManager && !m_doubleTimer) {
                m_doubleTimer = makeShared<CEventLoopTimer>(
                    std::nullopt,
                    [this](SP<CEventLoopTimer>, void*) {
                        if (!m_exited && m_enabled)
                            playTick();
                    },
                    nullptr);
                g_pEventLoopManager->addTimer(m_doubleTimer);
            }
            if (g_pEventLoopManager) {
                g_pEventLoopManager->doLater([this] {
                    if (!m_exited && m_enabled)
                        scanAndUpload();
                });
            }
        }

        void configure(bool enabled, uint16_t tickMs, uint16_t mag) {
            const bool paramsChanged = (tickMs != m_tickMs) || (mag != m_mag);
            m_enabled                = enabled;
            m_tickMs                 = tickMs;
            m_mag                    = mag;
            if (!m_enabled) {
                if (m_doubleTimer)
                    m_doubleTimer->cancel();
                return;
            }
            if ((!m_initialized && !m_scannedOnce) || (paramsChanged && m_everFound)) {
                closeMotors();
                m_lastScanMs = 0;
                if (g_pEventLoopManager) {
                    g_pEventLoopManager->doLater([this] {
                        if (!m_exited && m_enabled)
                            scanAndUpload();
                    });
                }
            }
        }

        void play(eHaptic h) {
            if (!m_enabled || m_exited)
                return;
            if (!m_initialized) {
                // Only rescan after a previously found motor disappeared (ENODEV/EIO);
                // machines without aw86927-haptics never rescan on touches.
                if (m_everFound) {
                    const uint64_t now = steadyMs();
                    if (m_lastScanMs == 0 || now - m_lastScanMs >= RESCAN_DELAY_MS) {
                        m_lastScanMs = now;
                        if (g_pEventLoopManager) {
                            g_pEventLoopManager->doLater([this] {
                                if (!m_exited && m_enabled && !m_initialized)
                                    scanAndUpload();
                            });
                        }
                    }
                }
                return;
            }
            playTick();
            if (h == eHaptic::DOUBLE && m_doubleTimer)
                m_doubleTimer->updateTimeout(std::chrono::milliseconds(DOUBLE_GAP_MS));
        }

        void shutdown() {
            m_exited = true;
            if (m_doubleTimer) {
                m_doubleTimer->cancel();
                if (g_pEventLoopManager)
                    g_pEventLoopManager->removeTimer(m_doubleTimer);
                m_doubleTimer.reset();
            }
            closeMotors();
        }

      private:
        struct SMotor {
            int     fd = -1;
            int16_t id = -1;
        };

        std::array<SMotor, MAX_MOTORS> m_motors{};
        size_t                         m_count       = 0;
        bool                           m_initialized = false;
        bool                           m_scannedOnce = false;
        bool                           m_everFound   = false;
        bool                           m_enabled     = true;
        bool                           m_exited      = false;
        uint16_t                       m_tickMs      = 16;
        uint16_t                       m_mag         = 0x5000;
        uint64_t                       m_lastScanMs  = 0;
        SP<CEventLoopTimer>            m_doubleTimer;

        static uint64_t steadyMs() {
            using namespace std::chrono;
            return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
        }

        static bool isHapticEventName(const char* eventName) {
            char      sysPath[96];
            const int n = std::snprintf(sysPath, sizeof(sysPath), "/sys/class/input/%s/device/name", eventName);
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(sysPath))
                return false;
            FILE* f = std::fopen(sysPath, "r");
            if (!f)
                return false;
            char   buf[128] = {};
            size_t got      = std::fread(buf, 1, sizeof(buf) - 1, f);
            std::fclose(f);
            while (got > 0 && (buf[got - 1] == '\n' || buf[got - 1] == '\r'))
                buf[--got] = '\0';
            return std::strcmp(buf, "aw86927-haptics") == 0;
        }

        void closeMotors() {
            for (size_t i = 0; i < m_count; ++i) {
                if (m_motors[i].fd >= 0) {
                    if (m_motors[i].id >= 0)
                        ::ioctl(m_motors[i].fd, EVIOCRMFF, static_cast<int>(m_motors[i].id));
                    ::close(m_motors[i].fd);
                    m_motors[i].fd = -1;
                    m_motors[i].id = -1;
                }
            }
            m_count       = 0;
            m_initialized = false;
        }

        void scanAndUpload() {
            closeMotors();
            m_scannedOnce = true;
            m_lastScanMs  = steadyMs();
            if (m_tickMs == 0 || m_mag == 0)
                return;

            DIR* dir = ::opendir("/sys/class/input");
            if (!dir)
                return;

            struct dirent* ent = nullptr;
            while ((ent = ::readdir(dir)) != nullptr && m_count < MAX_MOTORS) {
                if (std::strncmp(ent->d_name, "event", 5) != 0)
                    continue;
                if (!isHapticEventName(ent->d_name))
                    continue;
                char      path[64];
                const int n = std::snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
                if (n <= 0 || static_cast<size_t>(n) >= sizeof(path))
                    continue;
                const int fd = ::open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
                if (fd < 0)
                    continue;
                struct ff_effect eff{};
                eff.type                      = FF_RUMBLE;
                eff.id                        = -1;
                eff.replay.length             = m_tickMs;
                eff.u.rumble.strong_magnitude = m_mag;
                eff.u.rumble.weak_magnitude   = m_mag;
                if (::ioctl(fd, EVIOCSFF, &eff) < 0) {
                    ::close(fd);
                    continue;
                }
                m_motors[m_count++] = {.fd = fd, .id = eff.id};
            }
            ::closedir(dir);
            m_initialized = m_count > 0;
            if (m_initialized)
                m_everFound = true;
        }

        void playTick() {
            if (!m_initialized || m_count == 0)
                return;
            bool failed = false;
            for (size_t i = 0; i < m_count; ++i) {
                if (m_motors[i].fd < 0 || m_motors[i].id < 0)
                    continue;
                struct input_event ev{};
                ev.type  = EV_FF;
                ev.code  = static_cast<uint16_t>(m_motors[i].id);
                ev.value = 1;
                if (::write(m_motors[i].fd, &ev, sizeof(ev)) < 0) {
                    if (errno == ENODEV || errno == EIO || errno == EBADF)
                        failed = true;
                }
            }
            if (failed) {
                closeMotors();
                m_lastScanMs = steadyMs();
            }
        }
    };

}} // namespace TouchInput
