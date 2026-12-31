#pragma once

// Touch screen gestures: Hyprland's touch events in, CTouch's decisions out.
// Included once, from main.cpp, which hands over what the overview needs.
//
//   hl.plugin.liftoff.touch_bind(name, action)  name: "3:down".."4:right" or "edge:<side>.<part>"
//                                               action: "liftoff:overview", a Lua dispatcher
//                                               expression, or "" to unbind
//   hl.plugin.liftoff.touch_config({ multi_travel = 60, multi_window = 150,
//                                    edge_strip = 28, edge_travel = 45,
//                                    haptics = true, haptic_ms = 16, haptic_mag = 0x5000 })
//   hl.plugin.liftoff.touch_enable(bool)

#include <array>
#include <cstdio>
#include <functional>
#include <string>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

#include <hyprland/src/config/ConfigManager.hpp>
#include <hyprland/src/config/lua/ConfigManager.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/devices/ITouch.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/managers/SeatManager.hpp>
#include <hyprland/src/managers/SessionLockManager.hpp>
#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>

#include "Haptics.hpp"
#include "Touch.hpp"

// Everything here has internal linkage: a static inside an inline function would
// be a GNU unique symbol, and a plugin loaded after an unload would then find the
// old plugin's state (and crash Hyprland).
namespace TouchInput { namespace {

    inline constexpr const char* OVERVIEW = "liftoff:overview";

    struct SState {
        CTouch                                                      touch;
        STouchConfig                                                cfg;
        CHaptics                                                    haptics;
        bool                                                        hapticsEnabled = true;
        uint16_t                                                    hapticMs       = 16;
        uint16_t                                                    hapticMag      = 0x5000;
        std::array<std::string, 7>                                  actions;     // by eGesture
        std::array<std::string, static_cast<size_t>(eEdgeZone::COUNT)> edgeActions; // by eEdgeZone
        bool                                                        enabled = true;
        bool                                                        debug   = false; // log to /tmp/liftoff-touch.log
        CAppTouches                                                 app;
        std::function<bool()>                                       overviewOpen;
        std::function<void(std::string&&)>                          send;
        CHyprSignalListener                                         down, motion, up, cancel;
    };

    inline SState& state() {
        static SState s;
        return s;
    }

    inline void log(const char* fmt, auto... args) {
        if (FILE* f = std::fopen("/tmp/liftoff-touch.log", "a")) {
            std::fprintf(f, fmt, args...);
            std::fputc('\n', f);
            std::fclose(f);
        }
    }

    // ext-session-lock is up: no liftoff gesture may act on what is behind it.
    inline bool sessionLocked() {
        return g_pSessionLockManager && g_pSessionLockManager->isSessionLocked();
    }

    // Follow the lock before every touch event; locking ends a running overview swipe.
    inline void syncLock() {
        auto& s = state();
        if (const auto d = s.touch.setLocked(sessionLocked()); d.overviewMessage && s.send)
            s.send(std::string{*d.overviewMessage});
    }

    // True if monitor-local logical (lx, ly) lands inside a mapped wvkbd layer surface,
    // so typing or swiping keys near an edge never triggers an edge gesture.
    inline bool inWvkbdLayer(double lx, double ly) {
        const auto monitor = Desktop::focusState() ? Desktop::focusState()->monitor() : nullptr;
        if (!monitor)
            return false;
        const auto     mbox = monitor->logicalBox();
        const Vector2D globalPos{mbox.x + lx, mbox.y + ly};
        for (const auto& layer : monitor->m_layerSurfaceLayers) {
            for (const auto& ls : layer) {
                if (!Desktop::View::validMapped(ls))
                    continue;
                if (ls->m_namespace != "wvkbd")
                    continue;
                if (ls->m_geometry.containsPoint(globalPos))
                    return true;
            }
        }
        return false;
    }

