#!/bin/bash
# RetroArch menu and core installer; leaves the object files in place for the cores.
set -eo pipefail; . "$(dirname "$0")/env.sh"; T=$OO_PS4_TOOLCHAIN
make_ra; mkdir -p "$ROOT/out"; mv "$RA/eboot.bin" "$ROOT/out/eboot.bin"
# These two differ between the menu (dummy core) and the cores.
rm -f "$RA/cores/dynamic_dummy.o" "$RA/frontend/drivers/platform_orbis.o" "$RA"/retroarch_ps4.*elf
"$HERE/occ" -O2 -c "$HERE/stubs.c" -o "$ROOT/stubs.o"
cd "$ROOT"; "$HERE/occ" -O2 -Wall -c "$HERE/installer.c" -o installer.o
AUTH=$(sed -n 's/^AUTH_INFO := *//p' "$RA/Makefile.ps4")
ld.lld -m elf_x86_64 -pie --script "$T/link.x" --eh-frame-hdr installer.o "$RA/crt1_orbis.o" "$RA/frontend/drivers/platform_orbis_crt.o" -L"$T/lib" -lc -lkernel -o installer.elf
"$T/bin/linux/create-fself" -in=installer.elf -out=installer.oelf --eboot "$ROOT/out/installer.bin" --paid 0x3100000000000002 --authinfo "$AUTH"
