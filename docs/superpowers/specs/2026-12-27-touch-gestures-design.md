# Touch gestures for Omarchy on a tablet (fork of omarchy-liftoff)

Date: 2026-12-27
Fork: https://github.com/lessmost/omarchy-liftoff (upstream: itskaitou/omarchy-liftoff, MIT)
Target: Lenovo Legion Tab Gen 5 (TB323FU), Omarchy 4.6.3, Hyprland 0.57.2 (Lua config), aarch64

## Revision 2026-12-27: no edge gestures, no bar guard (owner-approved, supersedes the edge and bar-guard parts below)

Testing on the tablet showed edge zones fight Omarchy: a claimed bottom zone kept
the autohidden dock from coming up, a top zone swallowed bar taps, and a
multi-finger swipe starting near an edge was taken as an edge swipe or a
multi-finger swipe depending on where the first finger landed. Since a claimed
touch cannot be given back (no replay on 0.57), edge recognition is removed. Only
three- and four-finger swipes, anywhere on the screen, are gestures. One and two
fingers always go to the app untouched, and so do the bar and the dock.

Owner's priorities: overview, close window, switch workspace, switch window.

| Gesture | Action |
|---|---|
| Three fingers up | Open the overview, following the fingers (not rebindable) |
| Four fingers down | Close the focused window |
| Three fingers left / right | Previous / next workspace |
| Four fingers left / right | Previous / next window |
| Three fingers down | Omarchy menu |
| Four fingers up | Start or stop dictation (`superwhisper record`) |

While the overview is open no gesture acts; a tap there closes it. Five fingers or more do nothing. A finger count is fixed
when the third finger lands within 150 ms of the first; the app gets a touch
cancel when a gesture fires or the overview starts following. The overview
follows the fingers after about 20 px of mostly-upward travel, once 50 ms have
passed for a fourth finger to land.

The bar guard was dropped by the owner: it could only revert a drag after the
fact. Taps on the bar and the dock are no longer touched by the plugin at all.

## Intent

The owner uses Omarchy on a tablet, mostly by touch, often with no keyboard. Today
every Omarchy action that matters (switching workspaces, the window overview,
switching and closing windows, the Omarchy menu) needs a keyboard shortcut. The
goal is to do those by touch, the way a tablet OS does: swipes in from the
screen edges and multi-finger swipes, with the overview following the fingers.

Liftoff already provides a live overview of every workspace and window, driven
by a trackpad three-finger swipe through a small native Hyprland plugin.
Hyprland's own gestures only cover trackpads, not touch screens. This fork adds
touch-screen gestures to that same native plugin and a bar guard, and keeps the
rest of liftoff as it is.

## Goals

1. Touch gestures, recognized by the compositor for the whole screen:

   | Gesture | Action |
   | :--- | :--- |
   | Swipe up from the bottom edge | Open the liftoff overview, following the finger (same feel as the trackpad swipe) |
   | Swipe right from the left edge | Previous workspace |
   | Swipe left from the right edge | Next workspace |
   | Four fingers down, anywhere | Open the Omarchy menu (what `SUPER + SPACE` does) |
   | Three fingers left / right, anywhere | Previous / next window on the current workspace |
   | Three fingers down, anywhere | Close the focused window |

2. Edges follow the screen as the user sees it: after a rotation (portrait 0 or
   landscape 1, switched by the existing `rotate-toggle`), "bottom" is the bottom
   of the rotated picture.
3. A touch that becomes one of these gestures is taken away from the app under
   it (the app sees no scroll or tap from it). A touch that does not become one
   reaches the app normally.
4. The gesture-to-action mapping is configurable by the user in a file, without
   rebuilding.
5. Bar guard: remember the Omarchy bar's position and widget layout; if a
   touch drag moves the bar to another edge or drags widgets around or off the
   bar, put it back within a second or two. `bar-unlock` lets the owner change
   the bar on purpose; `bar-lock` records the new layout.

## Non-goals

- Pinch zoom, rotation gestures, automatic rotation (the tablet has no usable
  rotation sensor under Arch).
- Gestures on the lock screen.
- A new overview UI. Liftoff's overview is used as is.
- Disabling the bar's drag in Omarchy's own code (it would be overwritten by
  every `omarchy update`).

## Anti-goals (would make it a failure even if it works)

- Normal touch use gets worse: taps or scrolls near the edges are eaten, or
  scrolling with one or two fingers is delayed noticeably.
- A crash in our code takes Hyprland down. The recognizer must not throw and
  must fail closed (pass touches through) on anything unexpected.
- Upstream fixes can no longer be merged because our changes are spread across
  liftoff's files.

## Constraints

