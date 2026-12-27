#pragma once

#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <algorithm>

#include "Swipe.hpp"

// What to do with touches on the touch screen. No Hyprland types in here, so it
// can be tested without a compositor. Positions are logical pixels of the picture
// as the user sees it (rotation already applied).
//
// A touch sequence runs from the first finger down to the last finger up and is
// one of:
//   EDGE         the first finger landed in an edge zone: swipe in from an edge
//   MULTI        a third finger landed soon after the first: a multi-finger swipe
//   PASSTHROUGH  anything else: the app gets it untouched
//
// Replay mode holds edge touches and gives them back (RELEASE) when they turn out
// not to be a swipe. Fallback mode (no replay) claims them outright. Multi-finger
// gestures cancel the touches the app already got (CANCEL_APP) when they fire.

enum class eGesture : uint8_t { EDGE_BOTTOM_UP, EDGE_LEFT_IN, EDGE_RIGHT_IN, THREE_LEFT, THREE_RIGHT, THREE_DOWN, FOUR_DOWN };

inline std::optional<eGesture> gestureFromName(std::string_view name) {
    if (name == "edge:bottom:up")
        return eGesture::EDGE_BOTTOM_UP;
    if (name == "edge:left:in")
        return eGesture::EDGE_LEFT_IN;
    if (name == "edge:right:in")
        return eGesture::EDGE_RIGHT_IN;
    if (name == "3:left")
        return eGesture::THREE_LEFT;
    if (name == "3:right")
        return eGesture::THREE_RIGHT;
    if (name == "3:down")
        return eGesture::THREE_DOWN;
    if (name == "4:down")
        return eGesture::FOUR_DOWN;
    return std::nullopt;
}

// A touch position as Hyprland 0.57 delivers it (0-1, already in the picture as
// shown, whatever the monitor transform: see the probe results in the plan) to
// logical pixels of that picture. The transform is taken so a Hyprland that stops
// rotating for us has one place to change.
inline std::pair<double, double> toLogical(double nx, double ny, int /*transform*/, double logicalW, double logicalH) {
    return {std::clamp(nx, 0.0, 1.0) * logicalW, std::clamp(ny, 0.0, 1.0) * logicalH};
}

struct STouchConfig {
    double   edgePx = 12, edgeTravelPx = 40, multiTravelPx = 60;
    uint32_t multiWindowMs = 150;
};

struct STouchDecision {
    enum eKind : uint8_t { PASS, HOLD, CLAIM, RELEASE, CANCEL_APP } kind = PASS; // RELEASE: deliver what was held
    std::optional<eGesture>    fired;                                            // run the bound action once
    std::optional<std::string> overviewMessage;                                  // "begin" / "update,..." / "end,..."
};

class CTouch {
  public:
    // the overview starts following the finger after this much travel, as on the trackpad
    static constexpr double LOCK_PX = CSwipe::LOCK_PX;

    void setConfig(const STouchConfig& c) {
        m_cfg = c;
    }
    void setScreen(double w, double h) {
        m_w = w;
        m_h = h;
    }
    void setReplay(bool replay) {
        m_replay = replay;
    }
    void setOverviewOpen(bool open) {
        m_overview = open;
    }

    STouchDecision down(int32_t id, double x, double y, uint32_t timeMs) {
        if (m_fingers.empty())
            reset(timeMs);
        m_fingers[id] = {x, y, x, y};
        const auto count = m_fingers.size();

        if (count == 1) {
            m_edge = edgeAt(x, y);
            m_mode = m_edge == EDGE_NONE ? MODE_PASSTHROUGH : MODE_EDGE;
            return m_mode == MODE_EDGE ? pending() : STouchDecision{};
        }
        if (m_mode == MODE_EDGE)
            return m_released ? STouchDecision{} : pending();
        if (m_mode == MODE_MULTI)
            return {.kind = STouchDecision::CLAIM};
        if (count >= 3 && timeMs - m_firstMs <= m_cfg.multiWindowMs) {
            m_mode = MODE_MULTI;
            return {.kind = STouchDecision::CLAIM};
        }
        return {};
    }

    STouchDecision motion(int32_t id, double x, double y, uint32_t timeMs) {
        auto it = m_fingers.find(id);
        if (it == m_fingers.end())
            return {};
        const double prevY = it->second.y;
        it->second.x       = x;
        it->second.y       = y;

        if (m_mode == MODE_EDGE)
            return edgeMotion(it->second, prevY, timeMs);
        if (m_mode == MODE_MULTI)
            return multiMotion();
        return {};
    }

