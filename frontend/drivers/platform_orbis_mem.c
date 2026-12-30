/*  RetroArch - A frontend for libretro.
 *
 *  RetroArch is free software: you can redistribute it and/or modify it under the terms
 *  of the GNU General Public License as published by the Free Software Found-
 *  ation, either version 3 of the License, or (at your option) any later version.
 *
 *  RetroArch is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 *  without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
 *  PURPOSE.  See the GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along with RetroArch.
 *  If not, see <http://www.gnu.org/licenses/>.
 */

/* Memory mapping as the cores know it from Linux, on the PS4's kernel.
 * Makefile.ps4 links every call of these functions to the versions here
 * (ld --wrap), see also platform_orbis_abi.c.
 *
 * What differs there:
 * - Anonymous memory needs the descriptor -1 (Linux ignores it), and flags
 *   that only Linux has mean something else.
 * - Address space is not reserved with mmap(PROT_NONE), which counts as
 *   memory, but with sceKernelReserveVirtualRange(). mprotect() does not
 *   make such a range usable: memory is mapped into it.
 * - Programs get no shared memory from shm_open(), which emulators use to
 *   have the same memory at several addresses. Direct memory can be mapped
 *   more than once, though (measured on a PS4 by DolphinPS4).
 * - The program's own memory may refuse to become executable. */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

/* By hand: several of the toolchain's prototypes are wrong */
int sceKernelUsleep(unsigned int usec);
size_t sceKernelGetDirectMemorySize(void);
int sceKernelEnableDmemAliasing(void);
int sceKernelAllocateDirectMemory(off_t start, off_t end, size_t size,
      size_t alignment, int type, off_t *offset);
int sceKernelReleaseDirectMemory(off_t offset, size_t size);
int sceKernelMapDirectMemory(void **addr, size_t size, int prot, int flags,
      off_t offset, size_t alignment);
int sceKernelReserveVirtualRange(void **addr, size_t size, int flags, size_t alignment);
int sceKernelMapNamedFlexibleMemory(void **addr, size_t size, int prot,
      int flags, const char *name);
int sceKernelMapNamedSystemFlexibleMemory(void **addr, size_t size, int prot,
      int flags, const char *name);
void *scePthreadSelf(void);
int scePthreadGetaffinity(void *thread, uint64_t *mask);

void *__real_mmap(void *addr, size_t size, int prot, int flags, int fd, off_t offset);
int __real_munmap(void *addr, size_t size);
int __real_mprotect(void *addr, size_t size, int prot);
int __real_shm_open(const char *name, int flags, mode_t mode);
int __real_shm_unlink(const char *name);
int __real_ftruncate(int fd, off_t size);
int __real_close(int fd);
long __real_sysconf(int name);

#define KERNEL_PAGE  0x4000UL
#define KERNEL_FIXED 0x10
#define KERNEL_ANON  0x1000
#define ROUND_DOWN(x) ((uintptr_t)(x) & ~(KERNEL_PAGE - 1))
#define ROUND_UP(x)   (((uintptr_t)(x) + KERNEL_PAGE - 1) & ~(KERNEL_PAGE - 1))

#define MAX_RANGES 64
#define MAX_SHARED 16
#define MAX_VIEWS  1024
#define SHARED_FD  0x5e000000 /* no descriptor of the kernel's */

/* Reserved address space, and a bit for each page that has memory */
static struct { uintptr_t start, end; uint8_t *used; } ranges[MAX_RANGES];

static struct
{
   off_t offset;
   size_t size;
   int open; /* a descriptor exists */
} shared[MAX_SHARED];

static struct { uintptr_t start, end; int shared; } views[MAX_VIEWS];
static int num_views;

/* Not a mutex: also used by handlers of memory faults, never while the
 * same thread is in here */
static int locked;

static void lock(void)
{
   while (__atomic_exchange_n(&locked, 1, __ATOMIC_ACQUIRE))
      sceKernelUsleep(20);
}