- Hyprland 0.57.2 plugin API. The event bus (`/usr/include/hyprland/src/event/EventBus.hpp`)
  has cancellable `m_events.input.touch.{down,motion,up,cancel}`. Liftoff's
  `native/main.cpp` already listens to `m_events.gesture.swipe.*` and sets
  `info.cancelled = true` to claim events; touch uses the same mechanism.
- Hyprland config is Lua. Liftoff exposes `hl.plugin.liftoff.*` Lua functions
  with `HyprlandAPI::addLuaFunction`; new configuration follows that pattern.
- The overview is opened and driven from the native plugin by posting
  `liftoffswipe` events on Hyprland's socket2 with messages `begin`,
  `update,<px up>,<ms>` and `end,<cancelled>,<ms>` (see `native/Swipe.hpp` and
  `HyprDesktop.qml`). A bottom-edge swipe must drive the overview through these
  same messages.
- The native plugin is built on the tablet by `native/load.sh` (cmake, gcc,
  Hyprland headers are installed) and rebuilt at login after a Hyprland update.
  Our code builds with the same CMakeLists.
- Screen: one built-in panel `DSI-1`, 1904x3040 native (portrait), scale 2,
  transform 0 or 1, 120 Hz. Touch device: `NVTCapacitiveTouchScreen`; pen:
  `NVTCapacitivePen` (pen input is not a gesture source).
- Things already on the screen edges: the Omarchy bar at the top (26 logical px,
  draggable), the Omarchy dock at the bottom, and the on-screen keyboard (wvkbd,
  overlay layer, bottom) which `osk-auto` shows while Omarchy popups are open.
- The Omarchy bar's drag starts after a 200 ms hold or 4 px of movement and
  writes `bar.position` / `bar.layout` to `~/.config/omarchy/shell.json`
  (`/usr/share/omarchy/shell/plugins/bar/Bar.qml`, `BarModel.js`). There is no
  setting to turn it off.

## Approaches considered

Where the overview comes from:

| | Trade-off |
| :--- | :--- |
| Install upstream liftoff unchanged, a separate gesture plugin calls it | Least work; depends on a third party; two plugins |
| **Fork liftoff and add our features to the fork (chosen)** | One plugin under the owner's control; upstream fixes can still be merged if our changes stay in new files |
| Copy liftoff into a new plugin of our own | One plugin, but ~3000 lines of UI to maintain alone with no way to take upstream fixes |

How touch gestures are recognized:

| | Trade-off |
| :--- | :--- |
| **Our own code in the native Hyprland plugin (chosen)** | Sees every touch, can claim it so apps don't also get it, can drive the overview with the finger; C++, and a bug can crash Hyprland |
| hyprgrass (third-party Hyprland plugin) | No recognizer to write; another third party, self-described alpha, Lua-config support unverified, can't drive the overview with the finger |
| Userspace: edge strips as shell layer surfaces + an evdev reader daemon | Can't crash Hyprland; multi-finger touches can't be taken from the app (a three-finger swipe also scrolls the page), edge strips eat touch area |

## Decisions made with the owner

- Fork on GitHub at `lessmost/omarchy-liftoff`, cloned to
  `the fork checkout`, `upstream` remote
  set to itskaitou. One plugin.
- Gesture set as in Goals; the menu is four fingers down because a swipe down
  from the top edge conflicts with the bar's drag.
- Bar guard is part of this plugin, with `bar-lock` / `bar-unlock`.
- Install on the tablet from the fork.

## Calls made for the owner (to check)

- Plugin id stays `itskaitou.liftoff`, the command stays `liftoff`, the Lua
  namespace stays `hl.plugin.liftoff`: renaming would touch most files and make
  upstream merges painful. It is installed from the fork, so `omarchy plugin
  update` follows the fork.
- Our work goes on the fork's `main`; upstream is merged with
  `git merge upstream/main`.
- New code lives in new files; existing files get only small hooks:
  - `native/Touch.hpp`: the recognizer, pure logic with no Hyprland types, like `Swipe.hpp`.
  - `native/tests/touch.cpp`: its tests, run by ctest.
  - `native/main.cpp`: listeners for the touch events, and new Lua functions.
  - `BarGuard.qml`: the bar guard, instantiated from `Liftoff.qml`.
  - `bin/bar-lock`, `bin/bar-unlock`; `setup.sh on` links them next to `liftoff`.
  - `native/liftoff.lua`: the default gesture bindings.
- Configuration is in Lua, through new `hl.plugin.liftoff.*` calls, in the
  `liftoff.lua` that `setup.sh` installs, overridable from the user's own Hypr
  config. An action is a string that is either `liftoff:overview` (handled
  natively through the swipe messages) or a Hyprland dispatcher expression run
  as the user's config would run it.
- Default actions: workspace `e-1` / `e+1`; `cyclenext prev` / `cyclenext`;
  close the active window; the Omarchy menu by running `omarchy-menu toggle root`.
