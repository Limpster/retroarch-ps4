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
    def assets(s):  # without system/PPSSPP, use the data files bundled in the package
        n = s.replace('   retro_base_dir /= "PPSSPP";\n', '''   retro_base_dir /= "PPSSPP";
   Path retro_asset_dir = retro_base_dir;
   if (!File::Exists(retro_base_dir / "compat.ini") && File::Exists(Path("/app0/ppsspp/compat.ini")))
      retro_asset_dir = Path("/app0/ppsspp");
''').replace('File::Exists(Path(retro_base_dir / "compat.ini"))', 'File::Exists(Path(retro_asset_dir / "compat.ini"))')
        n = n.replace('new DirectoryReader(retro_base_dir)', 'new DirectoryReader(retro_asset_dir)')
        assert n.count('retro_asset_dir') == 4, 'ppsspp asset patch no longer applies'
        return n
    edit(root + '/libretro/libretro.cpp', assets)
if core == 'flycast':
    edit(root + '/core/deps/glsm/glsm.c', lambda s: s.replace('#ifdef CORE\n', '#if defined(CORE) && !defined(HAVE_OPENGLES)\n'))
    for f in ('hw/arm7/arm7_rec.c', 'hw/aica/dsp_x64.c', 'hw/sh4/dyna/driver.c'):  # code buffers inside .text, as on Linux
        edit(root + '/core/' + f, lambda s: s.replace('defined(__linux__)', '(defined(__linux__) || defined(__FreeBSD__))'))
if core == 'pcsx_rearmed':
    edit(root + '/frontend/main.c', lambda s: s.replace('__has_builtin(__builtin_cpu_init)', '0'))
if core == 'desmume':
    d = root + '/desmume/src/'
    edit(d + 'wifi.cpp', lambda s: s.replace('|| defined(__EMSCRIPTEN__) || defined(WEBOS)', '|| defined(__EMSCRIPTEN__) || defined(WEBOS) || 1'))
    edit(d + 'frontend/libretro/Makefile.libretro', lambda s: s.replace(
        '-lpthread -lGL -lpcap\n         CXXFLAGS += -DHAVE_OPENGL -std=gnu++11\n         DESMUME_OPENGL = 1\n         DESMUME_OPENGL_CORE = 1',
        '-lpthread\n         CXXFLAGS += -std=gnu++11\n         DESMUME_OPENGL = 0\n         DESMUME_OPENGL_CORE = 0'))
