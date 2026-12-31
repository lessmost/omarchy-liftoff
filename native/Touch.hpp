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

#include "Edge.hpp"
#include "Swipe.hpp"
#include "Velocity.hpp"

// Internal linkage: a build loaded after an unload must not bind to the old
// build's copy of this code, which Hyprland may keep mapped.
namespace {

// What to do with touches on the touch screen. No Hyprland types in here, so it
// can be tested without a compositor. Positions are logical pixels of the picture
// as the user sees it (rotation already applied).
//
// Three- and four-finger swipes anywhere on the screen, plus opt-in single-finger
// inward edge swipes (via CEdge). Unbound edge zones and one/two fingers pass to
// apps. A stationary thumb resting on the screen edge (held longer than
// multiWindowMs without moving past restMaxMovePx) is ignored by multi-finger
// counting so holding the tablet never blocks three-finger gestures.
//
// Three fingers up drives the overview open; while the overview is open, three
// fingers down drives it smoothly closed. Four fingers down (destructive window
// close) arms with a haptic tick at the threshold and commits on release unless
// pulled back or reversed upward.

enum class eGesture : uint8_t { THREE_DOWN, THREE_LEFT, THREE_RIGHT, FOUR_UP, FOUR_DOWN, FOUR_LEFT, FOUR_RIGHT };
enum class eHaptic : uint8_t { TICK, DOUBLE };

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
// shown, whatever the monitor transform) to logical pixels of that picture.
inline std::pair<double, double> toLogical(double nx, double ny, int /*transform*/, double logicalW, double logicalH) {
    return {std::clamp(nx, 0.0, 1.0) * logicalW, std::clamp(ny, 0.0, 1.0) * logicalH};
}

struct STouchConfig {
    double   multiTravelPx = 60;
    uint32_t multiWindowMs = 150;
    double   edgeStripPx   = 28;
    double   edgeTravelPx  = 45;
};

struct STouchDecision {
    enum eKind : uint8_t { PASS, CLAIM, CANCEL_APP } kind = PASS;
    std::optional<eGesture>    fired;           // run the bound multi-finger action once
    std::optional<eEdgeZone>   edgeFired;       // run the bound edge action once
    std::optional<std::string> overviewMessage; // "begin" / "update,..." / "end,..."
    std::optional<eHaptic>     haptic;          // semantic haptic feedback
};

class CTouch {
  public:
    // Opening the overview with three fingers up waits STREAM_SETTLE_MS for a
    // fourth finger to land; closing with three down locks immediately at STREAM_LOCK_PX.
    static constexpr double   STREAM_LOCK_PX         = 20;
    static constexpr uint32_t STREAM_SETTLE_MS       = 50;
    static constexpr double   CLOSE_REVERSE_VEL_PX_S = -120.0;
    static constexpr double   CLOSE_PULLBACK_PX      = 25.0;

