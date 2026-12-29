#!/bin/bash
# Builds Mesa's Vulkan driver (RADV) for the PS4 as static libraries, for cores that draw with
# Vulkan. The PS4 parts come from DolphinPS4 (its winsys file is MIT, its scripts GPL v2 or later).
# Needs meson, ninja, bison, flex, glslangValidator, python3 with mako and yaml, libdrm headers.
set -eo pipefail; . "$(dirname "$0")/env.sh"; T=$OO_PS4_TOOLCHAIN; V=$ROOT/vk; S=$ROOT/vk-src; mkdir -p "$V" "$S"
# Mesa's own server is not reachable from everywhere: a mirror, pinned to the commit of the release tag.
[ -f "$S/mesa/VERSION" ] || fetch chaotic-cx/mesa-mirror 60e95b787857afbc9a00b693b91c0d9c8923a430 "$S/mesa" # mesa-26.0.8
[ -d "$S/dolphinps4/port" ] || fetch iHaiDeeZ/DolphinPS4 a88bb252c492a69dfc1a6cbed3b4adf18213de38 "$S/dolphinps4"
D=$S/dolphinps4; M=$S/mesa
if [ ! -f "$M/.ps4" ]; then git -C "$M" apply "$D/patches/mesa-ps4.patch"; python3 "$HERE/patch.py" mesa "$M"; touch "$M/.ps4"; fi
# DolphinPS4's logs go next to RetroArch's.
tr -d '\015' < "$D/port/mesa/ac_ps4_drm.c" | sed 's#/data/DolphinPS4#/data/retroarch-1.22/temp#g' > "$V/ac_ps4_drm.c"
cmp -s "$V/ac_ps4_drm.c" "$M/src/amd/common/ac_ps4_drm.c" || cp "$V/ac_ps4_drm.c" "$M/src/amd/common/ac_ps4_drm.c"
# C headers with the kernel's (FreeBSD) constants, and libc++ headers that work without -U__FreeBSD__.
OPENORBIS=$T PS4_SYSROOT=$V/sysroot PSB=$V bash "$D/toolchain/prepare-sysroot.sh" >/dev/null
rm -rf "$V/sysroot/c++"; cp -r "$T/include/c++/v1" "$V/sysroot/c++"
grep -rlE '__FreeBSD__|__linux__' "$V/sysroot/c++" | xargs sed -i -E \
  -e 's/defined\(__FreeBSD__\)/(defined(__FreeBSD__) \&\& !defined(__PS4__))/g; s/^(#[ ]*)ifdef __FreeBSD__/\1if defined(__FreeBSD__) \&\& !defined(__PS4__)/' \
  -e 's/defined\(__linux__\)/(defined(__linux__) || defined(__PS4__))/g; s/^(#[ ]*)ifdef __linux__/\1if defined(__linux__) || defined(__PS4__)/'
mkdir -p "$V/pc"; DRM=${LIBDRM_INCLUDE:-/usr/include/libdrm}; mkdir -p "$V/drm"; cp -r "$DRM" "$V/drm/"; cp "$(dirname "$DRM")"/xf86drm*.h "$V/drm/libdrm/" 2>/dev/null || true
printf 'Name: libdrm_amdgpu\nDescription: headers only\nVersion: 2.4.125\nCflags: -I%s\nLibs:\n' "$V/drm/libdrm" > "$V/pc/libdrm_amdgpu.pc"
q(){ local s= a; for a in "$@"; do s+="'$a', "; done; echo "${s%, }"; }
F=(--target=x86_64-pc-freebsd12-elf -D_GNU_SOURCE -D__PS4__ -D__OPENORBIS__ -D__ORBIS__ -D__BSD_VISIBLE -D_BSD_SOURCE -fPIC -funwind-tables -march=btver2
  -isysroot "$T" -isystem "$V/sysroot/libc-overlay" -isystem "$D/port/mesa-overlay" "-I$V/drm/libdrm" -isystem "$T/include")
