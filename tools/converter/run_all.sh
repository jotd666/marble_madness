#!/bin/sh
# converts every song (or the given ones), renders the arcade reference and compares
cd "$(dirname "$0")"; mkdir -p out/all
for j in ${@:-songs/[0-9]*.json}; do
  b=$(basename $j .json)
  vg=$(python3 -c "import json;print(json.load(open('$j'))['vgm'])")
  [ -f out/all/${b}_ref.wav ] || python3 tools/render_ref.py "songs/$vg" out/all/${b}_ref.wav
  python3 tools/convert.py $j > out/all/${b}_conv.txt 2>&1 || tail -3 out/all/${b}_conv.txt
  python3 tools/check.py out/mm1_$b.mod out/all/${b}_ref.wav out/all/$b 600 > out/all/${b}_check.txt 2>/dev/null
  echo "$b: $(grep 'bytes,' out/all/${b}_conv.txt | sed 's/.*mod: //') | $(head -1 out/all/${b}_check.txt)"; grep "warning\|strikes" out/all/${b}_conv.txt | cut -c1-200
done