static void unlock(void)
{
   __atomic_store_n(&locked, 0, __ATOMIC_RELEASE);
}

static int find_range(uintptr_t start, uintptr_t end)
{
   int i;
   for (i = 0; i < MAX_RANGES; i++)
      if (ranges[i].end && start >= ranges[i].start && end <= ranges[i].end)
         return i;
   return -1;
}

static int page_used(int r, uintptr_t addr)
{
   size_t page = (addr - ranges[r].start) / KERNEL_PAGE;
   return (ranges[r].used[page >> 3] >> (page & 7)) & 1;
}

static void set_used(int r, uintptr_t start, uintptr_t end, int used)
{
   for (; start < end; start += KERNEL_PAGE)
   {
      size_t page = (start - ranges[r].start) / KERNEL_PAGE;
      if (used)
         ranges[r].used[page >> 3] |= 1 << (page & 7);
      else
         ranges[r].used[page >> 3] &= ~(1 << (page & 7));
   }
}

static void release_shared(int s)
{
   int i;
   if (shared[s].open || !shared[s].size)
      return;
   for (i = 0; i < num_views; i++)
      if (views[i].shared == s)
         return;
   sceKernelReleaseDirectMemory(shared[s].offset, shared[s].size);
   shared[s].size = 0;
}

/* These addresses are something else now */
static void forget_views(uintptr_t start, uintptr_t end)
{
   int i;
   for (i = num_views - 1; i >= 0; i--)
   {
      int s = views[i].shared;
      if (views[i].end <= start || views[i].start >= end)
         continue;
      if (views[i].start < start && views[i].end > end)
      {
         if (num_views < MAX_VIEWS)
         {
            views[num_views]         = views[i];
            views[num_views++].start = end;
         }
         views[i].end = start;
      }
      else if (views[i].start < start)
         views[i].end = start;
      else if (views[i].end > end)
         views[i].start = end;
      else
      {
         views[i] = views[--num_views];
         release_shared(s);
      }
   }
}

static int map_memory(void **addr, size_t size, int prot, int flags)
{
   void *want = *addr;
   /* The first is what a program has, and there is little of it */
   int ret    = sceKernelMapNamedFlexibleMemory(addr, size, prot, flags, "core");
   if (ret)
   {
      *addr = want;
      ret   = sceKernelMapNamedSystemFlexibleMemory(addr, size, prot, flags, "core");
   }
   return ret;
}

static void *reserve(void *addr, size_t size, int fixed)
{
   int i;
   uint8_t *used;
   uintptr_t start = (uintptr_t)addr;

   if (fixed)
   {
      int r = find_range(start, start + size);
      __real_munmap(addr, size);
      forget_views(start, start + size);
      if (r >= 0)
         set_used(r, start, start + size, 0);
      if (     sceKernelReserveVirtualRange(&addr, size, KERNEL_FIXED, 0)
            || (uintptr_t)addr != start)
         return MAP_FAILED;
   }
   else if (sceKernelReserveVirtualRange(&addr, size, 0, 0x10000))
      return MAP_FAILED;
   /* Nothing new to the kernel, but the emulator shadPS4 only takes the
    * access away when this changes something */
   __real_mprotect(addr, size, PROT_READ);
   __real_mprotect(addr, size, PROT_NONE);
   if (fixed && find_range(start, start + size) >= 0)
      return addr;

   for (i = 0; i < MAX_RANGES && ranges[i].end; i++);
   used = i < MAX_RANGES
      ? (uint8_t*)__real_mmap(NULL, ROUND_UP(size / KERNEL_PAGE / 8 + 1),
            PROT_READ | PROT_WRITE, MAP_PRIVATE | KERNEL_ANON, -1, 0)
      : (uint8_t*)MAP_FAILED;
   if (used == MAP_FAILED)
   {
      __real_munmap(addr, size);
      return MAP_FAILED;
   }
   ranges[i].start = (uintptr_t)addr;
   ranges[i].end   = (uintptr_t)addr + size;
   ranges[i].used  = used;
   return addr;
}

