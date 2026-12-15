#!/bin/bash
# usage: layout.sh LAYOUT THEME LIST2D(true|false) OUTDIR [SCRIPT]
# Writes settings.json for one run, then drives desmume with SCRIPT
# (default scripts/scroll.txt). EMU is the folder holding drive.sh,
# launcher.nds (DLDI-patched for R4) and sd/.
EMU=${EMU:-$(dirname "$0")}
cat > "$EMU/sd/_pico/settings.json" <<J
{
  "romBrowserLayout": "$1",
  "theme": "$2",
  "refreshLevel": ${REFRESH:-0},
  "romBrowserList2D": $3,
  "lastUsedFilePath": "${START_FILE:-/Games/Mario Kart DS.nds}",
  "screenSaverMinutes": 0
}
J
cd "$EMU" && timeout 120 ./drive.sh "${5:-scripts/scroll.txt}" "$4"
