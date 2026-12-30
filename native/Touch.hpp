#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "Swipe.hpp"

// Internal linkage: a build loaded after an unload must not bind to the old
// build's copy of this code, which Hyprland may keep mapped.
namespace {

// What to do with touches on the touch screen. No Hyprland types in here, so it
// can be tested without a compositor. Positions are logical pixels of the picture
// as the user sees it (rotation already applied).
//
// Only three- and four-finger swipes are gestures, anywhere on the screen. One and
// two fingers always reach the app, and so do the bar and the dock at the edges. A
// touch sequence becomes a gesture when a third finger lands within multiWindowMs
// of the first; from then on it is ours, and the app's touches are cancelled
// (CANCEL_APP) when the gesture fires or the overview starts following.
//
// Three fingers up drives the overview the way the trackpad swipe does. While the
// overview is open no gesture acts: a tap there closes it.

enum class eGesture : uint8_t { THREE_DOWN, THREE_LEFT, THREE_RIGHT, FOUR_UP, FOUR_DOWN, FOUR_LEFT, FOUR_RIGHT };

inline std::optional<eGesture> gestureFromName(std::string_view name) {
    if (name == "3:down")
        return eGesture::THREE_DOWN;
    if (name == "3:left")
        return eGesture::THREE_LEFT;
    if (name == "3:right")
        return eGesture::THREE_RIGHT;
    if (name == "4:up")
        return eGesture::FOUR_UP;
    if (name == "4:down")
        return eGesture::FOUR_DOWN;
    if (name == "4:left")
        return eGesture::FOUR_LEFT;
    if (name == "4:right")
        return eGesture::FOUR_RIGHT;
    return std::nullopt; // "3:up" is always the overview
}

// A touch position as Hyprland 0.57 delivers it (0-1, already in the picture as
// shown, whatever the monitor transform: see the probe results in the plan) to
// logical pixels of that picture. The transform is taken so a Hyprland that stops
// rotating for us has one place to change.
inline std::pair<double, double> toLogical(double nx, double ny, int /*transform*/, double logicalW, double logicalH) {
    return {std::clamp(nx, 0.0, 1.0) * logicalW, std::clamp(ny, 0.0, 1.0) * logicalH};
}

struct STouchConfig {
    double   multiTravelPx = 60;
    uint32_t multiWindowMs = 150;
};

struct STouchDecision {
    enum eKind : uint8_t { PASS, CLAIM, CANCEL_APP } kind = PASS;
    std::optional<eGesture>    fired;           // run the bound action once
    std::optional<std::string> overviewMessage; // "begin" / "update,..." / "end,..."
};

class CTouch {
  public:
    // the overview starts following three fingers after this much travel up, once
    // a fourth finger has had time to land (four up is a gesture of its own)
    static constexpr double   STREAM_LOCK_PX   = 20;
    static constexpr uint32_t STREAM_SETTLE_MS = 50;

    void setConfig(const STouchConfig& c) {
        m_cfg = c;
    }
    void setScreen(double w, double h) {
        m_w = w;
        m_h = h;
    }
    void setOverviewOpen(bool open) {
        m_overview = open;
    }

    // While the session is locked no gesture acts: every touch goes to the lock
    // screen, and whatever was under way is forgotten (an overview stream ends,
    // cancelled, once). After unlocking, touches from before are not ours.
    STouchDecision setLocked(bool locked) {
        STouchDecision d;
        if (locked && !m_locked)
            d = cancel();
        m_locked = locked;
        return d;
    }

    STouchDecision down(int32_t id, double x, double y, uint32_t timeMs) {
        if (m_locked)
            return {};
        if (m_fingers.empty())
            reset(timeMs);
        if (m_mode == MODE_MULTI) {
            // a fourth finger counts while nothing is decided and it is not late
            if (!m_decided && timeMs - m_firstMs <= m_cfg.multiWindowMs) {
                m_fingers[id] = {x, y, x, y};
                m_peak        = std::max(m_peak, m_fingers.size());
            }
            return claim();
        }
        m_fingers[id] = {x, y, x, y};
        if (m_mode == MODE_IDLE && m_fingers.size() >= 3) {
            if (timeMs - m_firstMs > m_cfg.multiWindowMs) {
                m_mode = MODE_PASSTHROUGH;
                return {};
            }
            m_mode = MODE_MULTI;
            m_peak = m_fingers.size();
            return claim();
        }
        return {};
    }

    STouchDecision motion(int32_t id, double x, double y, uint32_t timeMs) {
        if (m_locked)
            return {};
        auto it = m_fingers.find(id);
        if (it == m_fingers.end())
            return m_mode == MODE_MULTI ? claim() : STouchDecision{};
        it->second.x = x;
        it->second.y = y;
        if (m_mode != MODE_MULTI)
            return {};

        STouchDecision d = claim();
        if (m_streaming) {
            const double now  = averageY();
            d.overviewMessage = CSwipe::moved(now - m_streamY, timeMs);
            m_streamY         = now;
            return d;
        }
        if (m_decided)
            return d;

        const auto [dx, dy] = travel();
        const auto count    = m_peak; // a finger lifting a moment early does not change the gesture
        const bool up       = dy < 0 && std::abs(dy) >= std::abs(dx);
        // three up locks early when clearly vertical, so the overview follows at once
        const bool lockUp = count == 3 && !m_overview && timeMs - m_firstMs >= STREAM_SETTLE_MS && dy <= -STREAM_LOCK_PX && std::abs(dy) >= 2 * std::abs(dx);
        if (!lockUp && std::max(std::abs(dx), std::abs(dy)) < m_cfg.multiTravelPx)
            return d;

        m_decided = true;
        if (count == 3 && up && !m_overview) {
            m_streaming       = true;
            m_streamY         = startY();
            d.kind            = STouchDecision::CANCEL_APP;
            d.overviewMessage = CSwipe::started();
            return d;
        }
        const bool down = dy > 0 && dy >= std::abs(dx);
        const bool left = !up && !down && dx < 0;
        std::optional<eGesture> g;
        if (count == 3) {
            if (down)
                g = eGesture::THREE_DOWN;
            else if (!up)
                g = left ? eGesture::THREE_LEFT : eGesture::THREE_RIGHT;
        } else if (count == 4)
            g = down ? eGesture::FOUR_DOWN : up ? eGesture::FOUR_UP : left ? eGesture::FOUR_LEFT : eGesture::FOUR_RIGHT;
        // five fingers or more is a palm, not a gesture
        if (m_overview) // the overview takes its own taps and swipes
            g.reset();
        // Whatever it was, the app's first fingers are cancelled: lifted where they
        // landed, they would be a tap (in the overview, a click on a window).
        d.kind  = STouchDecision::CANCEL_APP;
        d.fired = g;
        return d;
    }

