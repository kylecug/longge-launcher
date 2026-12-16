#!/bin/sh
# Runs the GBA page's UI code (ui::, UiList, pages::, the dialogs) on a PC with
# a scripted key sequence and writes demo.mp4 (60 fps, with the key sounds).
# Run from the repo root: tools/ui-preview/build.sh path/to/cjk.nft2
# Needs g++ with -m32 and ffmpeg.
set -e
S=arm9/source; G=$S/gbaSlot; O=${TMPDIR:-/tmp}/ui-preview
mkdir -p $O
gcc -m32 -O2 -c common/core/mini-printf.c -Icommon -o $O/mp.o
g++ -m32 -O2 -std=gnu++20 -DUI_HOST -Itools/ui-preview -I$S -I$G -I$G/ui -Icommon -w tools/ui-preview/demo.cpp \
    $G/ui/Ui.cpp $G/ui/UiCanvas.cpp $G/ui/UiList.cpp $G/ui/UiDialogs.cpp $G/GbaPages.cpp $G/GbaText.cpp \
    $S/gui/font/nitroFont2.cpp $O/mp.o -o $O/demo
$O/demo $O/video.rgb $O/sound.raw "$1"
ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgb24 -s 256x396 -r 60 -i $O/video.rgb -f s16le -ar 16384 -ac 1 -i $O/sound.raw \
    -vf scale=512:792:flags=neighbor -c:v libx264 -pix_fmt yuv420p -crf 16 -c:a aac -b:a 96k -ar 44100 -shortest demo.mp4
echo demo.mp4
