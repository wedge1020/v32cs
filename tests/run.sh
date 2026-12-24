#!/bin/sh
# tests/run.sh -- builds each test and sample with v32cs, v32cc and v32as, runs it in v32sim and
# compares the text screen with tests/expected/NAME.txt.
#   sh tests/run.sh [v32cs]: the translator to test (default: bin/v32cs, the build's)
#   V32CC, V32AS, V32SIM: the tools (default: from PATH, then the builds of the sibling folders
#     ../v32cc, ../v32as and ../v32sim, as v32tools lays the tools out under tools/)
#   OPTIONAL=1: when a tool (or python3) is missing, only translate the samples and tests to C,
#     say what was skipped and pass (make test; make check needs them all)
#   UPDATE=1: write the expected files instead of comparing
set -u
here=$(cd "$(dirname "$0")" && pwd)
top=$(cd "$here/.." && pwd)
cs=${1:-"$top/bin/v32cs"}
[ -f "$cs" ] || [ ! -f "$cs.exe" ] || cs="$cs.exe"
case "$cs" in /*) ;; */*) cs="$(pwd)/$cs" ;; esac
sibling() {   # NAME: NAME on PATH, else ../NAME/bin/NAME[.exe] beside this project, else NAME
    if command -v "$1" >/dev/null 2>&1; then echo "$1"; return; fi
    for f in "$top/../$1/bin/$1" "$top/../$1/bin/$1.exe"; do
        [ -f "$f" ] && [ -x "$f" ] && { (cd "$(dirname "$f")" && echo "$(pwd)/$(basename "$f")"); return; }
    done
    echo "$1"
}
V32CC=${V32CC:-$(sibling v32cc)}; V32AS=${V32AS:-$(sibling v32as)}; V32SIM=${V32SIM:-$(sibling v32sim)}
export V32CC V32AS
out="$here/out"
mkdir -p "$out" "$here/expected"
pass=0; fail=0

# the tests of error messages, which never become C
errtests="compile_errors syntax_errors tilemap_errors tilemap_use_errors"

missing=
for tool in "$V32CC" "$V32AS" "$V32SIM" python3; do
    command -v "$tool" >/dev/null 2>&1 || missing="$missing $tool"