    STouchDecision up(int32_t id, uint32_t timeMs) {
        if (m_locked)
            return {};
        const bool known = m_fingers.erase(id) > 0;
        if (m_mode != MODE_MULTI) {
            if (m_fingers.empty())
                m_mode = MODE_IDLE;
            return {};
        }
        STouchDecision d = claim();
        if (m_streaming) {
            if (m_fingers.empty()) {
                d.overviewMessage = CSwipe::finished(false, timeMs);
                m_streaming       = false;
            } else if (known)
                m_streamY = averageY(); // the rest carry on from where they are
        }
        if (m_fingers.empty())
            m_mode = MODE_IDLE;
        return d;
    }

    // touch.cancel from the device: forget everything; a running overview swipe ends cancelled
    STouchDecision cancel() {
        STouchDecision d;
        if (m_streaming)
            d.overviewMessage = CSwipe::finished(true, 0);
        m_fingers.clear();
        reset(0);
        return d;
    }

  private:
    enum eMode : uint8_t { MODE_IDLE, MODE_MULTI, MODE_PASSTHROUGH };
    struct SFinger {
        double x0, y0, x, y;
    };

    STouchConfig               m_cfg;
    double                     m_w = 0, m_h = 0;
    bool                       m_overview = false;
    bool                       m_locked   = false;
    std::map<int32_t, SFinger> m_fingers;
    eMode                      m_mode      = MODE_IDLE;
    size_t                     m_peak      = 0; // most fingers down at once in this gesture
    uint32_t                   m_firstMs   = 0;
    bool                       m_decided   = false; // fired, streaming, or nothing to fire
    bool                       m_streaming = false; // three up driving the overview
    double                     m_streamY   = 0;     // average finger y the last update was sent at

    static STouchDecision claim() {
        return {.kind = STouchDecision::CLAIM};
    }

    void reset(uint32_t timeMs) {
        m_mode    = MODE_IDLE;
        m_firstMs = timeMs;
        m_decided = m_streaming = false;
        m_streamY = 0;
        m_peak    = 0;
    }

    std::pair<double, double> travel() const {
        double dx = 0, dy = 0;
        for (const auto& [_, f] : m_fingers) {
            dx += f.x - f.x0;
            dy += f.y - f.y0;
        }
        return {dx / m_fingers.size(), dy / m_fingers.size()};
    }

    double averageY() const {
        double y = 0;
        for (const auto& [_, f] : m_fingers)
            y += f.y;
        return m_fingers.empty() ? 0 : y / m_fingers.size();
    }

    double startY() const {
        double y = 0;
        for (const auto& [_, f] : m_fingers)
            y += f.y0;
        return m_fingers.empty() ? 0 : y / m_fingers.size();
    }
};

// Which touch events Hyprland should drop, given the recognizer's decisions.
// Hyprland keeps its own count of fingers down, so it must see every finger
// whole or not at all: one it saw land gets its lift through even after the app's
// touches were cancelled, and one whose landing was dropped has its moves and lift
// dropped too, whatever the recognizer says by then. The app gets one cancel per
// gesture.
class CAppTouches {
  public:
    bool drop(STouchDecision::eKind kind, int32_t id, bool isDown, bool isUp) {
        if (isDown)
            m_dropped.erase(id); // a new touch with this id
        else if (m_dropped.contains(id)) {
            if (isUp)
                m_dropped.erase(id);
            return true;
        }
        if (kind == STouchDecision::CANCEL_APP && !m_cancelled && !m_live.empty())
            m_cancel = m_cancelled = true;
        bool drop = kind != STouchDecision::PASS;
        if (isUp && m_live.contains(id))
            drop = false;
        if (!drop && isDown)
            m_live.insert(id);
        if (drop && isDown)
            m_dropped.insert(id);
        if (!drop && isUp) {
            m_live.erase(id);
            if (m_live.empty())
                m_cancelled = false;
        }
        return drop;
    }
    // whether the app has touches to cancel now; asking clears it
    bool cancelNeeded() {
        return std::exchange(m_cancel, false);
    }
    void reset() {
        m_live.clear();
        m_dropped.clear();
        m_cancel = m_cancelled = false;
    }

  private:
    std::set<int32_t> m_live;               // fingers Hyprland got a down for and no up yet
    std::set<int32_t> m_dropped;            // fingers whose down Hyprland never got
    bool              m_cancel    = false;  // a cancel is due
    bool              m_cancelled = false;  // this gesture's cancel was sent
};

} // namespace