    void setConfig(const STouchConfig& c) {
        m_cfg          = c;
        SEdgeConfig ec = m_edge.config();
        ec.stripPx     = c.edgeStripPx;
        ec.travelPx    = c.edgeTravelPx;
        ec.restWindowMs = c.multiWindowMs;
        m_edge.setConfig(ec);
    }
    void setEdgeZoneEnabled(eEdgeZone z, bool enabled) {
        m_edge.setZoneEnabled(z, enabled);
    }
    void setScreen(double w, double h) {
        m_w = w;
        m_h = h;
    }
    void setOverviewOpen(bool open) {
        m_overview = open;
        if (open)
            m_edge.abort();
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

    STouchDecision down(int32_t id, double x, double y, uint32_t timeMs, bool blockedByOsk = false) {
        if (m_locked)
            return {};
        if (m_fingers.empty())
            reset(timeMs);

        // Second finger cancels any single-finger edge candidate so multi-finger wins.
        if (!m_fingers.empty() && m_edge.active() && !m_edge.fired())
            m_edge.abort();

        if (m_mode == MODE_MULTI) {
            // a fourth finger counts while nothing is decided and it is not late
            if (!m_decided && timeMs - m_firstMs <= m_cfg.multiWindowMs) {
                m_fingers[id] = {x, y, x, y, timeMs, false, false};
                m_peak        = std::max(m_peak, activeCount());
            }
            return claim();
        }

        // Promote any old, stationary edge-strip finger to a resting bezel thumb so
        // holding the tablet does not count as finger 1 of a later gesture.
        if (m_mode == MODE_IDLE) {
            for (auto& [_, f] : m_fingers) {
                if (!f.resting && f.edgeStart && timeMs - f.downMs > m_cfg.multiWindowMs &&
                    std::hypot(f.x - f.x0, f.y - f.y0) <= m_edge.config().restMaxMovePx)
                    f.resting = true;
            }
            if (activeCount() == 0)
                m_firstMs = timeMs;
        }

        const bool inStrip        = isInEdgeStrip(x, y, m_w, m_h, m_cfg.edgeStripPx);
        const bool firstActive    = activeCount() == 0;
        m_fingers[id] = {x, y, x, y, timeMs, inStrip, false};

        if (firstActive && !m_overview && !m_edge.fired()) {
            m_edge.begin(id, x, y, m_w, m_h, timeMs, blockedByOsk);
            return {};
        }

        const size_t active = activeCount();
        if (m_mode == MODE_IDLE && active >= 3) {
            if (timeMs - m_firstMs > m_cfg.multiWindowMs) {
                m_mode = MODE_PASSTHROUGH;
                return {};
            }
            m_edge.abort();
            m_mode = MODE_MULTI;
            m_peak = active;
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

        // Only allow a resting bezel thumb to un-rest while IDLE; once a multi-finger
        // gesture is running, resting state is frozen so thumb jitter cannot hijack it.
        if (m_mode == MODE_IDLE && it->second.resting && std::hypot(x - it->second.x0, y - it->second.y0) > m_edge.config().restMaxMovePx)
            it->second.resting = false;

        if (m_mode != MODE_MULTI) {
            if (m_edge.owns(id)) {
                const auto ed = m_edge.motion(id, x, y, timeMs);
                if (ed.kind == SEdgeDecision::CANCEL_APP)
                    return {.kind = STouchDecision::CANCEL_APP, .edgeFired = ed.fired, .haptic = eHaptic::TICK};
                if (ed.kind == SEdgeDecision::DROP)
                    return claim();
            }
            return {};
        }

        // Claim motions from a resting bezel thumb during MODE_MULTI so they neither
        // perturb gesture math nor leak to the app after touch.cancel.
        if (it->second.resting)
            return claim();

        STouchDecision d = claim();
        if (m_streaming) {
            const double now  = averageY();
            d.overviewMessage = CSwipe::moved(now - m_streamY, timeMs);
            m_streamY         = now;
            return d;
        }
        if (m_armedClose) {
            m_lastCloseDy = averageY() - m_closeStartY;
            m_maxCloseDy  = std::max(m_maxCloseDy, m_lastCloseDy);
            m_vel.push(timeMs, m_lastCloseDy);
            return d;
        }
        if (m_decided)
            return d;

        const auto [dx, dy] = travel();
        const auto count    = m_peak; // a finger lifting a moment early does not change the gesture
        const bool up       = dy < 0 && std::abs(dy) >= std::abs(dx);
        const bool down     = dy > 0 && dy >= std::abs(dx);

        // 3 fingers up opens overview; while overview is open, 3 fingers down closes it 1:1.
        const bool lockOpen  = count == 3 && !m_overview && timeMs - m_firstMs >= STREAM_SETTLE_MS && dy <= -STREAM_LOCK_PX && std::abs(dy) >= 2 * std::abs(dx);
        const bool lockClose = count == 3 && m_overview && dy >= STREAM_LOCK_PX && std::abs(dy) >= 2 * std::abs(dx);
        if (lockOpen || lockClose) {
            m_decided         = true;
            m_streaming       = true;
            m_streamY         = startY();
            d.kind            = STouchDecision::CANCEL_APP;
            d.overviewMessage = CSwipe::started();
            d.haptic          = eHaptic::TICK;
            return d;
        }

        if (std::max(std::abs(dx), std::abs(dy)) < m_cfg.multiTravelPx)
            return d;

        m_decided = true;
        if (count == 3 && up && !m_overview) {
            m_streaming       = true;
            m_streamY         = startY();
            d.kind            = STouchDecision::CANCEL_APP;
            d.overviewMessage = CSwipe::started();
            d.haptic          = eHaptic::TICK;
            return d;
        }
        const bool              left = !up && !down && dx < 0;
        std::optional<eGesture> g;
        if (count == 3) {
            if (down)
                g = eGesture::THREE_DOWN;
            else if (!up)
                g = left ? eGesture::THREE_LEFT : eGesture::THREE_RIGHT;
        } else if (count == 4) {
            g = down ? eGesture::FOUR_DOWN : up ? eGesture::FOUR_UP : left ? eGesture::FOUR_LEFT : eGesture::FOUR_RIGHT;
        }
        // five fingers or more is a palm, not a gesture
        if (m_overview) // the overview takes its own taps/drags (only 3:down streams above)
            g.reset();

        // Destructive 4:down close arms with a TICK and commits on release unless pulled back.
        if (g && *g == eGesture::FOUR_DOWN) {
            m_armedClose  = true;
            m_closeStartY = startY();
            m_lastCloseDy = averageY() - m_closeStartY;
            m_maxCloseDy  = m_lastCloseDy;
            m_vel.clear();
            m_vel.push(timeMs, m_lastCloseDy);
            d.kind   = STouchDecision::CANCEL_APP;
            d.haptic = eHaptic::TICK;
            return d;
        }

        // Whatever it was, the app's first fingers are cancelled: lifted where they
        // landed, they would be a tap (in the overview, a click on a window).
        d.kind  = STouchDecision::CANCEL_APP;
        d.fired = g;
        if (g)
            d.haptic = eHaptic::TICK;
        return d;
    }

    STouchDecision up(int32_t id, uint32_t timeMs) {
        if (m_locked)
            return {};
        auto it = m_fingers.find(id);
        const bool known   = it != m_fingers.end();
        const bool resting = known && it->second.resting;
        if (known)
            m_fingers.erase(it);

        if (m_edge.owns(id))
            m_edge.up(id);

        if (m_mode != MODE_MULTI) {
            if (activeCount() == 0)
                reset(timeMs);
            return {};
        }

        // Lifting a resting bezel thumb leaves an active multi-finger gesture untouched.
        if (resting)
            return {};

        STouchDecision d         = claim();
        const size_t   remaining = activeCount();
        if (m_streaming) {
            if (remaining == 0) {
                d.overviewMessage = CSwipe::finished(false, timeMs);
                m_streaming       = false;
            } else if (known) {
                m_streamY = averageY(); // the rest carry on from where they are
            }
        } else if (m_armedClose) {
            if (remaining == 0) {
                m_armedClose = false;
                // Sample the hold/lift timestamp so pausing after a small pullback clears stale velocity.
                m_vel.push(timeMs, m_lastCloseDy);
                const bool pulledBack = (m_maxCloseDy - m_lastCloseDy) >= CLOSE_PULLBACK_PX;
                if (m_lastCloseDy >= m_cfg.multiTravelPx && !pulledBack && m_vel.velocity() >= CLOSE_REVERSE_VEL_PX_S) {
                    d.fired  = eGesture::FOUR_DOWN;
                    d.haptic = eHaptic::DOUBLE;
                }
            } else if (known) {
                // Re-anchor startY so lifting one finger early keeps m_lastCloseDy
                // continuous without losing velocity history.
                m_closeStartY = averageY() - m_lastCloseDy;
            }
        }

        if (remaining == 0)
            reset(timeMs);
        return d;
    }

    // touch.cancel from the device: forget everything; a running overview swipe ends cancelled
    STouchDecision cancel() {
        STouchDecision d;
        if (m_streaming)
            d.overviewMessage = CSwipe::finished(true, 0);
        m_edge.abort();
        m_fingers.clear();
        reset(0);
        return d;
    }

  private:
    enum eMode : uint8_t { MODE_IDLE, MODE_MULTI, MODE_PASSTHROUGH };
    struct SFinger {
        double   x0, y0, x, y;
        uint32_t downMs    = 0;
        bool     edgeStart = false;
        bool     resting   = false;
    };

    STouchConfig               m_cfg;
    CEdge                      m_edge;
    CVelocityTracker           m_vel{60};
    double                     m_w = 0, m_h = 0;
    bool                       m_overview = false;
    bool                       m_locked   = false;
    std::map<int32_t, SFinger> m_fingers;
    eMode                      m_mode        = MODE_IDLE;
    size_t                     m_peak        = 0; // most active fingers down at once in this gesture
    uint32_t                   m_firstMs     = 0;
    bool                       m_decided     = false; // fired, streaming, armed, or nothing to fire
    bool                       m_streaming   = false; // three up/down driving the overview
    double                     m_streamY     = 0;     // average finger y the last update was sent at
    bool                       m_armedClose  = false; // 4:down past threshold, awaiting release confirmation
    double                     m_closeStartY = 0;
    double                     m_lastCloseDy = 0;
    double                     m_maxCloseDy  = 0;

    static STouchDecision claim() {
        return {.kind = STouchDecision::CLAIM};
    }

    void reset(uint32_t timeMs) {
        m_mode        = MODE_IDLE;
        m_firstMs     = timeMs;
        m_decided     = false;
        m_streaming   = false;
        m_streamY     = 0;
        m_peak        = 0;
        m_armedClose  = false;
        m_closeStartY = 0;
        m_lastCloseDy = 0;
        m_maxCloseDy  = 0;
        m_vel.clear();
    }

    size_t activeCount() const {
        size_t c = 0;
        for (const auto& [_, f] : m_fingers)
            if (!f.resting)
                ++c;
        return c;
    }

    std::pair<double, double> travel() const {
        double dx = 0, dy = 0;
        size_t c = 0;
        for (const auto& [_, f] : m_fingers) {
            if (f.resting)
                continue;
            dx += f.x - f.x0;
            dy += f.y - f.y0;
            ++c;
        }
        return c == 0 ? std::pair{0.0, 0.0} : std::pair{dx / c, dy / c};
    }

    double averageY() const {
        double y = 0;
        size_t c = 0;
        for (const auto& [_, f] : m_fingers) {
            if (f.resting)
                continue;
            y += f.y;
            ++c;
        }
        return c == 0 ? 0.0 : y / c;
    }

    double startY() const {
        double y = 0;
        size_t c = 0;
        for (const auto& [_, f] : m_fingers) {
            if (f.resting)
                continue;
            y += f.y0;
            ++c;
        }
        return c == 0 ? 0.0 : y / c;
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
        // Check CANCEL_APP before early-returning for a dropped finger: the deciding
        // motion often arrives on the 3rd/4th finger whose down was dropped, yet the
        // earlier live fingers still need wl_touch.cancel.
        if (kind == STouchDecision::CANCEL_APP && hasUncancelledLive()) {
            m_cancel = true;
            m_cancelledIds.insert(m_live.begin(), m_live.end());
        }
        if (isDown)
            m_dropped.erase(id); // a new touch with this id
        else if (m_dropped.contains(id)) {
            if (isUp)
                m_dropped.erase(id);
            return true;
        }
        bool drop = kind != STouchDecision::PASS;
        if (isUp && m_live.contains(id))
            drop = false;
        if (!drop && isDown)
            m_live.insert(id);
        if (drop && isDown)
            m_dropped.insert(id);
        if (!drop && isUp) {
            m_live.erase(id);
            m_cancelledIds.erase(id);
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
        m_cancelledIds.clear();
        m_cancel = false;
    }

  private:
    bool hasUncancelledLive() const {
        for (int32_t liveId : m_live)
            if (!m_cancelledIds.contains(liveId))
                return true;
        return false;
    }

    std::set<int32_t> m_live;         // fingers Hyprland got a down for and no up yet
    std::set<int32_t> m_dropped;      // fingers whose down Hyprland never got
    std::set<int32_t> m_cancelledIds; // live fingers already covered by a sent touch.cancel
    bool              m_cancel = false;
};

} // namespace