done
if [ -n "$missing" ]; then
    if [ "${OPTIONAL:-0}" != 1 ]; then
        echo "run.sh: not found:$missing (set V32CC, V32AS, V32SIM, or put them on PATH)"; exit 2
    fi
    # translation only: every sample and test program must become C
    for f in "$top"/samples/*.cs "$here"/*.cs; do
        n=$(basename "$f" .cs)
        case " $errtests " in *" $n "*) continue ;; esac
        opt=
        case "$n" in exceptions|checks|iterators|tilemap) opt=--exceptions ;; esac
        # shellcheck disable=SC2086
        if (cd "$(dirname "$f")" && "$cs" $opt "$f" -o "$out/$n.c") >"$out/$n.log" 2>&1; then pass=$((pass + 1))
        else fail=$((fail + 1)); echo "FAIL $n (translation)"; sed 's/^/    /' "$out/$n.log"; fi
    done
    echo "$pass translated, $fail failed; the cartridge tests were skipped (not found:$missing)"
    [ "$fail" -eq 0 ]; exit
fi

unhere() {   # FILE: take the project's folders out of the paths in FILE (no sed -i: BSD sed differs)
    sed -e "s|$here/||g" -e "s|$top/||g" "$1" >"$1.tmp" && mv "$1.tmp" "$1"
}

check() {   # NAME: compare $out/NAME.txt with expected/NAME.txt
    name=$1
    if [ "${UPDATE:-0}" = 1 ]; then
        cp "$out/$name.txt" "$here/expected/$name.txt"
        echo "updated $name"; pass=$((pass + 1)); return
    fi
    if cmp -s "$out/$name.txt" "$here/expected/$name.txt"; then
        echo "ok   $name"; pass=$((pass + 1))
    else
        echo "FAIL $name"; diff "$here/expected/$name.txt" "$out/$name.txt" | head -20; fail=$((fail + 1))
    fi
}

# build NAME SOURCE [v32cs options...]: the cartridge $out/NAME.v32 (no textures or sounds); the
# messages of v32cs go to $out/NAME.txt
build() {
    name=$1; src=$2; shift 2
    if ! (cd "$(dirname "$src")" && "$cs" "$@" "$src" -o "$out/$name.vbin") >"$out/$name.txt" 2>&1; then
        echo "FAIL $name (build)"; cat "$out/$name.txt"; fail=$((fail + 1)); return 1
    fi
    python3 -I "$here/mkcart.py" "$out/$name.vbin" "$out/$name.v32"
}

# run NAME SOURCE FRAMES [v32cs options...]
run() {
    name=$1; src=$2; frames=$3; shift 3
    build "$name" "$src" "$@" || return
    "$V32SIM" -r -q --fast --max-frames="$frames" --console "$out/$name.v32" >"$out/$name.txt" 2>&1 </dev/null
    check "$name"
}

run hello       "$top/samples/hello.cs"    100
run classes     "$here/classes.cs"         300
run collections "$here/collections.cs"     300
run strings     "$here/strings.cs"         300
run lambdas     "$here/lambdas.cs"         300
run names       "$here/names.cs"           60 --alloc=gc
run nested      "$here/nested.cs"          60 --alloc=gc
run generics    "$here/generics.cs"        100
run features    "$here/features.cs"        300
run tutorial    "$here/tutorial.cs"        300
run exceptions  "$here/exceptions.cs"      300 --exceptions
run checks      "$here/checks.cs"          100 --alloc=gc --exceptions
run iterators   "$here/iterators.cs"       2000 --alloc=gc --exceptions
run data        "$here/data.cs"            3000 -Wno-alloc
[ "${UPDATE:-0}" = 1 ] || cp "$here/expected/data.txt" "$here/expected/data_gc.txt" 2>/dev/null
run data_gc     "$here/data.cs"            3000 --alloc=gc
run panic       "$here/panic.cs"           100
run tilemap     "$here/tilemap.cs"         60 --exceptions

# the three ways to manage memory: the same output from the collector and the arena (a heap
# check aside), and the collections test with the collector
run memory_gc    "$here/memory.cs"  3000 --alloc=gc
run memory_arena "$here/memory.cs"  3000 --alloc=arena
[ "${UPDATE:-0}" = 1 ] || cp "$here/expected/collections.txt" "$here/expected/collections_gc.txt" 2>/dev/null
run collections_gc "$here/collections.cs" 300 --alloc=gc -Wno-alloc

# through v32opt, when it is there: the same screens
if command -v "${V32OPT:=$(sibling v32opt)}" >/dev/null 2>&1; then
    export V32OPT
    for t in "tilemap --exceptions" "features" "collections" "exceptions --exceptions" "checks --exceptions" "iterators --alloc=gc"; do
        n=${t%% *}; o=; [ "$n" = "$t" ] || o=${t#* }
        for lv in -O2 -O3; do
            [ "${UPDATE:-0}" = 1 ] || cp "$here/expected/$n.txt" "$here/expected/opt$lv-$n.txt"
            run "opt$lv-$n" "$here/$n.cs" 3000 $lv $o -Wno-alloc
            rm -f "$here/expected/opt$lv-$n.txt"
        done
    done
else
    echo "skip the v32opt tests (no v32opt)"
fi

# no bounds checks and null checks everywhere: the same screen
[ "${UPDATE:-0}" = 1 ] || cp "$here/expected/classes.txt" "$here/expected/nobounds.txt" 2>/dev/null
run nobounds "$here/classes.cs" 300 --no-bounds-check --null-checks

# the console: a texture, a sound and a V32SYNTH tone bank (#tone writes the waveforms beside the
# .tone file: nestri, square, pulse25 in sound order) in the cartridge, the gamepad's A and Right;
# then the ROM definition --rom-xml wrote
rm -f "$here"/tone/v32synth_*.wav
if (cd "$here" && "$cs" hardware.cs -o "$out/hardware.vbin" --rom-xml="$out/hardware.xml" --no-build-scripts) \
        >"$out/hardware.txt" 2>&1 &&
    python3 -I "$here/mkcart.py" "$out/hardware.vbin" "$out/hardware.v32" "$here/gfx/sheet.png" "$here/sfx/beep.wav" \
        "$here/tone/v32synth_nestri.wav" "$here/tone/v32synth_square.wav" "$here/tone/v32synth_pulse25.wav"; then
    "$V32SIM" -r -q --fast --max-frames=300 --console --input='A@20-22,A@30-31,RIGHT@40-42' \
        "$out/hardware.v32" >"$out/hardware.txt" 2>&1 </dev/null
    grep -E 'rom type=|title|texture path=|sound path=' "$out/hardware.xml" | sed -e 's/^ *//' -e "s|$here/||" \
        >>"$out/hardware.txt"
fi
check hardware

