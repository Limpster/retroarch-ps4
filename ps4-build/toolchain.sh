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
