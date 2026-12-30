#!/bin/bash
# build-core.sh <core>: compile one core from cores.txt and link it.
set -o pipefail; . "$(dirname "$0")/env.sh"; n=$1; fail(){ echo "::error::$n: $1"; exit 1; }
IFS='|' read -r _ repo sha dir mk args XF mode < <(grep "^$n|" "$HERE/cores.txt") || fail "not in cores.txt"
export XFLAGS=$XF; S=$ROOT/src/$n; L=$ROOT/$n.log
rm -rf "$S"; fetch "$repo" "$sha" "$S"; [ -d "$S/$dir" ] || fail "fetch"
sleep 1; touch "$ROOT/$n.start"
python3 "$HERE/patch.py" "$n" "$S" || fail "patch"; cd "$S/$dir" || fail "no directory $dir"
if [[ "$mk" = cmake:* ]]; then
  mkdir -p "$S/_b"; cd "$S/_b"; cmake "$S/$dir" -DCMAKE_SYSTEM_NAME=Generic -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER="$HERE/occ" -DCMAKE_CXX_COMPILER="$HERE/ocxx" -DCMAKE_AR="$(which llvm-ar)" -DCMAKE_RANLIB="$(which llvm-ranlib)" $args >"$L" 2>&1; make -k -j"$J" "${mk#cmake:}" >>"$L" 2>&1
else
  # MAME generates its makefiles with a tool that has to run on this machine.
  [ -d 3rdparty/genie ] && { env -u MAKEFLAGS make -f makefile -j"$J" 3rdparty/genie/bin/linux/genie >"$L" 2>&1 || fail "genie"; }
  make -k -f "$mk" -j"$J" platform=unix STATIC_LINKING=0 CC="$HERE/occ" CXX="$HERE/ocxx" AR=llvm-ar $args >"$L" 2>&1; fi
grep -E 'error:' "$L" | grep -v 'linker command' | sort | uniq -c | sort -rn | head -25
[ "$n" = mupen64plus ] && rm -f "$S/libretro-common/glsym/glsym_es2.o"
find "$S" \( -name '*.o' -o -name '*.obj' \) -size +0 -newer "$ROOT/$n.start" -not -path '*minhook*' -not -path '*CompilerId*' -not -path '*/genie/*' | sort > "$ROOT/$n.objs"; echo "$ROOT/stubs.o" >> "$ROOT/$n.objs"
cd "$ROOT"; in="@$n.objs"
if [ "$mode" = pick ]; then # link only what the core refers to, as its own makefile does
  rm -f "$n.all.a"; llvm-ar rcs "$n.all.a" $(cat "$n.objs"); in="$(sed 's/^/-u /' "$HERE/keep.txt" | tr '\n' ' ') $n.all.a"; fi
ld.bfd -m elf_x86_64 -r -d --force-group-allocation -z noexecstack $in -o "$n.o" 2>"$L.ld" || { grep -v warning "$L.ld" | head -20; fail "partial link"; }
# Hide everything but the libretro API so a core cannot clash with RetroArch.
llvm-objcopy --keep-global-symbols="$HERE/keep.txt" "$n.o"; rm -f "$n.a"; llvm-ar rcs "$n.a" "$n.o"; rm -f "$n.o"
# The menu (build-app.sh) compiles these two differently: with its own, a core would only be the menu.
rm -f "$RA"/retroarch_ps4.*elf "$RA/eboot.bin" "$RA/cores/dynamic_dummy.o" "$RA/frontend/drivers/platform_orbis.o"
make_ra CORE="$ROOT/$n.a" >"$L.link" 2>&1 || { grep -E 'error|Failed' "$L.link" | sort -u | head -30; fail "link"; }
[ -f "$RA/eboot.bin" ] || { tail -20 "$L.link"; fail "no eboot"; }
# Constructors that would not run, more than one writable segment, or types that platform_orbis_abi.c does not know.
llvm-readelf -SW "$RA/retroarch_ps4.elf" | grep -E '\] \.(init_array|tdata|tbss)\.' && fail "section left out by the linker script"
[ "$(llvm-readelf -lW "$RA/retroarch_ps4.oelf" 2>/dev/null | grep -cE '^ *LOAD .* RW  ')" = 1 ] || fail "segments"
# The kernel does not start a program with a segment that starts inside a page or is both writable and executable.
llvm-readelf -lW "$RA/retroarch_ps4.oelf" 2>/dev/null | awk '$1=="LOAD"{f=$7; for(i=8;i<NF;i++)f=f $i; if(f~/W/&&f~/E/||$3!~/[048c]000$/)exit 1}' || fail "segment the kernel refuses"
# create-fself leaves out the gap before .bss, so that its end is missing: link_orbis.x must not leave one.
end=$(llvm-readelf -SW "$RA/retroarch_ps4.elf" | sed 's/^ *\[ *[0-9]*\] *//' | awk '$1==".bss"{print "0x"$3, "0x"$5}')
load=$(llvm-readelf -lW "$RA/retroarch_ps4.oelf" 2>/dev/null | awk '$1=="LOAD"{a=$3; m=$6} END{print a, m}')
set -- $end $load; [ $(($1 + $2)) -le $(($3 + $4)) ] || fail ".bss longer than its segment"
llvm-nm -u "$RA/retroarch_ps4.elf" | grep -E ' (pthread_(spin_init|barrierattr_init|mutexattr_(set|get)(prioceiling|robust|kind_np))|_?sigaction_np)$' && fail "kernel type not handled"
# Functions of Linux that always fail here (the toolchain's libc has them, but only sets ENOSYS): for the log.
echo "$n, Linux only:" $(llvm-nm "$RA/retroarch_ps4.elf" | awk '{print $NF}' | sort -u | grep -xE 'epoll_create1?|eventfd|timerfd_create|signalfd|inotify_init1?|memfd_create|mremap|shmget|shmat|semget|msgget|mq_open|getrandom|uname|sysinfo|times|readlink(at)?|accept4|dup3|ppoll|sched_[gs]etaffinity|sched_getcpu|sched_[gs]et(param|scheduler)|prctl|posix_fallocate(64)?|copy_file_range|sbrk|link|symlink|fchmodat|unlinkat|mkdirat|renameat|utimensat|futimesat|fstatat(64)?|faccessat|chown|umask|setsid|syscall')
mkdir -p "$ROOT/out/cores"; mv "$RA/eboot.bin" "$ROOT/out/cores/${n}_libretro_ps4.self"; ls -la "$ROOT/out/cores"