    // Run a Lua dispatcher expression as the user's config would, once this event is done.
    inline void run(std::string action) {
        if (action.empty() || !g_pEventLoopManager)
            return;
        if (action == OVERVIEW)
            action = "hl.dsp.global(\"liftoff:toggle\")";
        g_pEventLoopManager->doLater([action] {
            // A gesture that fired just before the lock came up does not run behind it.
            if (sessionLocked()) {
                if (state().debug)
                    log("run %s -> skipped, session locked", action.c_str());
                return;
            }
            // Checked by type() rather than dynamic_cast, so it never depends on
            // RTTI matching across the plugin boundary.
            auto& mgr = Config::mgr();
            if (!mgr || mgr->type() != Config::CONFIG_LUA) {
                if (state().debug)
                    log("run %s -> no Lua config", action.c_str());
                return;
            }
            const auto err = static_cast<Config::Lua::CConfigManager*>(mgr.get())->eval("hl.dispatch(" + action + ")");
            if (state().debug)
                log("run %s -> %s", action.c_str(), err ? err->c_str() : "ok");
        });
    }

    inline void refresh() {
        auto& s = state();
        s.touch.setOverviewOpen(s.overviewOpen && s.overviewOpen());
        const auto monitor = Desktop::focusState() ? Desktop::focusState()->monitor() : nullptr;
        if (monitor) {
            const auto box = monitor->logicalBox();
            s.touch.setScreen(box.w, box.h);
        }
    }

    inline std::pair<double, double> logical(const Vector2D& pos) {
        const auto monitor = Desktop::focusState() ? Desktop::focusState()->monitor() : nullptr;
        if (!monitor)
            return {0, 0};
        const auto box = monitor->logicalBox();
        return toLogical(pos.x, pos.y, monitor->m_transform, box.w, box.h);
    }

    // Returns whether Hyprland should drop the event. `id` is the touch it is about.
    inline bool act(const STouchDecision& d, int32_t id, bool isDown, bool isUp) {
        auto& s = state();
        if (d.overviewMessage)
            s.send(std::string{*d.overviewMessage});
        if (d.haptic)
            s.haptics.play(*d.haptic);
        if (s.debug)
            log("touch %d%s kind=%d fired=%d edge=%d%s%s", id, isDown ? " down" : isUp ? " up" : "", (int)d.kind, d.fired ? (int)*d.fired : -1,
                d.edgeFired ? (int)*d.edgeFired : -1, d.overviewMessage ? " " : "", d.overviewMessage ? d.overviewMessage->c_str() : "");
        if (d.fired)
            run(s.actions[static_cast<size_t>(*d.fired)]);
        if (d.edgeFired)
            run(s.edgeActions[static_cast<size_t>(*d.edgeFired)]);

        const bool drop = s.app.drop(d.kind, id, isDown, isUp);
        if (s.app.cancelNeeded() && g_pSeatManager)
            g_pSeatManager->sendTouchCancel();
        return drop;
    }

    inline int luaBind(lua_State* L) {
        const std::string name   = luaL_checkstring(L, 1);
        const std::string action = luaL_optstring(L, 2, "");
        auto&             s      = state();
        if (const auto g = gestureFromName(name)) {
            s.actions[static_cast<size_t>(*g)] = action;
            lua_pushboolean(L, true);
            return 1;
        }
        if (const auto ez = edgeZoneFromName(name)) {
            s.edgeActions[static_cast<size_t>(*ez)] = action;
            s.touch.setEdgeZoneEnabled(*ez, !action.empty());
            lua_pushboolean(L, true);
            return 1;
        }
        return luaL_error(L, "liftoff.touch_bind: unknown gesture '%s'", name.c_str());
    }

    inline int luaConfig(lua_State* L) {
        luaL_checktype(L, 1, LUA_TTABLE);
        auto& s   = state();
        auto  num = [&](const char* key, auto& into, double lo, double hi) {
            lua_getfield(L, 1, key);
            if (lua_isnumber(L, -1)) {
                const double v = lua_tonumber(L, -1);
                if (std::isfinite(v) && v >= lo)
                    into = static_cast<std::remove_reference_t<decltype(into)>>(std::clamp(v, lo, hi));
            }
            lua_pop(L, 1);
        };
        num("multi_travel", s.cfg.multiTravelPx, 10.0, 400.0);
        num("multi_window", s.cfg.multiWindowMs, 20.0, 1000.0);
        num("edge_strip", s.cfg.edgeStripPx, 4.0, 200.0);
        num("edge_travel", s.cfg.edgeTravelPx, 10.0, 400.0);
        s.touch.setConfig(s.cfg);

        lua_getfield(L, 1, "haptics");
        if (lua_isboolean(L, -1))
            s.hapticsEnabled = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        num("haptic_ms", s.hapticMs, 1.0, 200.0);
        num("haptic_mag", s.hapticMag, 1.0, 65535.0);
        s.haptics.configure(s.hapticsEnabled, s.hapticMs, s.hapticMag);

        lua_pushboolean(L, true);
        return 1;
    }

