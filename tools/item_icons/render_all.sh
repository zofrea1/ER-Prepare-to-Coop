#!/bin/sh
# Renders every icon in full size into assets/icons (Git Bash; about half an hour on six threads).
# usage: [GAME=er] render_all.sh [items...]     (render.exe: build.bat; PY: the Python to use, THREADS: 6)
# The Death Knell keeps the finish it was made with; the others have the one of 2026-12-23 (finish.py's options below).
# GAME=er: into assets/icons/er, as Elden Ring's own are: the object fills its frame (theirs: four fifths of it, up to 94 %, by the
# longer side), and there is no shadow beside it.
cd "$(dirname "$0")/../.." || exit 1
PY=${PY:-python}
OUT=build/item_icons
[ $# -eq 0 ] && set -- hearth_bell pilgrims_lantern baleful_eye_orb vesper_crystal death_knell vigil_soapstone ominous_tome crimson_blossom bloody_mary
TO=assets/icons; FILL=; FLAT=
[ "$GAME" = er ] && { TO=assets/icons/er; FILL=0.92; FLAT="--shadow none"; }
mkdir -p $TO $OUT
# The bell's and the lantern's fire: a flow of hot gas each (flame.py), the same at every run.
[ -f $OUT/flame_lick.raw ] || "$PY" tools/item_icons/flame.py lick $OUT/flame_lick.raw --n 384 --steps 200 --seed 2 || exit 1
[ -f $OUT/flame_soul.raw ] || "$PY" tools/item_icons/flame.py soul $OUT/flame_soul.raw --n 384 --steps 260 --seed 2 || exit 1
for i in "$@"; do
    N=48
    [ -n "$FILL" ] && FILL=0.92
    F="--clarity 0.22 --edge 0.45 --reach 1 --sat 0.82 --grit 0.20"
    case $i in
        death_knell) N=36; F= ;;
        baleful_eye_orb) F="--clarity 0.22 --edge 0.45 --reach 1 --sat 0.88 --grit 0.16 --exposure 1.75"; [ -n "$FILL" ] && FILL=0.86 ;;  # (round: it looks larger)
        vesper_crystal|vigil_soapstone|ominous_tome) F="--clarity 0.22 --edge 0.45 --reach 1 --sat 0.82 --grit 0.12" ;;
    esac
    $OUT/render.exe "$i" "$OUT/$i.raw" 512 "$N" "${THREADS:-6}" $FILL || exit 1
    "$PY" tools/item_icons/finish.py "$OUT/$i.raw" "$TO/$i.png" $F $FLAT || exit 1
    echo "$i done"
done
