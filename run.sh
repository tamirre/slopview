#!/bin/bash
# Build and run slopview. Arguments go to it: a folder, or a model file (relative paths are
# from where you are, not from here).
#
#   ./run.sh ~/headhunter/assets
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
# Under WSL, draw with the real GPU (Mesa's d3d12 driver) instead of the slow software
# renderer, llvmpipe.
if [ -e /dev/dxg ] && [ -z "$GALLIUM_DRIVER" ]; then export GALLIUM_DRIVER=d3d12; fi
"$HERE/build.sh" >/dev/null
exec "$HERE/bin/slopview" "$@"