static void *map_shared(int s, void *addr, size_t size, int prot, int fixed, off_t offset)
{
   int r;
   uintptr_t start = (uintptr_t)addr;

   if (     !shared[s].size || (size_t)offset + size > shared[s].size
         || num_views >= MAX_VIEWS || (offset & (KERNEL_PAGE - 1)))
      return MAP_FAILED;
   if (sceKernelMapDirectMemory(&addr, size, prot, fixed ? KERNEL_FIXED : 0,
            shared[s].offset + offset, KERNEL_PAGE))
      return MAP_FAILED;
   if (fixed)
   {
      forget_views(start, start + size);
      if ((r = find_range(start, start + size)) >= 0)
         set_used(r, start, start + size, 1);
   }
   views[num_views].start    = (uintptr_t)addr;
   views[num_views].end      = (uintptr_t)addr + size;
   views[num_views++].shared = s;
   return addr;
}

void *__wrap_mmap(void *addr, size_t size, int prot, int flags, int fd, off_t offset)
{
   void *ret;
   int s     = fd - SHARED_FD;
   int fixed = flags & MAP_FIXED;

   if (!size)
   {
      errno = EINVAL;
      return MAP_FAILED;
   }

   if (!(flags & KERNEL_ANON) && s >= 0 && s < MAX_SHARED)
   {
      size = ROUND_UP(size);
      lock();
      ret  = map_shared(s, addr, size, prot, fixed, offset);
      unlock();
   }
   else if (!(flags & KERNEL_ANON))
      return __real_mmap(addr, size, prot, flags, fd, offset);
   else if (prot == PROT_NONE)
   {
      size = ROUND_UP(size);
      lock();
      ret  = reserve(addr, size, fixed);
      unlock();
   }
   else
   {
      size = ROUND_UP(size);
      ret  = __real_mmap(addr, size, prot,
            (flags & (MAP_SHARED | MAP_PRIVATE | MAP_FIXED)) | KERNEL_ANON, -1, 0);
      if (ret == MAP_FAILED)
      {
         void *p = addr;
         if (!map_memory(&p, size, prot, fixed))
            ret = p;
      }
      if (fixed && ret != MAP_FAILED)
      {
         int r;
         uintptr_t start = (uintptr_t)addr;
         lock();
         forget_views(start, start + size);
         if ((r = find_range(start, start + size)) >= 0)
            set_used(r, start, start + size, 1);
         unlock();
      }
   }
   if (ret == MAP_FAILED)
      errno = ENOMEM;
   return ret;
}

int __wrap_munmap(void *addr, size_t size)
{
   int i, ret;
   uintptr_t start = ROUND_DOWN(addr);
   uintptr_t end   = ROUND_UP((uintptr_t)addr + size);

   lock();
   ret = __real_munmap((void*)start, end - start);
   if (!ret)
   {
      forget_views(start, end);
      for (i = 0; i < MAX_RANGES; i++)
      {
         size_t pages;
         uint8_t *used = ranges[i].used;
         if (!ranges[i].end || ranges[i].end <= start || ranges[i].start >= end)
            continue;
         pages = (ranges[i].end - ranges[i].start) / KERNEL_PAGE;
         if (start <= ranges[i].start && end >= ranges[i].end)
         {
            ranges[i].end = 0;
            __real_munmap(used, ROUND_UP(pages / 8 + 1));
         }
         else if (end >= ranges[i].end)
            ranges[i].end = start;
         else if (start > ranges[i].start)
            set_used(i, start, end, 0); /* a hole */
         else
         {
            /* The first part is gone: the bits stay where they are */
            set_used(i, ranges[i].start, end, 0);
         }
      }
   }
   unlock();
   return ret;
}

