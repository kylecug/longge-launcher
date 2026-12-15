#!/bin/bash
# usage: drive.sh scriptfile outdir ; script lines: "wait N" | "key K" | "shot NAME" | "click X Y" (DS bottom-screen coords)
export DISPLAY=:99
mkdir -p $2; rm -f $2/*.png
Xvfb :99 -screen 0 600x500x24 >/dev/null 2>&1 &
XV=$!; sleep 1
SDL_AUDIODRIVER=dummy /usr/games/desmume-cli --disable-sound --slot1=R4 --slot1-fat-dir=${EMU:-/home/user/emu}/sd $EXTRA ${EMU:-/home/user/emu}/launcher.nds >${EMU:-/home/user/emu}/desmume.log 2>&1 &
DS=$!; sleep 2
xset -display :99 r off; WID=$(xdotool search --onlyvisible --name . | head -1); xdotool mousemove 590 490
while read -r cmd a b REST; do
  case $cmd in
    wait) sleep $a;;
    key) xdotool windowfocus --sync $WID 2>/dev/null; xdotool getwindowfocus >>/tmp/focus.log; xdotool keydown $a; sleep 0.15; xdotool keyup $a; sleep 0.3;;
    hold) xdotool windowfocus --sync $WID 2>/dev/null; xdotool keydown $a; sleep $b; xdotool keyup $a;;
    drag) xdotool mousemove $((172+a)) $((250+b)) mousedown 1; read -r c d <<< "$REST"; for i in 1 2 3 4 5 6 7 8 9 10; do xdotool mousemove $((172+a+(c-a)*i/10)) $((250+b+(d-b)*i/10)); sleep 0.03; done; xdotool mouseup 1; sleep 0.3;;
    click) xdotool mousemove $((172+a)) $((250+b)) mousedown 1; sleep 0.15; xdotool mouseup 1; sleep 0.3;;
    rec) ffmpeg -nostdin -loglevel error -y -f x11grab -framerate 30 -video_size 256x384 -i :99+172,58 -t $b $2/$a.mp4 & ;;
    shot) ffmpeg -nostdin -loglevel error -y -f x11grab -video_size 256x384 -i :99+172,58 -frames:v 1 $2/$a.png;;
  esac
done < $1
sleep 1; for p in $(jobs -p); do [ $p != $DS ] && [ $p != $XV ] && wait $p; done; kill $DS; kill $XV