L=(-fuse-ld=lld -nostdlib -Wl,-m,elf_x86_64 -Wl,-pie "-Wl,--script,$T/link.x" "-L$T/lib" "$T/lib/crt1.o" -lkernel -lc -lSceLibcInternal)
cat > "$V/cross.ini" <<INI
[binaries]
c = 'clang'
cpp = 'clang++'
ar = 'llvm-ar'
strip = 'llvm-strip'
pkg-config = 'pkg-config'
[properties]
needs_exe_wrapper = true
pkg_config_libdir = '$V/pc'
[built-in options]
c_args = [$(q "${F[@]}")]
cpp_args = [$(q -nostdinc++ -isystem "$V/sysroot/c++" -D__CLANG_MAX_ALIGN_T_DEFINED "${F[@]}")]
c_link_args = [$(q "${L[@]}")]
cpp_link_args = [$(q "${L[@]}" -lc++ -lc++abi -lunwind)]
[host_machine]
system = 'freebsd'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
INI
B=$V/build
[ -f "$B/build.ninja" ] || PKG_CONFIG_LIBDIR=$V/pc meson setup "$B" "$M" --cross-file "$V/cross.ini" -Dbuildtype=release -Db_ndebug=true -Ddefault_library=static \
  -Dvulkan-drivers=amd -Dgallium-drivers= -Dplatforms= -Dllvm=disabled -Damd-use-llvm=false -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dglx=disabled \
  -Degl=disabled -Dgbm=disabled -Dzstd=disabled -Dexpat=disabled -Dxmlconfig=disabled -Dvalgrind=disabled -Dlibunwind=disabled -Dlmsensors=disabled \
  -Dbuild-tests=false -Dshader-cache=disabled -Dvulkan-layers= -Dtools= -Dvideo-codecs= -Dspirv-tools=disabled -Dperfetto=false -Dselinux=false \
  -Dradv-build-id=60e95b787857afbc9a00b693b91c0d9c8923a430
A=(src/amd/vulkan/libvulkan_radeon.a src/amd/common/libamd_common.a src/amd/compiler/libaco.a src/amd/addrlib/libaddrlib.a src/vulkan/util/libvulkan_util.a
  src/compiler/spirv/libvtn.a src/compiler/nir/libnir.a src/compiler/libcompiler.a src/util/libxmlconfig.a src/util/libmesa_util.a src/util/libmesa_util_simd.a
  src/util/libmesa_util_clflush.a src/util/libmesa_util_clflushopt.a src/util/libparson.a src/util/blake3/libblake3.a src/c11/impl/libmesa_util_c11.a)
ninja -C "$B" -j"$J" "${A[@]}"
# One object that only shows what RetroArch calls, so that Mesa cannot clash with it. The members are
# all needed: the dispatch tables refer to them weakly.
cd "$B"; ld.bfd -m elf_x86_64 -r -d --force-group-allocation -z noexecstack --whole-archive "${A[@]}" -o "$V/radv.o"
llvm-objcopy --keep-global-symbol=vk_icdGetInstanceProcAddr --keep-global-symbol=ac_ps4_submit_flip --strip-debug "$V/radv.o"
# DolphinPS4's runtime: a heap and system call fixes known to work for a Vulkan application.
R=$V/rt; rm -rf "$R"; mkdir -p "$R"; cp -r "$D"/port/ps4_*.c* "$D/port/third_party" "$R/"
sed -i 's#/data/DolphinPS4#/data/retroarch-1.22/temp#g; s#\[dolphin\]#[RA rt]#g; s#"dolphin \(heap\|mmap\|jit\)"#"RetroArch \1"#g' "$R"/ps4_*.c*
for f in ps4_runtime.cpp ps4_crashlog.cpp ps4_sampler.cpp; do clang++ -O2 -std=c++17 -nostdinc++ -isystem "$V/sysroot/c++" -D__CLANG_MAX_ALIGN_T_DEFINED "${F[@]}" -c "$R/$f" -o "$R/${f%.*}.o"; done
for f in ps4_dlmalloc.c ps4_string.c; do clang -O2 -w "${F[@]}" -c "$R/$f" -o "$R/${f%.*}.o"; done
# The toolchain's linker script leaves out .data.*, .tdata.* and constructors with a priority.
sed -e 's/\*(\.init_array);/KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*))); KEEP(*(.init_array));/' -e 's/\*(\.\(data\|tdata\|tbss\))/*(.\1 .\1.*)/' "$T/link.x" > "$V/link.x"
grep -q 'SORT_BY_INIT_PRIORITY' "$V/link.x"; grep -q '\.data \.data\.\*' "$V/link.x"; grep -q '\.tdata \.tdata\.\*' "$V/link.x"
