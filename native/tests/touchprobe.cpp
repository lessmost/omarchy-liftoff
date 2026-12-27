// Test only: what touch events look like on this device, and whether a plugin can
// hold them back and deliver them later. Logs to /tmp/touchprobe.log.
//   hl.plugin.touchprobe.hold(true)  keep every touch until its last finger lifts,
//                                    then deliver all of it at once
extern "C" {
#include <lauxlib.h>
#include <lua.h>
}
#include <cstdio>
#include <variant>
#include <vector>

#include <hyprland/src/devices/ITouch.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>

using Held = std::variant<ITouch::SDownEvent, ITouch::SMotionEvent, ITouch::SUpEvent>;

static CHyprSignalListener g_down, g_motion, g_up, g_cancel;
static bool                g_hold = false, g_replaying = false;
static std::vector<Held>   g_held;
static SP<ITouch>          g_device;
static int                 g_fingers = 0;

static void log(const char* fmt, auto... args) {
    if (FILE* f = std::fopen("/tmp/touchprobe.log", "a")) {
        std::fprintf(f, fmt, args...);
        std::fputc('\n', f);
        std::fclose(f);
    }
}

static void replay() {
    g_replaying = true;
    for (auto& e : g_held) {
        if (auto* d = std::get_if<ITouch::SDownEvent>(&e))
            g_pInputManager->onTouchDown(*d);
        else if (auto* m = std::get_if<ITouch::SMotionEvent>(&e))
            g_pInputManager->onTouchMove(*m, g_device);
        else if (auto* u = std::get_if<ITouch::SUpEvent>(&e))
            g_pInputManager->onTouchUp(*u, g_device);
    }
    g_replaying = false;
    log("replayed %zu events", g_held.size());
    g_held.clear();
}

static int luaHold(lua_State* L) {
    g_hold = lua_toboolean(L, 1);
    log("hold %d", g_hold);
    return 0;
}

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    HyprlandAPI::addLuaFunction(handle, "touchprobe", "hold", luaHold);
    auto& t = Event::bus()->m_events.input.touch;
    g_down  = t.down.listen([](const ITouch::SDownEvent& e, Event::SCallbackInfo& info) {
        log("down id=%d t=%u pos=%.4f,%.4f dev=%s replay=%d", e.touchID, e.timeMs, e.pos.x, e.pos.y, e.device ? e.device->m_hlName.c_str() : "-", g_replaying);
        if (g_replaying || !g_hold)
            return;
        g_device = e.device;
        ++g_fingers;
        g_held.emplace_back(e);
        info.cancelled = true;
    });
    g_motion = t.motion.listen([](const ITouch::SMotionEvent& e, Event::SCallbackInfo& info) {
        if (g_replaying || !g_hold)
            return;
        g_held.emplace_back(e);
        info.cancelled = true;
    });
    g_up = t.up.listen([](const ITouch::SUpEvent& e, Event::SCallbackInfo& info) {
        log("up id=%d t=%u replay=%d", e.touchID, e.timeMs, g_replaying);
        if (g_replaying || !g_hold)
            return;
        g_held.emplace_back(e);
        info.cancelled = true;
        if (--g_fingers <= 0) {
            g_fingers = 0;
            replay();
        }
    });
    g_cancel = t.cancel.listen([](const ITouch::SCancelEvent& e, Event::SCallbackInfo&) { log("cancel id=%d", e.touchID); });
    log("probe loaded");
    return {.name = "touchprobe", .description = "test only", .author = "lessmost", .version = "0"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    g_held.clear();
    g_device.reset();
}
