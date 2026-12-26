#!/bin/sh
# toolchain_refs.sh: which branch of v32cc, v32as and v32sim the tests are run with, as V32CC_REF=... lines for the workflows' $GITHUB_ENV.
# main, or dev as long as the version on main is older than the tests need. A header that cannot be read (a private repository): main.
# When the tests need something new of a tool, raise its number here.
ref() {                                                 # NAME, owner/repository, the header with its version, the oldest that will do
    v=$(curl -fsSL --retry 3 "https://raw.githubusercontent.com/$2/main/$3" 2>/dev/null | sed -n 's/^#define[[:space:]].*VERSION[[:space:]]*"\([0-9]\{8\}\).*/\1/p' | head -n 1)
    b=main
    if [ -n "$v" ] && [ "$v" -lt "$4" ]; then b=dev; fi
    echo "$1_REF=$b"
    echo "$2: main is ${v:-unknown}, $4 is needed: $b" >&2
}
ref V32CC  "${V32CC_REPO:-wedge1020/v32cc}"   inc/v32cc.h   20261225
ref V32AS  "${V32AS_REPO:-wedge1020/v32as}"   inc/v32as.h   20261225
ref V32SIM "${V32SIM_REPO:-wedge1020/v32sim}" inc/version.h 20261224
