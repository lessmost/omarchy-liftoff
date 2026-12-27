#!/usr/bin/env bash
# Runs on the tablet, called by tools/tablet.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
export XDG_RUNTIME_DIR=/run/user/$(id -u)
HYPRLAND_INSTANCE_SIGNATURE=$(ls "$XDG_RUNTIME_DIR/hypr" | head -1)
export HYPRLAND_INSTANCE_SIGNATURE

configure() { cmake -S native -B build -DCMAKE_BUILD_TYPE=Release >/dev/null; }
loaded=/tmp/touchprobe.loaded

unprobe() {
  if [[ -f $loaded ]] && hyprctl plugin list | grep -q '^Plugin touchprobe'; then
    hyprctl plugin unload "$(cat "$loaded")"
  fi
  rm -f "$loaded"
}

case "$1" in
test)
  configure
  cmake --build build -j8 2>&1 | tail -20
  ctest --test-dir build --output-on-failure
  ;;
build)
  configure
  cmake --build build -j8 --target liftoff 2>&1 | tail -20
  ;;
probe)
  configure
  cmake --build build -j8 --target touchprobe 2>&1 | tail -20
  unprobe
  so=/tmp/touchprobe-$(date +%s).so
  install -m755 build/touchprobe.so "$so"
  hyprctl plugin load "$so" && echo "$so" >"$loaded"
  ;;
unprobe) unprobe ;;
esac
