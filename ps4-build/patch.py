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
if core == 'stella':  # the toolchain's libc++ 14 has no ostringstream::view() and fewer transitive includes
    for d in ('common', 'emucore', 'os/libretro'):
        for f in glob.glob(root + '/src/' + d + '/**/*.[ch]xx', recursive=True):
            edit(f, lambda s: s.replace('.view()', '.str()'))
    edit(root + '/src/common/bspf.hxx', lambda s: s.replace('#include <string_view>\n', '#include <string_view>\n#include <unordered_map>\n', 1))
if core == 'mesa':  # RADV for the PS4, see mesa.sh
    # The toolchain's library stubs offer a qsort_s that no header declares.
    edit(root + '/meson.build', lambda s: s.replace("  'qsort_s': '',\n", ''))
if core == 'mupen64plus_next_vulkan':  # ParaLLEl-RDP on RADV, see mesa.sh
    def sub(path, *pairs):  # every text has to be there
        def fn(s):
            for a, b in pairs:
                assert a in s, (path, a)
                s = s.replace(a, b)
            return s
        edit(root + path, fn)
    # DolphinPS4's runtime (mesa.sh) tests how this console hands out executable memory.
    # The kernel protects 16 KiB pages, and changing back and forth costs a system call per block:
    # one block that stays writable. 32 MiB hold far more RSP programs than a game has.
    sub('/mupen64plus-rsp-paraLLEl/jit_allocator.cpp',
        ('huge_va ? (1024 * 1024 * 1024)', 'huge_va ? (32 * 1024 * 1024)'),
        ('return mprotect(ptr, size, PROT_READ | PROT_WRITE) == 0;', 'return true;'),
        ('return mprotect(ptr, size, PROT_EXEC) == 0;', 'return true;'),
        ('mmap(nullptr, size, PROT_NONE,', 'mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC,'),
        ('\tblock.size = size;\n\treturn block;\n#endif', '\tif (block.code == MAP_FAILED)\n\t\tblock.code = nullptr;\n\tblock.size = size;\n\treturn block;\n#endif'))
    # The CPU recompiler calls the core with 32-bit distances, so its code stays where it is.
    sub('/mupen64plus-core/src/device/r4300/new_dynarec/new_dynarec.c',
        ('mprotect ((u_char *)g_dev.r4300.extra_memory, 1<<TARGET_SIZE_2,\n            PROT_READ | PROT_WRITE | PROT_EXEC);', 'ps4_dynarec_ready();'),
        ('/* debug */\n#define ASSEM_DEBUG 0', '''int sceKernelMprotect(const void *addr, size_t len, int prot);
int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name);
int sceKernelMapNamedSystemFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name);

/* Makes the code buffer executable, or else puts executable memory in its place. */
int ps4_dynarec_ready(void)
{
  const int rwx = 7, fixed = 0x10;
  const size_t size = NEW_DYNAREC_CACHE_SIZE;
  void *p;
  ensure_dynarec_cache_alignment();
  p = g_dev.r4300.extra_memory;
  return sceKernelMprotect(p, size, rwx) == 0
      || sceKernelMapNamedFlexibleMemory(&p, size, rwx, fixed, "n64 code") == 0
      || sceKernelMapNamedSystemFlexibleMemory(&p, size, rwx, fixed, "n64 code") == 0;
}

/* debug */
#define ASSEM_DEBUG 0'''))
    # 512 MiB for a sparse memory map do not fit into the heap; the compact one works as well.
    sub('/mupen64plus-core/src/device/memory/memory.c',
        ('if (posix_memalign(&mem_base, MB_RDRAM_DRAM_ALIGNMENT_REQUIREMENT, MB_MAX_SIZE_FULL) != 0)\n        mem_base = NULL;', 'mem_base = NULL;'),
        ('mem_base = malloc(MB_MAX_SIZE);', 'if (posix_memalign(&mem_base, MB_RDRAM_DRAM_ALIGNMENT_REQUIREMENT, MB_MAX_SIZE) != 0)\n            mem_base = NULL;'))
    # No OpenGL in this build, so no GLideN64. Own names keep its options apart from the other core's.
    sub('/libretro/libretro.c',
        ('info->library_name = "Mupen64Plus-Next";', 'info->library_name = "Mupen64Plus-Next Vulkan";'),
        ('plugin_connect_rdp_api(RDP_PLUGIN_GLIDEN64);', 'plugin_connect_rdp_api(RDP_PLUGIN_PARALLEL);'),
        ('#ifdef IOS\n       bool can_jit', '#if 1\n       extern int ps4_exec_method;\n       bool can_jit'),
        ('if (!environ_cb(RETRO_ENVIRONMENT_GET_JIT_CAPABLE, &can_jit) || !can_jit)', 'can_jit = ps4_exec_method >= 0;\n       if (!can_jit)'),
        ('             r4300_emumode = EMUMODE_DYNAREC;\n       }\n', '''             r4300_emumode = EMUMODE_DYNAREC;
       }
       {
          extern int ps4_dynarec_ready(void);
          if (r4300_emumode >= EMUMODE_DYNAREC && !ps4_dynarec_ready())
          {
             log_cb(RETRO_LOG_WARN, "No executable memory, using the cached interpreter.\\n");
             r4300_emumode = EMUMODE_INTERPRETER;
          }
       }
'''),
        ('                upscaling = 1;\n', '                upscaling = 0; /* Auto */\n'))
    sub('/libretro/libretro_core_options.h',
        ('"Select a RDP Plugin, use Angrylion (if available) for best compability, GLideN64 for Performance"', '"ParaLLEl-RDP draws on the graphics chip, Angrylion on the CPU (slow, for comparison)."'),
        ('            {"gliden64", "GLideN64"},\n            { NULL, NULL },\n        },\n        "gliden64"', '            { NULL, NULL },\n        },\n        "parallel"'),
        ('"(ParaLLEl-RDP) Upscaling factor (restart)",\n        "Upscaling factor (restart)",\n        "Apply internal upscaling factor.",',
         '"(ParaLLEl-RDP) Resolution",\n        "Resolution",\n        "Multiple of the original resolution. Auto uses up to 4x and steps down when the graphics chip cannot keep up. Applies at once.",'),
        ('            { "1x", NULL },\n            { "2x", NULL },\n            { "4x", NULL },\n            { "8x", NULL },\n            { NULL, NULL },\n        }\n',
         '            { "auto", "Auto" },\n            { "1x", NULL },\n            { "2x", NULL },\n            { "4x", NULL },\n            { "8x", NULL },\n            { NULL, NULL },\n        },\n        "auto"\n'))
    # Resolution: "Auto", and changes without a restart.
    def rdp(s):
        a = s.index('\tCommandProcessorFlags flags = 0;\n'); b = s.index('\ttimeline_value = 0;\n', a)
        body = s[a:b].replace('switch (upscaling)', 'switch (active_upscaling)').replace('if (upscaling > 1', 'if (active_upscaling > 1') \
            .replace('*device, reinterpret_cast<void *>(aligned_rdram)', '*device, rdram_ptr').replace('offset, rdram_size,', 'rdram_offset, rdram_size,')
        s = s[:a] + '''\trdram_ptr = reinterpret_cast<void *>(aligned_rdram);
	rdram_offset = offset;
	RDP::rdram_size = rdram_size;
	automatic = Automatic();
	active_upscaling = upscaling ? upscaling : automatic.level;
	if (!create_frontend())
		return false;

''' + s[b:]
        i = s.index('bool init()\n')
        return s[:i] + open(os.path.dirname(os.path.abspath(__file__)) + '/n64-auto.inc').read() + '\nstatic bool create_frontend()\n{\n' + body.rstrip() + '\n\treturn true;\n}\n\n' + s[i:]
    edit(root + '/mupen64plus-video-paraLLEl/rdp.cpp', rdp)
    sub('/mupen64plus-video-paraLLEl/rdp.cpp',
        ('unsigned upscaling = 1;', 'unsigned upscaling = 0; // 0: automatic'),
        ('\t\t\t\tfrontend->wait_for_timeline(frontend->signal_timeline());', '\t\t\t{\n\t\t\t\tGpuWait wait;\n\t\t\t\tfrontend->wait_for_timeline(frontend->signal_timeline());\n\t\t\t}'),
        ('\tvulkan->wait_sync_index(vulkan->handle);\n', '\t{\n\t\tGpuWait wait;\n\t\tvulkan->wait_sync_index(vulkan->handle);\n\t}\n'),
        ('void process_commands()\n', '''static uint64_t now_us()
{
	return uint64_t(chrono::duration_cast<chrono::microseconds>(chrono::steady_clock::now().time_since_epoch()).count());
}

static uint64_t gpu_wait_us;

// Adds up how long the emulation waits for the graphics chip.
struct GpuWait
{
	uint64_t start = now_us();
	~GpuWait() { gpu_wait_us += now_us() - start; }
};

void process_commands()
'''),
        ('#include <assert.h>\n', '#include <assert.h>\n#include <chrono>\n'),
        ('\tfrontend->begin_frame_context();\n}\n', '\tfrontend->begin_frame_context();\n\tupdate_resolution();\n}\n'))
    sub('/mupen64plus-video-paraLLEl/parallel.cpp',
        ('geom->base_width * RDP::upscaling', 'geom->base_width * (RDP::upscaling > 4 ? RDP::upscaling : 4)'),
        ('geom->base_height * RDP::upscaling', 'geom->base_height * (RDP::upscaling > 4 ? RDP::upscaling : 4)'))
    edit(root + '/mupen64plus-video-paraLLEl/parallel-rdp/util/aligned_alloc.cpp', lambda s: '#include <stdint.h>\n' + s)
