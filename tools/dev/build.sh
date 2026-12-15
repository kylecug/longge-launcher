#!/bin/bash
# Builds LAUNCHER.nds in the same image CI uses. make's own exit code is
# lost in the pipe, so look at the printed errors, not at a "done".
cd "$(dirname "$0")/../.."
docker info >/dev/null 2>&1 || { echo "start dockerd first"; exit 1; }
docker run --rm -v "$PWD":/work -w /work skylyrac/blocksds:slim-v1.16.0 make -j8 2>&1 | grep -E "error|warning:" | head -30
ls -la LAUNCHER.nds
