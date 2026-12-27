#!/usr/bin/env bash
# Build and test on the tablet, where Hyprland's headers are.
#   tools/tablet.sh sync           copy this checkout to the tablet
#   tools/tablet.sh test           build the native plugin and its tests there, run ctest
#   tools/tablet.sh build          build just the plugin
#   tools/tablet.sh probe|unprobe  load or unload the throwaway touch probe
# TABLET=user@host overrides the target. The work on the tablet is in tablet-remote.sh.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
tablet=${TABLET:?set TABLET to user@host of the tablet}
dest=src/omarchy-liftoff

case "${1:-}" in
sync) rsync -a --delete --exclude build --exclude .git --exclude .superpowers "$here/" "$tablet:$dest/" ;;
test | build | probe | unprobe) ssh -o BatchMode=yes "$tablet" bash -l "$dest/tools/tablet-remote.sh" "$1" ;;
*) echo "Usage: tools/tablet.sh sync|test|build|probe|unprobe" >&2; exit 2 ;;
esac
