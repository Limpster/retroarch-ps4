#!/bin/bash
# RetroArch menu; leaves the object files in place for the cores.
set -eo pipefail; . "$(dirname "$0")/env.sh"
make_ra; mkdir -p "$ROOT/out"; mv "$RA/eboot.bin" "$ROOT/out/eboot.bin"
rm -f "$RA/cores/dynamic_dummy.o" "$RA"/retroarch_ps4.*elf
"$HERE/occ" -O2 -c "$HERE/stubs.c" -o "$ROOT/stubs.o"
