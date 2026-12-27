# Touch Gestures and Bar Guard Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add touch-screen gestures (edge swipes, three/four-finger swipes) and a bar guard to the liftoff fork, and install it on the TB323FU tablet.

**Architecture:** A pure, compositor-free recognizer (`native/Touch.hpp`, tested like `Swipe.hpp`) is fed by listeners on Hyprland 0.57's cancellable `m_events.input.touch.*` in `native/main.cpp`. It claims touches that become gestures, runs bound actions, and drives the overview through the existing `liftoffswipe` messages. The bar guard is a QML component inside the liftoff overlay; its comparison logic lives in a pure JS library tested with `node --test`.

**Tech Stack:** C++26 (Hyprland plugin API 0.57.2, CMake), QML (Quickshell / Omarchy shell 4.6.3), JavaScript (`node --test`), bash.

**Spec:** `docs/superpowers/specs/2026-12-27-touch-gestures-design.md`

## Global Constraints

- Hyprland 0.57.2, Lua config; Omarchy 4.6.3; aarch64. Native code builds only on the tablet (`$TABLET`); the PC has no Hyprland headers.
- Plugin id `itskaitou.liftoff`, command `liftoff`, Lua namespace `hl.plugin.liftoff` stay unchanged.
- Our code goes in new files; existing files get small hooks only.
- Recognizer: no Hyprland types, never throws; on anything unexpected it passes touches through.
- Starting values: edge zone 12 logical px; edge swipe counts after 40 px inward, mostly perpendicular; multi-finger: all fingers down within 150 ms, then 60 px in one direction. Tuned on the device.
- Default bindings: bottom-up → overview; left-in → workspace `e-1`; right-in → workspace `e+1`; three left/right → `cyclenext prev` / `cyclenext`; three down → close active window; four down → `omarchy-menu toggle root`.
- Overview open: only "close the overview" (three down, or bottom-up) is active.
- Edges follow the rotated picture (`DSI-1` transform 0 or 1).
- Replay fallback (owner's decision): if held touches cannot be replayed, claim edge-zone touches outright and cancel the app's touches when a multi-finger gesture fires. No stop to ask.
- Bar guard: reverts any change to `bar.position` / `bar.layout` while locked; pauses during `omarchy update` and re-locks after it with a notification; never touches other keys.
- On the tablet, Omarchy commands over SSH need `bash -lc`.

## Review Focus

1. A one-finger tap or scroll that starts inside an edge zone but goes nowhere (or along the edge): with replay it reaches the app; with the fallback it is lost, but only within 12 px of the edge. Owner: Task 2 (`tap_in_edge_zone_is_released`), Task 4 manual check.
2. Two-finger scroll or pinch anywhere: never held, never delayed. Owner: Task 2 (`two_fingers_never_held`).
3. A third finger lands after the first two already moved (scrolling, then a stray touch): not a three-finger gesture; the two-finger scroll is not cancelled. Owner: Task 2 (`late_third_finger_is_not_a_gesture`).
4. Rotation changes mid-session: edges follow at once, with no stale mapping. Owner: Task 3 tests and Task 4 manual check after `rotate-toggle`.
5. The shell dies or restarts while the overview is open: the lease runs out and gestures return to normal. Owner: Task 2 (`overview_mode_follows_lease`).

---

### Task 1: Device dev loop and probe

Establish building and testing on the tablet, and answer three unknowns before the recognizer is wired.

**Files:**
- Create: `tools/tablet.sh`
- Create: `native/tests/touchprobe.cpp` (throwaway plugin, `EXCLUDE_FROM_ALL`, like `tests/probe.cpp`)
- Modify: `native/CMakeLists.txt` (add `touchprobe` target)
- Modify: this plan, appending a "Probe results" section

**Interfaces:**
- Produces: `tools/tablet.sh sync|test|build|probe` (rsyncs the repo to `~/src/omarchy-liftoff` on the tablet, then runs cmake/ctest or builds and `hyprctl plugin load`s the probe). Probe results recorded in this plan, used by Tasks 3 and 4.

- [ ] **Step 1:** Write `tools/tablet.sh`. `sync` uses `rsync -a --delete --exclude build --exclude .git`; `test` runs `cmake -S native -B build && cmake --build build && ctest --test-dir build --output-on-failure` remotely; `probe` builds target `touchprobe` and loads it with `hyprctl plugin load`, unloading any previous probe first.
- [ ] **Step 2:** Run `tools/tablet.sh sync && tools/tablet.sh test`. Expected: the existing `swipe` test passes on the tablet.
- [ ] **Step 3:** Write `touchprobe.cpp`. It listens to `m_events.input.touch.down/motion/up/cancel`, logs each event's fields (id, time, position as delivered, device) to `/tmp/touchprobe.log`, and logs the focused monitor's transform and logical size. Second mode, toggled by a Lua function `hl.plugin.touchprobe.hold(bool)`: cancel every down/motion, keep them, and on up re-inject them through `g_pInputManager` (the same entry points Hyprland calls for real events), guarding against handling its own re-injected events.
- [ ] **Step 4:** Run `tools/tablet.sh probe`, tap the four corners in transform 0 and again after `rotate-toggle` (transform 1). Record: the coordinate space of `pos` (0–1 normalized? native panel orientation or rotated?), and the formula to logical rotated pixels.
- [ ] **Step 5:** With hold mode on, tap a button in an app and scroll a page. Record whether held-then-replayed events act as a normal tap and scroll. This decides **replay** or **fallback** for Task 4.
- [ ] **Step 6:** Verify the dispatch expressions on the tablet with `hyprctl eval`: previous/next workspace, `cyclenext` forward/back, close active window, `hl.dsp.global("liftoff:toggle")`. Record the exact Lua expressions that work.
- [ ] **Step 7:** Unload the probe, append "Probe results" to this plan, commit `tools/tablet.sh`, the probe and the CMake target.

```bash
git add tools/tablet.sh native/tests/touchprobe.cpp native/CMakeLists.txt docs/superpowers/plans/2026-12-27-touch-gestures.md
git commit -m "tools: tablet build loop and a touch probe"
```

### Task 2: The recognizer

**Files:**
- Create: `native/Touch.hpp`
- Create: `native/tests/touch.cpp`
- Modify: `native/CMakeLists.txt` (`add_executable(touch-test tests/touch.cpp)`, `add_test(NAME touch ...)`)

**Interfaces:**
- Produces, in `native/Touch.hpp` (logical rotated pixels in, decisions out):

```cpp
enum class eGesture : uint8_t { EDGE_BOTTOM_UP, EDGE_LEFT_IN, EDGE_RIGHT_IN, THREE_LEFT, THREE_RIGHT, THREE_DOWN, FOUR_DOWN };
std::optional<eGesture> gestureFromName(std::string_view); // "edge:bottom:up", "edge:left:in", "edge:right:in",
                                                           // "3:left", "3:right", "3:down", "4:down"
struct STouchConfig { double edgePx = 12, edgeTravelPx = 40, multiTravelPx = 60; uint32_t multiWindowMs = 150; };
struct STouchDecision {
    enum eKind : uint8_t { PASS, HOLD, CLAIM, RELEASE, CANCEL_APP } kind = PASS; // RELEASE: deliver what was held
    std::optional<eGesture>    fired;           // run the bound action once
    std::optional<std::string> overviewMessage; // "begin" / "update,<px up>,<ms>" / "end,<cancelled>,<ms>"
};
class CTouch {
  public:
    void setConfig(const STouchConfig&);
    void setScreen(double w, double h);   // logical, rotated
    void setReplay(bool);                 // false = fallback: edge touches CLAIM, multi-finger fires CANCEL_APP
    void setOverviewOpen(bool open);      // caller passes CSwipe::isOpen(now)
    STouchDecision down(int32_t id, double x, double y, uint32_t timeMs);
    STouchDecision motion(int32_t id, double x, double y, uint32_t timeMs);
    STouchDecision up(int32_t id, uint32_t timeMs);
    STouchDecision cancel();              // touch.cancel from the device: forget everything, PASS
};
```

Bottom-edge swipe while closed streams the overview with `CSwipe::started()`, `CSwipe::moved(dy, ms)` (finger moving up is negative `dy`, as on the trackpad) and `CSwipe::finished(cancelled, ms)`; it fires no `eGesture`. While the overview is open, bottom-up and three-down both fire `EDGE_BOTTOM_UP` / `THREE_DOWN` and the caller maps either to closing the overview.

- [ ] **Step 1: Write the failing tests** in `native/tests/touch.cpp`, same `OK()` macro style as `tests/swipe.cpp`, screen 952×1520, default config, replay on unless named:
  - `bottom_up_streams_overview`: down at (476, 1515), motion to y 1470 → `begin`; to 1400 → `update,115.000,…`-style positive px up; up → `end,0,…`; every decision `CLAIM`; no `fired`.
  - `left_in_fires_previous`: down (5, 700), motion to x 50 → fired `EDGE_LEFT_IN`, `CLAIM`. Mirror test `right_in_fires_next` from x 948.
  - `edge_along_edge_is_released`: down (5, 700), motion to (8, 760) → `RELEASE`.
  - `tap_in_edge_zone_is_released`: down (5, 700), up without motion → `RELEASE`.
  - `fallback_edge_touch_is_claimed`: `setReplay(false)`, same tap → `CLAIM`, never `RELEASE`.
  - `away_from_edge_passes`: one finger at (476, 700) → `PASS` on down, motion, up.
  - `two_fingers_never_held`: two downs at the center 10 ms apart and motion → all `PASS`.
  - `three_down_fires_close`: three downs within 150 ms, all move +70 px in y → fired `THREE_DOWN`.
  - `three_sideways_fires_cycle`: as above with −70 px x → `THREE_LEFT`; +70 → `THREE_RIGHT`.
  - `four_down_fires_menu`: four fingers, +70 px y → `FOUR_DOWN`, not `THREE_DOWN`.
  - `late_third_finger_is_not_a_gesture`: two fingers move 30 px, then a third lands 300 ms later and all move → no `fired`; the two-finger events stayed `PASS`.
  - `fallback_multi_finger_cancels_app`: `setReplay(false)`, three-finger down swipe → the deciding decision is `CANCEL_APP` with `fired == THREE_DOWN`.
  - `overview_open_only_close`: `setOverviewOpen(true)`; left-in → no fire (`RELEASE`); three-left → no fire; three-down → `THREE_DOWN`; bottom-up → fired `EDGE_BOTTOM_UP`, no stream.
  - `overview_mode_follows_lease`: `setOverviewOpen(true)` then `setOverviewOpen(false)` → left-in fires again.
  - `device_cancel_resets`: mid-gesture `cancel()` → `PASS`; a fresh tap afterwards behaves normally.
  - `gesture_names_parse`: each of the seven names parses; `"edge:top:down"` and `""` → `nullopt`.
- [ ] **Step 2:** Run `tools/tablet.sh sync && tools/tablet.sh test`. Expected: `touch` fails to compile (no `Touch.hpp`).
- [ ] **Step 3:** Implement `native/Touch.hpp` to the interface above. One state machine per touch sequence (first down to last up): IDLE → EDGE(edge) or MULTI(count) or PASSTHROUGH. "Mostly perpendicular" means the inward component is at least twice the along-edge component when the travel threshold is crossed. Multi-finger direction locks on the average motion of all fingers once it passes `multiTravelPx`.
- [ ] **Step 4:** Run `tools/tablet.sh test`. Expected: `touch` and `swipe` pass.
- [ ] **Step 5: Commit**

```bash
git add native/Touch.hpp native/tests/touch.cpp native/CMakeLists.txt
git commit -m "native: a touch gesture recognizer"
```

### Task 3: Touch coordinates to the rotated picture

**Files:**
- Modify: `native/Touch.hpp` (add the mapping function)
- Modify: `native/tests/touch.cpp`

**Interfaces:**
- Produces: `std::pair<double, double> toLogical(double nx, double ny, int transform, double logicalW, double logicalH);` taking the device position in the form Task 1 recorded and returning logical rotated pixels for `CTouch`.

- [ ] **Step 1:** Add tests `maps_transform_0` and `maps_transform_1` from the four corner readings recorded in Task 1's probe results (each corner maps to the matching corner of the rotated picture: 952×1520 for 0, 1520×952 for 1). Add `maps_transform_2_3` by symmetry.
- [ ] **Step 2:** Run `tools/tablet.sh test`. Expected: the new tests fail.
- [ ] **Step 3:** Implement `toLogical` per the recorded formula.
- [ ] **Step 4:** Run `tools/tablet.sh test`. Expected: all pass.
- [ ] **Step 5:** Commit: `git commit -am "native: map touches to the rotated picture"`.

### Task 4: Wire touch into the native plugin

**Files:**
- Modify: `native/main.cpp` (listeners, actions, Lua functions; keep the change to one block plus registration lines)
- Modify: `native/liftoff.lua` (default bindings)

**Interfaces:**
- Consumes: `CTouch`, `toLogical`, `gestureFromName` (Tasks 2–3); `g_swipe.isOpen(now())`, `send()` (existing); the Lua expressions recorded in Task 1.
- Produces, for Lua config:
  - `hl.plugin.liftoff.touch_bind(name, action)` → true, or `luaL_error` on an unknown name. `action` is `"liftoff:overview"` or a Lua dispatch expression string run with `hl.dispatch(...)` as the user's config would; `""` unbinds.
  - `hl.plugin.liftoff.touch_config({ edge = 12, edge_travel = 40, multi_travel = 60, multi_window = 150 })`, all keys optional.
  - `hl.plugin.liftoff.touch_enable(bool)`.

- [ ] **Step 1:** In `main.cpp`, listen to `m_events.input.touch.down/motion/up/cancel` only for the touch screen device (not the pen). On each event: refresh `setScreen` and the transform from the focused monitor, map with `toLogical`, call `CTouch`, then act on the decision: `CLAIM`/`HOLD` → `info.cancelled = true` (and keep the event if `HOLD`); `RELEASE` → re-inject the kept events in order by the method Task 1 proved (skipped entirely in fallback mode); `CANCEL_APP` → send the app a touch cancel for its live touches; `overviewMessage` → `send(*msg)`; `fired` → run the bound action, mapping `EDGE_BOTTOM_UP`/`THREE_DOWN` to `liftoff:toggle` while the overview is open. Set `setReplay` from Task 1's result. Every path is wrapped so an exception passes the event through.
- [ ] **Step 2:** Register `touch_bind`, `touch_config`, `touch_enable` next to the existing `addLuaFunction` calls.
- [ ] **Step 3:** In `native/liftoff.lua`, inside the existing `if hl.plugin and hl.plugin.liftoff then` branch, bind the seven defaults from Global Constraints with the expressions from Task 1.
- [ ] **Step 4:** `tools/tablet.sh sync && tools/tablet.sh test`, then on the tablet `bash -lc '~/src/omarchy-liftoff/setup.sh on'` (dev copy). Expected: "Ready." and `hyprctl plugin list` shows liftoff.
- [ ] **Step 5: Manual check on the tablet**, each in transform 0 and 1:
  - bottom-up: overview follows the finger and opens; release early → it falls back
  - tap a window in the overview → goes there; three down or bottom-up → overview closes
  - left-in / right-in → previous / next workspace
  - three left / right → window cycles; three down → active window closes
  - four down → Omarchy menu opens
  - tap a button within 12 px of an edge: works (replay) or is lost (fallback); a tap 20 px from the edge always works
  - two-finger scroll in Chrome: smooth, no delay
  - `hyprctl reload` → gestures still work (bindings re-applied from `liftoff.lua`)
- [ ] **Step 6:** Tune thresholds with `touch_config` until the manual check passes; write the final values into `liftoff.lua` and `STouchConfig` defaults.
- [ ] **Step 7:** Commit: `git commit -am "native: touch gestures, bound from Lua"`.

### Task 5: Bar guard

**Files:**
- Create: `lib/BarGuard.js`
- Create: `BarGuard.qml`
- Create: `bin/bar-lock`, `bin/bar-unlock`
- Modify: `Liftoff.qml` (instantiate `BarGuard { shell: root.shell }`, one block)
- Modify: `setup.sh` (`on` links `bin/bar-lock` and `bin/bar-unlock` into `~/.local/bin` the way it links `liftoff`, and runs `bar-lock` if no lock exists; `off` removes the links, keeps the lock file)
- Modify: `tests/lib.test.mjs` (load `BarGuard.js`)

**Interfaces:**
- Lock file: `~/.config/omarchy/liftoff-bar-lock.json` = `{ "position": <string>, "layout": <object> }`.
- `lib/BarGuard.js` (`.pragma library`):
  - `snapshot(config) -> { position, layout }` (deep copies of `config.bar.position`, `config.bar.layout`)
  - `differs(config, lock) -> bool` (compares by stable JSON of both values)
  - `restore(config, lock) -> config` (returns `config` with only `bar.position` and `bar.layout` replaced)
- `BarGuard.qml`: `property var shell`; reacts to shell config changes; while a lock file exists and no update is running, if `differs` then `shell.mutateShellConfig(c => restore(c, lock))`. Ignores the change its own write causes. While `omarchy-update` runs (checked with a `Process` running `pgrep -x omarchy-update` when a change arrives), it waits; when the update ends, it writes `snapshot(config)` to the lock file and calls `omarchy-notification-send` with a one-line message.
- `bin/bar-lock`: writes the snapshot of the current `shell.json` to the lock file (Python 3, as `bin/liftoff` uses). `bin/bar-unlock`: removes the lock file.

- [ ] **Step 1: Write the failing tests** in `tests/lib.test.mjs`:
  - `bar guard: snapshot copies, not references`: mutate the snapshot, the config is unchanged.
  - `bar guard: same bar does not differ`, including the same layout with keys in another order.
  - `bar guard: a moved bar differs` (`position` `top` → `left`) and `a dragged-off widget differs` (one id removed from `layout.centerEnd`).
  - `bar guard: restore touches only the bar`: `dock`, `idle` and widget options stay byte-identical; `bar.background` is kept.
- [ ] **Step 2:** Run `node --test tests/*.test.mjs`. Expected: the new tests fail.
- [ ] **Step 3:** Implement `lib/BarGuard.js`, `BarGuard.qml`, `bin/bar-lock`, `bin/bar-unlock`, and the `Liftoff.qml` / `setup.sh` hooks.
- [ ] **Step 4:** Run `node --test tests/*.test.mjs`. Expected: all pass.
- [ ] **Step 5: Manual check on the tablet:** run `bar-lock`; drag the bar to the left edge → it returns to the top within 2 s; drag the weather widget off → it comes back; `bar-unlock`, move a widget with `omarchy bar move`, it stays; `bar-lock` again; `shell.json`'s `dock` and `idle` are unchanged throughout.
- [ ] **Step 6:** Commit:

```bash
git add lib/BarGuard.js BarGuard.qml bin/bar-lock bin/bar-unlock Liftoff.qml setup.sh tests/lib.test.mjs
git commit -m "bar guard: put the Omarchy bar back after a stray drag"
```

### Task 6: Install from the fork and document

**Files:**
- Modify: `README.md` (a "Touch screen" section: the gesture table, `touch_bind` / `touch_config` examples, `bar-lock` / `bar-unlock`, the fork's install command)

- [ ] **Step 1:** Write the README section.
- [ ] **Step 2:** Run `node --test tests/*.test.mjs` on the PC and `tools/tablet.sh test` on the tablet. Expected: all pass.
- [ ] **Step 3:** Commit and push to the fork: `git commit -am "README: touch screen" && git push origin main`.
- [ ] **Step 4:** On the tablet, remove the dev install (`~/src/omarchy-liftoff/setup.sh off`), then install from the fork: `bash -lc 'omarchy plugin add https://github.com/lessmost/omarchy-liftoff.git --enable && ~/.config/omarchy/plugins/itskaitou.liftoff/setup.sh on'`. Expected: "Ready."
- [ ] **Step 5:** Repeat Task 4's manual check list and Task 5's, once, on the installed copy; then log out and in, and confirm the plugin loads and gestures work.
- [ ] **Step 6:** Record in `../tb323fu-omarchy-install-plan.md` (stage 9b table) that gestures and the bar guard come from the fork, with the install and `setup.sh` commands.

## Probe results (Task 1, 2026-12-27, on the tablet)

- **Coordinates:** `ITouch::SDownEvent::pos` / `SMotionEvent::pos` are normalized 0–1, x to the right, y down, **already in the rotated picture's space**: Hyprland applies `input:touchdevice:transform` before the event bus. Portrait corners came in as TL (0.08, 0.06), TR (0.95, 0.04), BR (0.93, 0.97), BL (0.06, 0.97); landscape (transform 1) as TL (0.05, 0.10), TR (0.96, 0.10), BR (0.95, 0.93), BL (0.07, 0.92). So `toLogical` is `(nx * W, ny * H)` with the monitor's rotated logical size, as long as the touch transform matches the monitor's (`rotate-toggle` keeps them together).
- **Replay:** holding events and re-injecting them through `g_pInputManager->onTouchDown/onTouchMove/onTouchUp` is mechanically possible (21 sequences replayed, no crash), but replayed taps do not reliably act: a held tap on the dock's browser icon did not launch Chrome; the same tap with the probe unloaded did. **→ fallback mode**, as the owner decided: `setReplay(false)`.
- **Cancel:** `SeatManager::sendTouchCancel()` exists for `CANCEL_APP`.
- **Actions** (Lua, Hyprland 0.57.2, as Omarchy's own bindings use them): previous / next workspace `hl.dsp.focus({ workspace = "e-1" })` / `hl.dsp.focus({ workspace = "e+1" })`; window cycle `hl.dsp.window.cycle_next({ next = false })` / `hl.dsp.window.cycle_next()`; close `hl.dsp.window.close()`; menu `hl.dsp.exec_cmd("omarchy-menu toggle root")`; overview toggle `hl.dsp.global("liftoff:toggle")`. Lua code can be run from the plugin with the config manager's `eval(code)`.
- Touch device name as Hyprland reports it: `nvtcapacitivetouchscreen` (the pen is a separate tablet device and never reaches these events).

## Revision (2026-12-27, after the first manual check)

The spec's "Revision 2026-12-27" replaces edge gestures with center-only
multi-finger gestures. Task 4 continues with: the recognizer loses edge zones,
HOLD/RELEASE and replay; gestures become `3:up` (overview stream), `3:down`,
`3:left`, `3:right`, `4:down`, `4:left`, `4:right`; `touch_config` keeps
`multi_travel` and `multi_window`. Defaults: `3:down` menu, `4:down` close,
`3:left`/`3:right` workspace `e-1`/`e+1`, `4:left`/`4:right` window cycle. `4:up`
runs `superwhisper record`. With the overview open nothing fires. Task 5 (bar
guard) was skipped by the owner.
