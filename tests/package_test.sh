#!/bin/sh
# usage: package_test.sh PACKAGE_DIR VERSION
# The release zip (make dist), unpacked into PACKAGE_DIR, as a user would have it: every file is
# there, the translator runs from there, names its version, finds the run time packed beside it
# (include/v32cs) and translates a program to C. With V32CC set (or v32cc in PATH) the C is
# also compiled against that run time.
unset V32CS_LIB   # the packed run time, not one named in the environment
[ $# -eq 2 ] || { echo "usage: package_test.sh PACKAGE_DIR VERSION" >&2; exit 2; }
P=$(cd "$1" && pwd) || exit 2
V=$2
if [ -f "$P/v32cs.exe" ]; then X=.exe; else X=; fi
T=$(mktemp -d "${TMPDIR:-/tmp}/v32cspkg.XXXXXX") || exit 2
trap 'rm -rf "$T"' EXIT
pass=0 fail=0
ok()  { pass=$((pass + 1)); }
bad() { fail=$((fail + 1)); echo "FAIL: $*"; }
there() { if [ -f "$P/$1" ]; then ok; else bad "missing from the package: $1"; fi; }

for f in v32cs$X LICENSE include/v32cs/csrt.h include/v32cs/csrt.c \
         include/v32cs/System.cs include/v32cs/Collections.cs include/v32cs/Vircon32.cs \
         docs/v32cs/README.md docs/v32cs/CHANGELOG.md docs/v32cs/docs/USAGE.md docs/v32cs/docs/SUBSET.md \
         docs/v32cs/man/man1/v32cs.1 \
         docs/v32cs/README.es.md docs/v32cs/README.fr.md docs/v32cs/docs/USAGE.es.md docs/v32cs/docs/USAGE.fr.md docs/v32cs/docs/SUBSET.es.md docs/v32cs/docs/SUBSET.fr.md \
         docs/v32cs/man/es/man1/v32cs.1 docs/v32cs/man/fr/man1/v32cs.1; do
    there "$f"
done

out=$("$P/v32cs$X" --version 2>&1)
case "$out" in
    "v32cs $V") ok ;;
    *) bad "--version: wanted 'v32cs $V', got: $out" ;;
esac

# the run time it uses must be the packed one (V32CS_LIB unset, run from another folder)
cd "$T" || exit 2
rt=$("$P/v32cs$X" --print-runtime-dir 2>&1)
if [ -f "$rt/csrt.h" ] && cmp -s "$rt/csrt.h" "$P/include/v32cs/csrt.h"; then ok; else bad "--print-runtime-dir gave '$rt', not the packed include/v32cs"; fi

printf 'using System;\nclass P { static void Main() { Console.WriteLine("HELLO"); } }\n' >hello.cs
if "$P/v32cs$X" hello.cs >log 2>&1 && grep -q '#include "csrt.h"' hello.c; then ok
else bad "v32cs hello.cs"; cat log; fi

V32CC=${V32CC:-v32cc}
if command -v "$V32CC" >/dev/null 2>&1; then
    if "$P/v32cs$X" hello.cs -o hello.asm >log 2>&1 && [ -s hello.asm ]; then ok
    else bad "v32cs hello.cs -o hello.asm (with $V32CC)"; cat log; fi
else
    echo "package_test.sh: no v32cc: the C was not compiled"
fi

echo "package_test.sh: $pass passed, $fail failed"
[ "$fail" = 0 ]
