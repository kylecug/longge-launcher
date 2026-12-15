set -e
T=/opt/wonderful/thirdparty/blocksds/core/tools/ndstool/ndstool
cd /w
$T -x base.nds -9 arm9.bin -7 arm7.bin >/dev/null
i=0
while IFS='|' read -r file title; do
  $T -c "sd/Games/$file.nds" -9 arm9.bin -7 arm7.bin -b icons/$i.bmp "$title" >/dev/null
  i=$((i+1))
done < games.txt