- Edge zone width: about 12 logical px from the edge; a swipe counts after it
  moves about 40 logical px inward, mostly perpendicular to the edge.
  Multi-finger: all fingers down within about 150 ms, then about 60 logical px
  of movement in one direction. These are starting values, tuned on the device.
- The bottom edge zone is above the dock and the on-screen keyboard in the
  sense that a touch starting in the zone is ours first; if it does not become
  an upward swipe it is passed on.
- While the overview is open, only "close the overview" (three fingers down, or
  a bottom-edge swipe up) is active; see "While the overview is open".
- The bar guard reverts every change to the bar while locked, and pauses and
  re-locks around `omarchy update`; see "Bar guard behavior".

## How claiming touches should behave

A touch that starts in an edge zone, or a touch that is the third or later
finger, makes the recognizer "undecided". While undecided, the down and motion
events are held back from the app. When the gesture is recognized, the held
events are dropped and the action runs. When it is ruled out (moved the wrong
way, lifted early, or held without moving past a short timeout), the held events
are delivered to the app in order, so a tap or a scroll near an edge still works.

One and two finger touches that start away from the edges are never held.

If replaying held touch events turns out not to be possible through the plugin
API, the owner has decided: **go straight to the fallback, without stopping to
ask.** The fallback:

- Touches that start in an edge zone are always claimed, with no replay. A tap
  that lands in the 12 px zone is lost. Keep the zones as narrow as tuning
  allows.
- One- and two-finger touches away from the edges reach the app at once, as
  before.
- When a three- or four-finger gesture is recognized, the app's touches are
  cancelled (the `wl_touch.cancel` path / `input.touch.cancel`). Any touch down
  the app already received therefore ends without a tap.

The builder checks replay first, with a small probe on the tablet, records the
result in the plan, and builds whichever design applies.

## While the overview is open

Without a keyboard, the overview must be both usable and closable by touch.

- A tap on a window or a workspace chooses it, as a click does today. Qt Quick
  turns an unhandled touch into a mouse press and release, so liftoff's
  `MouseArea`s should already respond. The builder checks this on the device.
  If they don't, the smallest fix is accepting touch in the existing handlers,
  not a new UI.
- Three fingers down closes the overview, the touch version of the trackpad's
  "swipe down". Another swipe up from the bottom edge also closes it.
- While the overview is open, the window gestures (three fingers left, right and
  down as close-window) and the workspace edge swipes are off. Only "close the
  overview" is active. This keeps a hidden window from being closed. The
  recognizer needs an "overview open" mode, fed by the same lease the shell
  already renews through `hl.plugin.liftoff.set_open`.
- Dragging a window inside the overview is a one-finger drag. Liftoff already
  handles it with the mouse, and it is not a gesture of ours.

## Bar guard behavior

- `bar-lock` copies the current `bar.position` and `bar.layout` from
  `shell.json` into a lock file under `~/.config/omarchy/`; it is created on
  first install from the current bar.
- While locked, when `shell.json` changes and either value differs from the
  lock, the guard writes the locked values back through Omarchy's own shell
  config path (as `omarchy bar` does), not by editing the file underneath it.
- `bar-unlock` removes the lock; nothing is guarded until `bar-lock` runs again.
- Other parts of `shell.json` (dock, idle, widget options) are never touched.
- While locked, every change to `bar.position` or `bar.layout` is reverted,
  whatever made it: a drag, or `omarchy bar move/put/position`. The guard does
  not try to tell drags apart from other changes. To change the bar on purpose,
  run `bar-unlock` first.
- Exception: while `omarchy update` runs (its update lock is held or the
  `omarchy-update` process is alive), the guard pauses. When the update ends,
  it records the bar as the update left it as the new lock and sends a short
  notification. A migration is therefore never fought or looped on.
- The current bar on the tablet already has the world clock (`omarchy.elsewhen`)
  removed, at the owner's request. The first lock captures that state.

## Installing on the tablet

From the fork, the way liftoff documents it:
`omarchy plugin add https://github.com/lessmost/omarchy-liftoff.git --enable`,
then `~/.config/omarchy/plugins/itskaitou.liftoff/setup.sh on`. `cmake` is
already installed. The tablet is reachable as `$TABLET` over SSH
(commands that use the Omarchy environment need `bash -lc`).

## Left to the builder

- The recognizer's internal structure, its exact thresholds after tuning, and
  how it maps touch coordinates to the monitor's logical, rotated space.
- The Lua function names and argument shape for binding gestures.
- How the bar guard watches `shell.json` (Omarchy's shell config signal or a
  file watch) and how it detects that its own write caused a change.
- Test cases, beyond: each gesture recognized, each ruled out and replayed,
  rotation 0 and 1, a two-finger scroll never held.
