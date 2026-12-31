#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace {

// Twelve screen-edge zones (four sides divided into thirds), inspired by subline.
// A single finger landing in an enabled edge zone starts as PASS so the app sees
// normal taps/scrollbars; only a clear inward swipe (>= travelPx and |inward| >=
// 2*|tangential|) cancels the app's touch and fires the zone's bound action.
enum class eEdgeZone : uint8_t {
    TOP_LEFT,
    TOP_MIDDLE,
    TOP_RIGHT,
    BOTTOM_LEFT,
    BOTTOM_MIDDLE,
    BOTTOM_RIGHT,
    LEFT_TOP,
    LEFT_MIDDLE,
    LEFT_BOTTOM,
    RIGHT_TOP,
    RIGHT_MIDDLE,
    RIGHT_BOTTOM,
    COUNT,
};

inline std::optional<eEdgeZone> edgeZoneFromName(std::string_view name) {
    if (name == "edge:top.left")
        return eEdgeZone::TOP_LEFT;
    if (name == "edge:top.middle")
        return eEdgeZone::TOP_MIDDLE;
    if (name == "edge:top.right")
        return eEdgeZone::TOP_RIGHT;
    if (name == "edge:bottom.left")
        return eEdgeZone::BOTTOM_LEFT;
    if (name == "edge:bottom.middle")
        return eEdgeZone::BOTTOM_MIDDLE;
    if (name == "edge:bottom.right")
        return eEdgeZone::BOTTOM_RIGHT;
    if (name == "edge:left.top")
        return eEdgeZone::LEFT_TOP;
    if (name == "edge:left.middle")
        return eEdgeZone::LEFT_MIDDLE;
    if (name == "edge:left.bottom")
        return eEdgeZone::LEFT_BOTTOM;
    if (name == "edge:right.top")
        return eEdgeZone::RIGHT_TOP;
    if (name == "edge:right.middle")
        return eEdgeZone::RIGHT_MIDDLE;
    if (name == "edge:right.bottom")
        return eEdgeZone::RIGHT_BOTTOM;
    return std::nullopt;
}

struct SEdgeConfig {
    double   stripPx       = 28.0; // ~3.5 mm on 8.8" TB323FU at scale 2
    double   travelPx      = 45.0; // ~5.6 mm inward drag to commit
    double   restMaxMovePx = 12.0; // stationary bezel-thumb tolerance
    uint32_t maxDurationMs = 300;  // swipe must commit within this window from landing
    uint32_t restWindowMs  = 150;  // staying still longer than this disqualifies edge swipe
};

struct SEdgeDecision {
    enum eKind : uint8_t { PASS, DROP, CANCEL_APP } kind = PASS;
    std::optional<eEdgeZone> fired;
};

inline bool isInEdgeStrip(double x, double y, double w, double h, double stripPx) {
    if (w <= 0 || h <= 0 || stripPx <= 0)
        return false;
    return x <= stripPx || x >= w - stripPx || y <= stripPx || y >= h - stripPx;
}

// Horizontal edges (top, bottom) take precedence at corners, matching subline.
inline std::optional<eEdgeZone> edgeZoneAt(double x, double y, double w, double h, double stripPx) {
    if (w <= 0 || h <= 0 || stripPx <= 0)
        return std::nullopt;
    const auto third = [](double pos, double span) -> int {
        const double frac = pos / span;
        if (frac < 1.0 / 3.0)
            return 0;
        if (frac < 2.0 / 3.0)
            return 1;
        return 2;
    };
    if (y <= stripPx) {
        const int t = third(x, w);
        return t == 0 ? eEdgeZone::TOP_LEFT : t == 1 ? eEdgeZone::TOP_MIDDLE : eEdgeZone::TOP_RIGHT;
    }
    if (y >= h - stripPx) {
        const int t = third(x, w);
        return t == 0 ? eEdgeZone::BOTTOM_LEFT : t == 1 ? eEdgeZone::BOTTOM_MIDDLE : eEdgeZone::BOTTOM_RIGHT;
    }
    if (x <= stripPx) {
        const int t = third(y, h);
        return t == 0 ? eEdgeZone::LEFT_TOP : t == 1 ? eEdgeZone::LEFT_MIDDLE : eEdgeZone::LEFT_BOTTOM;
    }
    if (x >= w - stripPx) {
        const int t = third(y, h);
        return t == 0 ? eEdgeZone::RIGHT_TOP : t == 1 ? eEdgeZone::RIGHT_MIDDLE : eEdgeZone::RIGHT_BOTTOM;
    }
    return std::nullopt;
}

