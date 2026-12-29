"""Source fixes a core needs to build for the PS4 target."""
import glob, os, re, sys
core, root = sys.argv[1:3]

def edit(path, fn):
    s = open(path, errors='surrogateescape', newline='').read()
    n = fn(s)
    if n != s:
        open(path, 'w', errors='surrogateescape', newline='').write(n); print('patched', os.path.relpath(path, root))

def cdrom(s):
    # No raw CD access here: give the platform switch a valid empty branch.
    s = re.sub(r'(#if defined\(_WIN32\) && !defined\(_XBOX\)\n\s+if \(cached_read \|\| [^\n]*\n)(#endif)', r'\1#else\n      if (cached_read)\n\2', s)
    return re.sub(r'(#elif defined\(__APPLE__\)\n\s+if \([^\n]*cdrom_send_command_macos\([^\n]*\n)(#endif)', r'\1#else\n      if (0)\n\2', s)

for f in glob.glob(root + '/**/cdrom/cdrom.c', recursive=True):
    edit(f, cdrom)
if core == 'dosbox':  # disc images only, no host CD drive
    edit(root + '/src/dos/dos_mscdex.cpp', lambda s: s.replace('#if defined (LINUX) || defined(OS2)\n\t\t\t// Always', '#if 0\n\t\t\t// Always'))
if core == 'ppsspp':
    edit(root + '/libretro/Makefile.common', lambda s: s.replace('COREFLAGS += -DVK_USE_PLATFORM_XLIB_KHR', ''))
if core == 'flycast':
    edit(root + '/core/deps/glsm/glsm.c', lambda s: s.replace('#ifdef CORE\n', '#if defined(CORE) && !defined(HAVE_OPENGLES)\n'))
    # Code buffers outside .text, as on Android: there, the program would have a segment that is both
    # writable and executable, and the kernel does not start it.
    edit(root + '/core/hw/sh4/dyna/driver.c', lambda s: s.replace('#elif defined(__ANDROID__) && FEAT_SHREC', '#elif 1 && FEAT_SHREC'))
    edit(root + '/core/hw/arm7/arm7_rec.c', lambda s: s.replace('#elif defined(__ANDROID__)\n', '#elif 1\n'))
    edit(root + '/core/hw/aica/dsp_x64.c', lambda s: s.replace('defined(__HAIKU__) || defined(__ANDROID__)', '1'))
    # Memory is protected in pages of 16 KB here.
    edit(root + '/core/types.h', lambda s: s.replace('#define PAGE_SIZE 4096', '#define PAGE_SIZE 16384').replace('#if defined(__APPLE__) && defined(__aarch64__)\n#undef PAGE_SIZE', '#if 1\n#undef PAGE_SIZE'))
    # Memory faults: the context has Linux's layout here, see frontend/drivers/platform_orbis_abi.c.
    edit(root + '/core/libretro/common.c', lambda s: s.replace('#ifdef __linux__\n   bicopy(reictx->pc, MCTX(.gregs[REG_RIP])', '#if 1\n   bicopy(reictx->pc, MCTX(.gregs[REG_RIP])'))
if core == 'pcsx_rearmed':
    edit(root + '/frontend/main.c', lambda s: s.replace('__has_builtin(__builtin_cpu_init)', '0'))
if core == 'desmume':
    d = root + '/desmume/src/'
    edit(d + 'wifi.cpp', lambda s: s.replace('|| defined(__EMSCRIPTEN__) || defined(WEBOS)', '|| defined(__EMSCRIPTEN__) || defined(WEBOS) || 1'))
    edit(d + 'frontend/libretro/Makefile.libretro', lambda s: s.replace(
        '-lpthread -lGL -lpcap\n         CXXFLAGS += -DHAVE_OPENGL -std=gnu++11\n         DESMUME_OPENGL = 1\n         DESMUME_OPENGL_CORE = 1',
        '-lpthread\n         CXXFLAGS += -std=gnu++11\n         DESMUME_OPENGL = 0\n         DESMUME_OPENGL_CORE = 0'))
if core == 'stella':  # the toolchain's libc++ 14 has no ostringstream::view() and fewer transitive includes
    for d in ('common', 'emucore', 'os/libretro'):
        for f in glob.glob(root + '/src/' + d + '/**/*.[ch]xx', recursive=True):
            edit(f, lambda s: s.replace('.view()', '.str()'))
    edit(root + '/src/common/bspf.hxx', lambda s: s.replace('#include <string_view>\n', '#include <string_view>\n#include <unordered_map>\n', 1))
