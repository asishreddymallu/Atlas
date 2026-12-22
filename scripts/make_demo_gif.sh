#!/usr/bin/env bash
# Makes the README's demo GIF, docs/images/demo_load_use.gif: the five-stage
# pipeline (hazard detection + forwarding) stepping
# examples/scheduler/load_use_original.s, with the pipeline timing grid
# explaining its load-use stall.
#
#   ./scripts/make_demo_gif.sh [output.gif]
#
# It builds atlas_demo_capture (tools/demo_capture/) in build-demo/ with
# -DATLAS_DEMO_CAPTURE=ON, runs it on Qt's offscreen platform with its own
# empty settings (so the default theme, not yours), and encodes the frames
# with ffmpeg, which must be installed. The frames are kept in a temporary
# directory that is removed on exit.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUTPUT="${1:-${REPO_ROOT}/docs/images/demo_load_use.gif}"
PROGRAM="${REPO_ROOT}/examples/scheduler/load_use_original.s"
GIF_WIDTH=1024

command -v ffmpeg > /dev/null || { echo "ffmpeg is not installed" >&2; exit 1; }

cmake -S "${REPO_ROOT}" -B "${REPO_ROOT}/build-demo" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DATLAS_DEMO_CAPTURE=ON > /dev/null
# Six jobs: an unlimited parallel build can run a laptop out of memory.
cmake --build "${REPO_ROOT}/build-demo" --target atlas_demo_capture -j 6 > /dev/null

WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}"' EXIT
mkdir -p "${WORK}/run" "${WORK}/config" "${WORK}/frames"

# The run directory holds the window's vm_state/; the config directory
# keeps the capture away from the user's own settings.
(cd "${WORK}/run" &&
    QT_QPA_PLATFORM=offscreen XDG_CONFIG_HOME="${WORK}/config" \
        "${REPO_ROOT}/build-demo/atlas_demo_capture" "${PROGRAM}" "${WORK}/frames" > /dev/null \
        2> >(grep -v 'propagateSizeHints' >&2))

# One palette for the whole GIF; each frame keeps its own duration (vfr).
ffmpeg -loglevel error -y -f concat -safe 0 -i "${WORK}/frames/frames.txt" \
    -vf "scale=${GIF_WIDTH}:-1:flags=lanczos,split[a][b];[a]palettegen=stats_mode=full[p];[b][p]paletteuse=dither=none" \
    -fps_mode vfr -loop 0 "${OUTPUT}"

FRAMES=$(grep -c '^duration' "${WORK}/frames/frames.txt")
SECONDS_TOTAL=$(awk '/^duration/ { s += $2 } END { print s }' "${WORK}/frames/frames.txt")
echo "${OUTPUT}: ${FRAMES} frames, ${SECONDS_TOTAL} s, $(du -h "${OUTPUT}" | cut -f1)"