class CEdge {
  public:
    void setConfig(const SEdgeConfig& cfg) {
        m_cfg = cfg;
    }
    const SEdgeConfig& config() const {
        return m_cfg;
    }
    void setZoneEnabled(eEdgeZone z, bool enabled) {
        m_enabled[static_cast<size_t>(z)] = enabled;
    }
    bool zoneEnabled(eEdgeZone z) const {
        return m_enabled[static_cast<size_t>(z)];
    }

    bool active() const {
        return m_state != STATE_IDLE;
    }
    bool fired() const {
        return m_state == STATE_FIRED;
    }
    bool owns(int32_t id) const {
        return m_state != STATE_IDLE && m_id == id;
    }

    // Start an edge candidate on a single finger landing in an enabled zone.
    // Always returns PASS on down so the app receives normal taps/scrollbars.
    SEdgeDecision begin(int32_t id, double x, double y, double w, double h, uint32_t timeMs, bool blockedByOsk) {
        abort();
        if (blockedByOsk)
            return {};
        const auto z = edgeZoneAt(x, y, w, h, m_cfg.stripPx);
        if (!z || !zoneEnabled(*z))
            return {};
        m_state  = STATE_CANDIDATE;
        m_id     = id;
        m_zone   = *z;
        m_x0     = x;
        m_y0     = y;
        m_downMs = timeMs;
        return {};
    }

    SEdgeDecision motion(int32_t id, double x, double y, uint32_t timeMs) {
        if (m_state == STATE_IDLE || m_id != id)
            return {};
        if (m_state == STATE_FIRED)
            return {.kind = SEdgeDecision::DROP};

        const uint32_t elapsed = timeMs >= m_downMs ? timeMs - m_downMs : 0;
        if (elapsed > m_cfg.maxDurationMs) {
            abort();
            return {};
        }

        double inward = 0.0, tangential = 0.0;
        switch (m_zone) {
            case eEdgeZone::TOP_LEFT:
            case eEdgeZone::TOP_MIDDLE:
            case eEdgeZone::TOP_RIGHT:
                inward     = y - m_y0;
                tangential = std::abs(x - m_x0);
                break;
            case eEdgeZone::BOTTOM_LEFT:
            case eEdgeZone::BOTTOM_MIDDLE:
            case eEdgeZone::BOTTOM_RIGHT:
                inward     = m_y0 - y;
                tangential = std::abs(x - m_x0);
                break;
            case eEdgeZone::LEFT_TOP:
            case eEdgeZone::LEFT_MIDDLE:
            case eEdgeZone::LEFT_BOTTOM:
                inward     = x - m_x0;
                tangential = std::abs(y - m_y0);
                break;
            case eEdgeZone::RIGHT_TOP:
            case eEdgeZone::RIGHT_MIDDLE:
            case eEdgeZone::RIGHT_BOTTOM:
                inward     = m_x0 - x;
                tangential = std::abs(y - m_y0);
                break;
            case eEdgeZone::COUNT:
                break;
        }

        // Resting thumb on the bezel past restWindowMs without clear movement is not a swipe.
        if (elapsed > m_cfg.restWindowMs && std::hypot(inward, tangential) <= m_cfg.restMaxMovePx) {
            abort();
            return {};
        }
        // Scrollbar drag or outward motion disqualifies immediately so app keeps full control.
        if (inward < -12.0 || (tangential > 16.0 && inward < 2.0 * tangential)) {
            abort();
            return {};
        }
        if (inward >= m_cfg.travelPx && inward >= 2.0 * tangential) {
            m_state = STATE_FIRED;
            return {.kind = SEdgeDecision::CANCEL_APP, .fired = m_zone};
        }
        return {};
    }

    SEdgeDecision up(int32_t id) {
        if (m_state != STATE_IDLE && m_id == id)
            abort();
        return {};
    }

    void abort() {
        m_state = STATE_IDLE;
        m_id    = -1;
    }

  private:
    enum eState : uint8_t { STATE_IDLE, STATE_CANDIDATE, STATE_FIRED };

    SEdgeConfig                                           m_cfg;
    std::array<bool, static_cast<size_t>(eEdgeZone::COUNT)> m_enabled{};
    eState                                                m_state = STATE_IDLE;
    int32_t                                               m_id    = -1;
    eEdgeZone                                             m_zone   = eEdgeZone::RIGHT_MIDDLE;
    double                                                m_x0     = 0.0;
    double                                                m_y0     = 0.0;
    uint32_t                                              m_downMs = 0;
};

} // namespace