# the memory card: card.cs saves on a blank card, then loads on the second run, then runs with none
python3 -I "$here/mkcart.py" --blank-card "$out/card.memc"
if build card "$here/card.cs"; then
    {
        for run in 1 2; do
            "$V32SIM" -r -q --fast --max-frames=3000 --console -M "$out/card.memc" "$out/card.v32" </dev/null
        done
        "$V32SIM" -r -q --fast --max-frames=3000 --console "$out/card.v32" </dev/null
    } >"$out/card.txt" 2>&1
fi
check card

# the catch sample: classes, a List, sprites and sounds; the best score saved, then loaded
python3 -I "$here/mkcart.py" --blank-card "$out/catch.memc"
if (cd "$top/samples" && "$cs" catch.cs -o "$out/catch.vbin") >"$out/catch.txt" 2>&1 &&
    python3 -I "$here/mkcart.py" "$out/catch.vbin" "$out/catch.v32" "$top/samples/gfx/sheet.png" \
        "$top/samples/sfx/coin.wav" "$top/samples/sfx/jump.wav"; then
    for run in 1 2; do
        "$V32SIM" -r -q --fast --max-frames=1500 --console -M "$out/catch.memc" \
            --input='RIGHT@10-26,RIGHT@100-111,RIGHT@180-193' "$out/catch.v32" </dev/null
    done >"$out/catch.txt" 2>&1
fi
check catch

# Make.sh and Make.bat: written beside the program with --rom-xml, with the options passed on;
# never over a script v32cs did not write; none with --no-build-scripts
bs="$out/buildscripts"
rm -rf "$bs"; mkdir -p "$bs/a/gfx" "$bs/a/sfx" "$bs/b"
awk '{ print } NR == 9 { print "#tone TestTones \"sfx/test.tone\"" }' "$top/samples/catch.cs" >"$bs/a/game.cs"
cp "$top/samples/gfx/sheet.png" "$bs/a/gfx/"
cp "$top/samples/sfx/"*.wav "$bs/a/sfx/"
sed -e 's/wave=pulse25/wave=pulse75/' -e 's/wave=square //' "$here/tone/test.tone" >"$bs/a/sfx/test.tone"
cp "$top/samples/hello.cs" "$bs/b/game.cs"
{
    ( cd "$bs/a" && "$cs" game.cs --alloc=gc -o obj/game.vbin --rom-xml=obj/game.xml ) || echo "build a failed"
    LC_ALL=C ls "$bs/a" | tr '\n' ' '; echo
    grep -E '^"\$V32CS"|^"\$(TEXCONV|SNDCONV|PACKROM)"' "$bs/a/Make.sh"
    tr -d '\r' <"$bs/a/Make.bat" | grep -E '^"%V32CS%"|^"%(TEXCONV|SNDCONV|PACKROM)%"'
    [ -x "$bs/a/Make.sh" ] && echo "Make.sh is executable"
    echo 'echo my own' >"$bs/b/Make.sh"
    ( cd "$bs/b" && "$cs" game.cs -o obj/game.vbin --rom-xml=obj/game.xml ) 2>&1 | sed "s|$bs/||"
    cat "$bs/b/Make.sh"
    rm -f "$bs/b/Make.sh" "$bs/b/Make.bat"
    ( cd "$bs/b" && "$cs" game.cs -o obj/game.vbin --rom-xml=obj/game.xml --no-build-scripts ) || echo "build b failed"
    LC_ALL=C ls "$bs/b" | tr '\n' ' '; echo
} >"$out/buildscripts.txt" 2>&1
check buildscripts

# diagnostics
for n in $errtests; do
    (cd "$here" && "$cs" "$n.cs" -o "$out/$n.c") >"$out/$n.txt" 2>&1
    echo "exit $?" >>"$out/$n.txt"
    unhere "$out/$n.txt"
    check "$n"
done

# the C alone, then by hand through v32cc (what the docs show)
"$cs" "$top/samples/hello.cs" -o "$out/hello_by_hand.c" &&
    "$V32CC" --hosted -I "$("$cs" --print-runtime-dir)" "$out/hello_by_hand.c" -o "$out/hello_by_hand.asm" &&
    "$V32AS" "$out/hello_by_hand.asm" -o "$out/hello_by_hand.vbin" &&
    python3 -I "$here/mkcart.py" "$out/hello_by_hand.vbin" "$out/hello_by_hand.v32" &&
    "$V32SIM" -r -q --fast --max-frames=100 --console "$out/hello_by_hand.v32" >"$out/hello_by_hand.txt" 2>&1 </dev/null
[ "${UPDATE:-0}" = 1 ] || cp "$here/expected/hello.txt" "$here/expected/hello_by_hand.txt" 2>/dev/null
check hello_by_hand

echo "$pass passed, $fail failed"
[ "$fail" = 0 ]