    STouchDecision up(int32_t id, uint32_t timeMs) {
        if (m_fingers.erase(id) == 0)
            return {};
        STouchDecision d;
        if (m_mode == MODE_EDGE && !m_released) {
            d.kind = STouchDecision::CLAIM;
            if (m_streaming && m_fingers.empty()) {
                d.overviewMessage = CSwipe::finished(false, timeMs);
                m_streaming       = false;
            } else if (m_replay && !m_decided) {
                d.kind     = STouchDecision::RELEASE; // a tap, or a swipe that never got going
                m_released = true;
            }
        } else if (m_mode == MODE_MULTI)
            d.kind = STouchDecision::CLAIM;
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
    enum eMode : uint8_t { MODE_IDLE, MODE_EDGE, MODE_MULTI, MODE_PASSTHROUGH };
    enum eEdge : uint8_t { EDGE_NONE, EDGE_BOTTOM, EDGE_LEFT, EDGE_RIGHT };
    struct SFinger {
        double x0, y0, x, y;
    };

    STouchConfig               m_cfg;
    double                     m_w = 0, m_h = 0;
    bool                       m_replay = false, m_overview = false;
    std::map<int32_t, SFinger> m_fingers;
    eMode                      m_mode      = MODE_IDLE;
    eEdge                      m_edge      = EDGE_NONE;
    uint32_t                   m_firstMs   = 0;
    bool                       m_decided   = false; // fired, streaming or given up on: nothing more to recognize
    bool                       m_streaming = false; // bottom swipe driving the overview
    bool                       m_released  = false; // replay: handed back to the app

    void reset(uint32_t timeMs) {
        m_mode    = MODE_IDLE;
        m_edge    = EDGE_NONE;
        m_firstMs = timeMs;
        m_decided = m_streaming = m_released = false;
    }

    eEdge edgeAt(double x, double y) const {
        if (m_w <= 0 || m_h <= 0)
            return EDGE_NONE;
        if (y >= m_h - m_cfg.edgePx)
            return EDGE_BOTTOM;
        if (m_overview) // the sides are the overview's while it is up
            return EDGE_NONE;
        if (x <= m_cfg.edgePx)
            return EDGE_LEFT;
        if (x >= m_w - m_cfg.edgePx)
            return EDGE_RIGHT;
        return EDGE_NONE;
    }

    STouchDecision pending() const {
        return {.kind = m_replay ? STouchDecision::HOLD : STouchDecision::CLAIM};
    }

    STouchDecision edgeMotion(const SFinger& f, double prevY, uint32_t timeMs) {
        if (m_released)
            return {};
        STouchDecision d{.kind = STouchDecision::CLAIM};
        if (m_streaming) {
            d.overviewMessage = CSwipe::moved(f.y - prevY, timeMs); // trackpad convention: up is negative
            return d;
        }
        if (m_decided)
            return d;

        const double inward = m_edge == EDGE_BOTTOM ? f.y0 - f.y : m_edge == EDGE_LEFT ? f.x - f.x0 : f.x0 - f.x;
        const double along  = m_edge == EDGE_BOTTOM ? std::abs(f.x - f.x0) : std::abs(f.y - f.y0);
        const bool   across = inward > 0 && inward >= 2 * along;

        if (m_edge == EDGE_BOTTOM && !m_overview) {
            if (std::hypot(inward, along) < LOCK_PX)
                return pending();
            if (across) {
                m_streaming = m_decided = true;
                d.overviewMessage       = CSwipe::started();
                return d;
            }
            return giveUp();
        }
        if (inward >= m_cfg.edgeTravelPx && across) {
            m_decided = true;
            d.fired   = m_edge == EDGE_BOTTOM ? eGesture::EDGE_BOTTOM_UP : m_edge == EDGE_LEFT ? eGesture::EDGE_LEFT_IN : eGesture::EDGE_RIGHT_IN;
            return d;
        }
        if (std::hypot(inward, along) >= m_cfg.edgeTravelPx)
            return giveUp();
        return pending();
    }

    // not a swipe in: replay hands it back, the fallback keeps it
    STouchDecision giveUp() {
        m_decided = true;
        if (m_replay) {
            m_released = true;
            return {.kind = STouchDecision::RELEASE};
        }
        return {.kind = STouchDecision::CLAIM};
    }

    STouchDecision multiMotion() {
        STouchDecision d{.kind = STouchDecision::CLAIM};
        if (m_decided || m_fingers.empty())
            return d;
        double dx = 0, dy = 0;
        for (const auto& [_, f] : m_fingers) {
            dx += f.x - f.x0;
            dy += f.y - f.y0;
        }
        dx /= m_fingers.size();
        dy /= m_fingers.size();
        if (std::max(std::abs(dx), std::abs(dy)) < m_cfg.multiTravelPx)
            return d;

        m_decided         = true;
        const auto count  = m_fingers.size();
        const bool down   = std::abs(dy) > std::abs(dx) && dy > 0;
        const bool across = std::abs(dx) > std::abs(dy);
        std::optional<eGesture> g;
        if (count == 3 && down)
            g = eGesture::THREE_DOWN;
        else if (count == 3 && across && !m_overview)
            g = dx < 0 ? eGesture::THREE_LEFT : eGesture::THREE_RIGHT;
        else if (count >= 4 && down && !m_overview)
            g = eGesture::FOUR_DOWN;
        if (g) {
            d.kind  = STouchDecision::CANCEL_APP;
            d.fired = g;
        }
        return d;
    }
};