    // hl.plugin.liftoff.touch_debug(bool): log decisions and actions to /tmp/liftoff-touch.log
    inline int luaDebug(lua_State* L) {
        state().debug = lua_toboolean(L, 1);
        return 0;
    }

    inline int luaEnable(lua_State* L) {
        auto& s   = state();
        s.enabled = lua_toboolean(L, 1);
        if (const auto d = s.touch.cancel(); d.overviewMessage && s.send)
            s.send(std::string{*d.overviewMessage}); // an overview swipe in progress ends cancelled
        return 0;
    }

    inline bool init(HANDLE handle, std::function<bool()> overviewOpen, std::function<void(std::string&&)> send) {
        auto& s        = state();
        s.overviewOpen = std::move(overviewOpen);
        s.send         = std::move(send);
        s.touch.setConfig(s.cfg);
        s.touch.cancel();
        s.app.reset();
        s.haptics.init();

        if (!HyprlandAPI::addLuaFunction(handle, "liftoff", "touch_bind", luaBind) || !HyprlandAPI::addLuaFunction(handle, "liftoff", "touch_config", luaConfig) ||
            !HyprlandAPI::addLuaFunction(handle, "liftoff", "touch_enable", luaEnable) ||
            !HyprlandAPI::addLuaFunction(handle, "liftoff", "touch_debug", luaDebug))
            return false;

        // Every touch device: the pen is a tablet device and never comes through here.
        auto& t = Event::bus()->m_events.input.touch;
        s.down  = t.down.listen([](const ITouch::SDownEvent& e, Event::SCallbackInfo& info) {
            try {
                auto& s = state();
                if (!s.enabled) {
                    info.cancelled = s.app.drop(STouchDecision::PASS, e.touchID, true, false);
                    return;
                }
                syncLock();
                refresh();
                const auto [x, y] = logical(e.pos);
                const bool onOsk  = inWvkbdLayer(x, y);
                if (s.debug && onOsk)
                    log("touch %d down (%.1f, %.1f) inside wvkbd layer", e.touchID, x, y);
                info.cancelled = act(s.touch.down(e.touchID, x, y, e.timeMs, onOsk), e.touchID, true, false);
            } catch (...) {}
        });
        s.motion = t.motion.listen([](const ITouch::SMotionEvent& e, Event::SCallbackInfo& info) {
            try {
                auto& s = state();
                if (!s.enabled) {
                    info.cancelled = s.app.drop(STouchDecision::PASS, e.touchID, false, false);
                    return;
                }
                syncLock();
                const auto [x, y] = logical(e.pos);
                info.cancelled    = act(s.touch.motion(e.touchID, x, y, e.timeMs), e.touchID, false, false);
            } catch (...) {}
        });
        s.up = t.up.listen([](const ITouch::SUpEvent& e, Event::SCallbackInfo& info) {
            try {
                auto& s = state();
                if (!s.enabled) {
                    info.cancelled = s.app.drop(STouchDecision::PASS, e.touchID, false, true);
                    return;
                }
                syncLock();
                info.cancelled = act(s.touch.up(e.touchID, e.timeMs), e.touchID, false, true);
            } catch (...) {}
        });
        s.cancel = t.cancel.listen([](const ITouch::SCancelEvent&, Event::SCallbackInfo&) {
            try {
                auto& s = state();
                const auto d = s.touch.cancel();
                if (d.overviewMessage)
                    s.send(std::string{*d.overviewMessage});
                s.app.reset();
            } catch (...) {}
        });
        return true;
    }

    inline void exit() {
        auto& s = state();
        s.down.reset();
        s.motion.reset();
        s.up.reset();
        s.cancel.reset();
        s.haptics.shutdown();
        s.touch.cancel();
        s.app.reset();
        s.overviewOpen = nullptr;
        s.send         = nullptr;
    }

}} // namespace TouchInput
