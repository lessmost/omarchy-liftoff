-- Touch screen gestures, read by liftoff.lua when the plugin is loaded at a
-- config reload, and by load.sh right after it loads the plugin at login (the
-- config is read before that, when the plugin's functions are not there yet).
-- Three or four fingers anywhere, plus opt-in single-finger inward edge swipes.
-- Three up opens the overview following the fingers; while open, three down
-- pulls it smoothly closed. Four down arms with a haptic tick and commits on
-- release (pull back to cancel). Your own bindings (including edge zones such
-- as edge:right.middle) go in ~/.config/hypr/liftoff-touch.lua, read after
-- these, and survive setup.sh on.
if hl.plugin.liftoff.touch_bind then
  local t = hl.plugin.liftoff
  t.touch_config({
    multi_travel = 60,
    multi_window = 150,
    edge_strip = 28,
    edge_travel = 45,
    haptics = true,
  })
  t.touch_bind("3:down", 'hl.dsp.exec_cmd("omarchy-menu toggle root")')
  t.touch_bind("3:left", 'hl.dsp.focus({ workspace = "e-1" })')
  t.touch_bind("3:right", 'hl.dsp.focus({ workspace = "e+1" })')
  t.touch_bind("4:down", "hl.dsp.window.close()")
  t.touch_bind("4:left", "hl.dsp.window.cycle_next({ next = false })")
  t.touch_bind("4:right", "hl.dsp.window.cycle_next()")
  t.touch_bind("4:up", 'hl.dsp.exec_cmd("superwhisper record")')
end

local mine = (os.getenv("XDG_CONFIG_HOME") or (os.getenv("HOME") .. "/.config")) .. "/hypr/liftoff-touch.lua"
local f = io.open(mine, "r")
if f then
  f:close()
  dofile(mine)
end
