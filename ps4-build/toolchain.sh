#!/bin/bash
# Builds the OpenOrbis toolchain from pinned sources.
set -eo pipefail; . "$(dirname "$0")/env.sh"; T=$OO_PS4_TOOLCHAIN; W=$ROOT/tc; mkdir -p "$W"
fetch OpenOrbis/OpenOrbis-PS4-Toolchain 0a1aaf9dd4a92695538bdeb09fb056d06dd11725 "$T"
fetch OpenOrbis/musl 2b0bb8ce2fa64ac255cb656785729d159a5f074c "$W/musl"
fetch OpenOrbis/create-fself f2da6229684ce320f673c06fceac9c218f621788 "$W/fself"
fetch OpenOrbis/create-gp4 bf8e66e9e9bdd92e41e1697893bc8098a151fa24 "$W/gp4"
fetch OpenOrbis/orbis-lib-gen 8443a656ba40a6c6212ac2e03164019d78268131 "$W/stubs"
fetch idc/ps4libdoc 62d172c83a819234a8bf61a89c10ae781669a67b "$W/stubs/ps4libdoc"
fetch OpenOrbis/LibOrbisPkg 92a4e7f8e5914cb06b52ba3ae6b0675da438a051 "$W/pkg"
mkdir -p "$T/bin/linux" "$T/lib" "$T/include"
echo "== musl"; cd "$W/musl"; mkdir -p ps4
# These headers have Linux numbers and layouts where the PS4's kernel (FreeBSD 9) has its own. libc and libc++ are built with
# them, so they have to be right from the start: file sizes were read from the wrong place, std::chrono::steady_clock was the CPU time.
def(){ local f=$1; shift; while [ $# -gt 0 ]; do grep -qE "^#define[ 	]+$1[ 	]" "$f" || { echo "no $1 in $f"; exit 1; }; sed -i -E "s/^(#define[ 	]+$1[ 	]+).*/\\1$2/" "$f"; shift 2; done; }
sub(){ grep -qE "$2" "$1" || { echo "no $2 in $1"; exit 1; }; sed -i -E "s/$2/$3/" "$1"; }
sub arch/ps4/bits/stat.h 'mode_t st_mode;' 'unsigned short st_mode;'
sub arch/ps4/bits/statfs.h 'f_fsid;' 'f_fsid[2];'
sub include/sys/un.h 'sa_family_t sun_family;' 'unsigned char sun_len; sa_family_t sun_family;'
sub include/sys/un.h 'sun_path\[108\]' 'sun_path[104]'
sub include/sys/socket.h 'sa_family_t ss_family;' 'unsigned char ss_len; sa_family_t ss_family;'
sub include/sys/socket.h '128-sizeof\(long\)-sizeof\(sa_family_t\)' '128-sizeof(long)-2*sizeof(sa_family_t)'
perl -0pi -e 's/struct flock \{.*?\};/struct flock {\n\toff_t l_start;\n\toff_t l_len;\n\tpid_t l_pid;\n\tshort l_type;\n\tshort l_whence;\n\tint l_sysid;\n};/s or die' include/fcntl.h
def include/fcntl.h F_RDLCK 1 F_WRLCK 3
def include/time.h CLOCK_MONOTONIC 4 CLOCK_THREAD_CPUTIME_ID 14 CLOCK_REALTIME_COARSE 10 CLOCK_MONOTONIC_COARSE 12
def include/sched.h SCHED_OTHER 2 SCHED_RR 3 SCHED_BATCH 4
def include/sys/socket.h MSG_EOR 0x0008 MSG_TRUNC 0x0010 MSG_CTRUNC 0x0020 MSG_WAITALL 0x0040 MSG_DONTWAIT 0x0080 MSG_NOSIGNAL 0x20000 MSG_MORE 0
def include/netinet/in.h IP_OPTIONS 1 IP_HDRINCL 2 IP_TOS 3 IP_TTL 4 IP_RECVOPTS 5 IP_RETOPTS 8 IP_MULTICAST_IF 9 IP_MULTICAST_TTL 10 IP_MULTICAST_LOOP 11 \
  IP_ADD_MEMBERSHIP 12 IP_DROP_MEMBERSHIP 13 IP_RECVTTL 65 IP_MINTTL 66 IP_ADD_SOURCE_MEMBERSHIP 70 IP_DROP_SOURCE_MEMBERSHIP 71 IP_BLOCK_SOURCE 72 IP_UNBLOCK_SOURCE 73
./configure --target=x86_64-scei-ps4 --disable-shared CC=clang CFLAGS="-fPIC -DPS4 -D_LIBUNWIND_IS_BAREMETAL=1" --prefix=./ps4 >/dev/null
make -j"$J" >/dev/null 2>&1; make install >/dev/null; cp -r ps4/include/* "$T/include/"; cp -r ps4/lib/* "$T/lib/"
echo "== host tools"; (cd "$W/fself/cmd/create-fself" && go build -o "$T/bin/linux/create-fself" -modfile=go-linux.mod)
(cd "$W/gp4/cmd/create-gp4" && go build -o "$T/bin/linux/create-gp4" .)
(cd "$W/pkg" && dotnet publish PkgTool.Core -c Release -o "$ROOT/pkgtool" | tail -2)
echo "== library stubs"; cd "$W/stubs"; python3 generate.py ps4libdoc/system/common/lib >/dev/null; python3 gen_makefile.py >/dev/null
(cd build && make -j"$J" >/dev/null 2>&1); rm -f build/out/libc.so; cp -r build/out/* "$T/lib/"
(cd "$T/src/crt" && clang crtlib.c -fPIC -c -o ../../lib/crtlib.o)
echo "== libc++"; cd "$W"; mkdir -p llvm; cd llvm; git init -q; git sparse-checkout set libcxx libcxxabi libunwind cmake llvm/cmake runtimes llvm/utils/llvm-lit llvm/utils/lit
git remote add origin https://github.com/OpenOrbis/llvm-project; git config remote.origin.promisor true; git config remote.origin.partialclonefilter blob:none
git fetch -q --depth 1 --filter=blob:none origin 2af848556a960e4eb58ca87499ce5af0d399fac8; git checkout -q FETCH_HEAD
sed -i 's/#ifdef __linux__/#if defined(__linux__) \&\& !defined(_LIBUNWIND_IS_BAREMETAL)/' libcxx/src/atomic.cpp
sed -i 's/#if __has_include(<sys\/sendfile.h>)/#if 0/' libcxx/src/filesystem/operations.cpp
# Without a thread number, two threads that reach the same static variable at once look like a recursion, and the program aborts.
sub libcxxabi/src/cxa_guard_impl.h 'syscall\(SYS_gettid\)' '(uintptr_t)pthread_self() >> 4'
# Go on without /dev/urandom.
perl -0pi -e 's/\{\s*if \(__f_ < 0\)\s*__throw_system_error\(errno, \("random_device failed to open.*?\n\}/{\n}/s or die;
  s/(random_device::operator\(\)\(\)\n\{\n    unsigned r;\n)(?=    size_t n = sizeof\(r\);\n    char\* p)/$1    if (__f_ < 0) { static unsigned n; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); r = (unsigned)t.tv_nsec + (n += 0x9e3779b9u); r = (r ^ (r >> 15)) * 0x2c1b3c6du; return r ^ (r >> 13); }\n/ or die;
  s/#   include <unistd.h>/#   include <unistd.h>\n#   include <time.h>/ or die' libcxx/src/random.cpp
F="--target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -isysroot $T -isystem $T/include -D_LIBUNWIND_IS_BAREMETAL=1 -D_GNU_SOURCE"
mkdir -p ../bcxx; cd ../bcxx
cmake -G "Unix Makefiles" ../llvm/runtimes -DLLVM_ENABLE_RUNTIMES="libcxx;libcxxabi;libunwind" -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=FreeBSD \
 -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_AR="$(which llvm-ar)" -DCMAKE_RANLIB="$(which llvm-ranlib)" \
 -DCMAKE_C_FLAGS="$F" -DCMAKE_CXX_FLAGS="$F" -DCMAKE_ASM_FLAGS="$F" -DLIBCXX_HAS_MUSL_LIBC=ON -DLIBCXX_ENABLE_SHARED=OFF -DLIBCXXABI_ENABLE_SHARED=OFF \
 -DLIBUNWIND_ENABLE_SHARED=OFF -DLIBCXX_INCLUDE_TESTS=OFF -DLIBCXXABI_INCLUDE_TESTS=OFF -DLIBUNWIND_INCLUDE_TESTS=OFF \
 -DLIBCXX_INCLUDE_BENCHMARKS=OFF -DLIBCXX_CXX_ABI=libcxxabi -DLIBCXXABI_USE_LLVM_UNWINDER=ON -DLIBCXXABI_ENABLE_STATIC_UNWINDER=ON -DCMAKE_INSTALL_PREFIX="$T" >"$W/cxx.log" 2>&1 || { tail -40 "$W/cxx.log"; exit 1; }
{ make -j"$J" && make install; } >"$W/cxx.log" 2>&1 || { grep -m20 error "$W/cxx.log"; exit 1; }
echo "== fixups"; cd "$T/include/orbis"; for f in *.h; do l=${f,,}; [ -e "$l" ] || ln -s "$f" "$l"; done
[ -e "$T/include/sys/endian.h" ] || printf '#pragma once\n#include <endian.h>\n#define _LITTLE_ENDIAN 1234\n#define _BIG_ENDIAN 4321\n#define _BYTE_ORDER _LITTLE_ENDIAN\n' > "$T/include/sys/endian.h"
sed -i 's/void (\*__sa_sigaction)(int/void (*sa_sigaction)(int/' "$T/include/signal.h"
for m in libc libSceFios2 right; do make -C "$T/src/modules/$m"; done
rm -rf "$W" "$T/.git"
