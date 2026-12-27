-- Touch screen gestures, read by liftoff.lua when the plugin is loaded at a
-- config reload, and by load.sh right after it loads the plugin at login (the
-- config is read before that, when the plugin's functions are not there yet).
-- Touch screen: three or four fingers anywhere. Three up is the overview,
-- following the fingers; while it is open only three down (closing it) acts.
if hl.plugin.liftoff.touch_bind then
  local t = hl.plugin.liftoff
  t.touch_config({ multi_travel = 60, multi_window = 150 })
  t.touch_bind("3:down", 'hl.dsp.exec_cmd("omarchy-menu toggle root")')
  t.touch_bind("3:left", 'hl.dsp.focus({ workspace = "e-1" })')
  t.touch_bind("3:right", 'hl.dsp.focus({ workspace = "e+1" })')
  t.touch_bind("4:down", "hl.dsp.window.close()")
  t.touch_bind("4:left", "hl.dsp.window.cycle_next({ next = false })")
  t.touch_bind("4:right", "hl.dsp.window.cycle_next()")
  t.touch_bind("4:up", 'hl.dsp.exec_cmd("superwhisper record")')
end