/* Another way to executable memory at the same address, with the contents */
static int replace_executable(uintptr_t start, uintptr_t end, int prot)
{
   int ret     = -1;
   void *addr  = (void*)start;
   size_t size = end - start;
   void *copy  = __real_mmap(NULL, size, PROT_READ | PROT_WRITE,
         MAP_PRIVATE | KERNEL_ANON, -1, 0);

   if (copy == MAP_FAILED)
      return -1;
   memcpy(copy, addr, size);
   if (     !map_memory(&addr, size, PROT_READ | PROT_WRITE | PROT_EXEC, KERNEL_FIXED)
         && (uintptr_t)addr == start)
   {
      memcpy(addr, copy, size);
      ret = prot & PROT_WRITE ? 0 : __real_mprotect(addr, size, prot);
   }
   __real_munmap(copy, size);
   return ret;
}

int __wrap_mprotect(void *addr, size_t size, int prot)
{
   int r;
   int ret         = 0;
   uintptr_t start = ROUND_DOWN(addr);
   uintptr_t end   = ROUND_UP((uintptr_t)addr + size);

   lock();
   if ((r = find_range(start, end)) < 0)
   {
      unlock();
      if (!(ret = __real_mprotect((void*)start, end - start, prot)))
         return 0;
      return (prot & PROT_EXEC) ? replace_executable(start, end, prot) : ret;
   }
   while (start < end && !ret)
   {
      int used       = page_used(r, start);
      uintptr_t next = start + KERNEL_PAGE;
      void *p        = (void*)start;
      while (next < end && page_used(r, next) == used)
         next += KERNEL_PAGE;
      if (used)
      {
         if ((ret = __real_mprotect(p, next - start, prot)) && (prot & PROT_EXEC))
            ret = replace_executable(start, next, prot);
      }
      else if (prot != PROT_NONE)
      {
         if (map_memory(&p, next - start, prot, KERNEL_FIXED))
         {
            errno = ENOMEM;
            ret   = -1;
         }
         else
            set_used(r, start, next, 1);
      }
      start = next;
   }
   unlock();
   return ret;
}

int __wrap_shm_open(const char *name, int flags, mode_t mode)
{
   int i;

   lock();
   for (i = 0; i < MAX_SHARED && (shared[i].open || shared[i].size); i++);
   if (i < MAX_SHARED)
      shared[i].open = 1;
   unlock();
   if (i < MAX_SHARED)
      return SHARED_FD + i;
   errno = ENFILE;
   return -1;
}

int __wrap_shm_unlink(const char *name)
{
   return 0;
}

int __wrap_ftruncate(int fd, off_t size)
{
   static int aliasing;
   int ret = -1;
   int s   = fd - SHARED_FD;

   if (s < 0 || s >= MAX_SHARED)
      return __real_ftruncate(fd, size);
   lock();
   if (!aliasing)
   {
      aliasing = 1;
      sceKernelEnableDmemAliasing();
   }
   size = ROUND_UP(size);
   if (shared[s].size)
      ret = (size_t)size <= shared[s].size ? 0 : -1;
   else if (!sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(),
            size, 0x10000, 0 /* cached */, &shared[s].offset))
   {
      shared[s].size = size;
      ret            = 0;
   }
   unlock();
   if (ret)
      errno = ENOMEM;
   return ret;
}

int __wrap_close(int fd)
{
   int s = fd - SHARED_FD;

   if (s < 0 || s >= MAX_SHARED)
      return __real_close(fd);
   lock();
   shared[s].open = 0;
   release_shared(s);
   unlock();
   return 0;
}

/* The toolchain asks for the affinity of nothing and counts one processor */
long __wrap_sysconf(int name)
{
   if (name == _SC_NPROCESSORS_ONLN || name == _SC_NPROCESSORS_CONF)
   {
      uint64_t mask = 0;
      if (!scePthreadGetaffinity(scePthreadSelf(), &mask) && mask)
         return __builtin_popcountll(mask);
   }
   return __real_sysconf(name);
}
