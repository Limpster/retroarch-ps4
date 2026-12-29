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

/* Differences between the OpenOrbis headers (musl, with Linux numbers and
 * type sizes) and the PS4's kernel library (FreeBSD 9), for RetroArch, the
 * cores and the toolchain's prebuilt libraries alike: Makefile.ps4 links
 * every call of these functions to the versions here (ld --wrap). */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* the registers' names in <signal.h> */
#endif
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <ucontext.h>

/* ps4-build/toolchain.sh corrects these in the headers */
_Static_assert(offsetof(struct stat, st_atim) == 24
      && offsetof(struct stat, st_size) == 72
      && sizeof(struct stat) == 120, "struct stat");
_Static_assert(offsetof(struct flock, l_type) == 20
      && sizeof(struct flock) == 32, "struct flock");
_Static_assert(offsetof(struct sockaddr_storage, ss_family) == 1
      && sizeof(struct sockaddr_storage) == 128, "struct sockaddr_storage");
_Static_assert(CLOCK_MONOTONIC == 4 && MSG_DONTWAIT == 0x80, "constants");

int sceKernelUsleep(unsigned int usec);

/* Threads
 *
 * An attribute object is a pointer to the kernel library, which stores all
 * eight bytes of it, but only four bytes in the headers: initializing one
 * destroyed what came after it. libc++'s std::recursive_mutex damaged a
 * register of its caller that way. Here, the four bytes hold the settings,
 * and the kernel library's object exists only while it is used. */

#define ATTR_TYPE(a)     ((a) & 0xf)          /* 0: not set */
#define ATTR_SHARED      0x10
#define ATTR_PROTOCOL(a) (((a) >> 8) & 0xf)
#define ATTR_CLOCK(a)    (((a) >> 8) & 0xff)  /* the clock's number + 1 */

int __real_pthread_mutexattr_init(void **attr);
int __real_pthread_mutexattr_destroy(void **attr);
int __real_pthread_mutexattr_settype(void **attr, int type);
int __real_pthread_mutexattr_setpshared(void **attr, int shared);
int __real_pthread_mutexattr_setprotocol(void **attr, int protocol);
int __real_pthread_mutex_init(pthread_mutex_t *mutex, void **attr);
int __real_pthread_condattr_init(void **attr);
int __real_pthread_condattr_destroy(void **attr);
int __real_pthread_condattr_setclock(void **attr, clockid_t clock);
int __real_pthread_condattr_setpshared(void **attr, int shared);
int __real_pthread_cond_init(pthread_cond_t *cond, void **attr);

int __wrap_pthread_mutexattr_init(uint32_t *attr)
{
   *attr = 0;
   return 0;
}

int __wrap_pthread_mutexattr_destroy(uint32_t *attr)
{
   return 0;
}

int __wrap_pthread_mutexattr_settype(uint32_t *attr, int type)
{
   if (type < PTHREAD_MUTEX_ERRORCHECK || type > 4)
      return EINVAL;
   *attr = (*attr & ~0xfu) | type;
   return 0;
}

int __wrap_pthread_mutexattr_gettype(const uint32_t *attr, int *type)
{
   *type = ATTR_TYPE(*attr) ? ATTR_TYPE(*attr) : PTHREAD_MUTEX_DEFAULT;
   return 0;
}

int __wrap_pthread_mutexattr_setpshared(uint32_t *attr, int shared)
{
   *attr = (*attr & ~ATTR_SHARED) | (shared ? ATTR_SHARED : 0);
   return 0;
}

int __wrap_pthread_mutexattr_getpshared(const uint32_t *attr, int *shared)
{
   *shared = (*attr & ATTR_SHARED) ? 1 : 0;
   return 0;
}

int __wrap_pthread_mutexattr_setprotocol(uint32_t *attr, int protocol)
{
   if (protocol < 0 || protocol > 2)
      return EINVAL;
   *attr = (*attr & ~0xf00u) | (protocol << 8);
   return 0;
}

int __wrap_pthread_mutexattr_getprotocol(const uint32_t *attr, int *protocol)
{
   *protocol = ATTR_PROTOCOL(*attr);
   return 0;
}

int __wrap_pthread_mutex_init(pthread_mutex_t *mutex, const uint32_t *attr)
{
   int ret;
   void *real[2] = {0};

   if (!attr || !*attr)
      return __real_pthread_mutex_init(mutex, NULL);
   if ((ret = __real_pthread_mutexattr_init(real)))
      return ret;
   if (ATTR_TYPE(*attr))
      ret = __real_pthread_mutexattr_settype(real, ATTR_TYPE(*attr));
   if (!ret && (*attr & ATTR_SHARED))
      ret = __real_pthread_mutexattr_setpshared(real, 1);
   if (!ret && ATTR_PROTOCOL(*attr))
      ret = __real_pthread_mutexattr_setprotocol(real, ATTR_PROTOCOL(*attr));
   if (!ret)
      ret = __real_pthread_mutex_init(mutex, real);
   __real_pthread_mutexattr_destroy(real);
   return ret;
}

int __wrap_pthread_condattr_init(uint32_t *attr)
{
   *attr = 0;
   return 0;
}

int __wrap_pthread_condattr_destroy(uint32_t *attr)
{
   return 0;
}

int __wrap_pthread_condattr_setclock(uint32_t *attr, clockid_t clock)
{
   /* What FreeBSD accepts: real time, virtual, profiling, monotonic */
   if (clock != 0 && clock != 1 && clock != 2 && clock != 4)
      return EINVAL;
   *attr = (*attr & ~0xff00u) | ((clock + 1) << 8);
   return 0;
}

int __wrap_pthread_condattr_getclock(const uint32_t *attr, clockid_t *clock)
{
   *clock = ATTR_CLOCK(*attr) ? ATTR_CLOCK(*attr) - 1 : 0;
   return 0;
}

int __wrap_pthread_condattr_setpshared(uint32_t *attr, int shared)
{
   *attr = (*attr & ~ATTR_SHARED) | (shared ? ATTR_SHARED : 0);
   return 0;
}

int __wrap_pthread_condattr_getpshared(const uint32_t *attr, int *shared)
{
   *shared = (*attr & ATTR_SHARED) ? 1 : 0;
   return 0;
}

int __wrap_pthread_cond_init(pthread_cond_t *cond, const uint32_t *attr)
{
   int ret;
   void *real[2] = {0};

   if (!attr || !*attr)
      return __real_pthread_cond_init(cond, NULL);
   if ((ret = __real_pthread_condattr_init(real)))
      return ret;
   if (ATTR_CLOCK(*attr))
      ret = __real_pthread_condattr_setclock(real, ATTR_CLOCK(*attr) - 1);
   if (!ret && (*attr & ATTR_SHARED))
      ret = __real_pthread_condattr_setpshared(real, 1);
   if (!ret)
      ret = __real_pthread_cond_init(cond, real);
   __real_pthread_condattr_destroy(real);
   return ret;
}

/* The kernel library's pthread_once_t has 16 bytes, the headers' has four.
 * 0: PTHREAD_ONCE_INIT, 1: running, 2: done */
int __wrap_pthread_once(int *once, void (*init)(void))
{
   int expected = 0;

   if (__atomic_load_n(once, __ATOMIC_ACQUIRE) == 2)
      return 0;
   if (__atomic_compare_exchange_n(once, &expected, 1, 0,
            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
   {
      init();
      __atomic_store_n(once, 2, __ATOMIC_RELEASE);
      return 0;
   }
   /* Not sched_yield(), which only lets threads of the same priority run */
   while (__atomic_load_n(once, __ATOMIC_ACQUIRE) != 2)
      sceKernelUsleep(50);
   return 0;
}

/* Semaphores
 *
 * The toolchain's C library hands them to the kernel's ksem_*() calls, with
 * the object's address where the kernel expects its number: none of them
 * worked, waiting returned at once. */

struct orbis_sem
{
   pthread_mutex_t *lock; /* and the condition variable behind it */
   int count;
};

struct orbis_sem_lock
{
   pthread_mutex_t mutex;
   pthread_cond_t cond;
};

#define SEM_LOCK(sem) ((struct orbis_sem_lock*)(sem)->lock)

int __wrap_sem_init(struct orbis_sem *sem, int shared, unsigned value)
{
   struct orbis_sem_lock *lock;

   if (shared)
   {
      errno = ENOSYS;
      return -1;
   }
   if (!(lock = (struct orbis_sem_lock*)calloc(1, sizeof(*lock))))
   {
      errno = ENOMEM;
      return -1;
   }
   pthread_mutex_init(&lock->mutex, NULL);
   pthread_cond_init(&lock->cond, NULL);
   sem->lock  = &lock->mutex;
   sem->count = (int)value;
   return 0;
}

int __wrap_sem_destroy(struct orbis_sem *sem)
{
   struct orbis_sem_lock *lock = SEM_LOCK(sem);

   if (!lock)
   {
      errno = EINVAL;
      return -1;
   }
   /* A thread in sem_post() may have to leave it first */
   pthread_mutex_lock(&lock->mutex);
   pthread_mutex_unlock(&lock->mutex);
   pthread_cond_destroy(&lock->cond);
   pthread_mutex_destroy(&lock->mutex);
   free(lock);
   sem->lock = NULL;
   return 0;
}

int __wrap_sem_post(struct orbis_sem *sem)
{
   struct orbis_sem_lock *lock = SEM_LOCK(sem);

   if (!lock)
   {
      errno = EINVAL;
      return -1;
   }
   pthread_mutex_lock(&lock->mutex);
   sem->count++;
   pthread_cond_signal(&lock->cond);
   pthread_mutex_unlock(&lock->mutex);
   return 0;
}

int __wrap_sem_timedwait(struct orbis_sem *sem, const struct timespec *until)
{
   int ret                     = 0;
   struct orbis_sem_lock *lock = SEM_LOCK(sem);

   if (!lock)
   {
      errno = EINVAL;
      return -1;
   }
   pthread_mutex_lock(&lock->mutex);
   while (sem->count <= 0 && !ret)
      ret = until
         ? pthread_cond_timedwait(&lock->cond, &lock->mutex, until)
         : pthread_cond_wait(&lock->cond, &lock->mutex);
   if (sem->count > 0)
   {
      sem->count--;
      ret = 0;
   }
   pthread_mutex_unlock(&lock->mutex);
   if (!ret)
      return 0;
   errno = ret;
   return -1;
}

int __wrap_sem_wait(struct orbis_sem *sem)
{
   return __wrap_sem_timedwait(sem, NULL);
}

int __wrap_sem_trywait(struct orbis_sem *sem)
{
   int ret                     = -1;
   struct orbis_sem_lock *lock = SEM_LOCK(sem);

   if (!lock)
   {
      errno = EINVAL;
      return -1;
   }
   pthread_mutex_lock(&lock->mutex);
   if (sem->count > 0)
   {
      sem->count--;
      ret = 0;
   }
   pthread_mutex_unlock(&lock->mutex);
   if (ret)
      errno = EAGAIN;
   return ret;
}

int __wrap_sem_getvalue(struct orbis_sem *sem, int *value)
{
   *value = sem->count;
   return 0;
}

/* Files: the kernel's answer to access() is not to be relied on, what
 * matters is whether the file is there */

int __wrap_access(const char *path, int mode)
{
   struct stat st;
   return stat(path, &st) ? -1 : 0;
}

/* Working directory
 *
 * The toolchain's getcwd() always fails. */

int __real_chdir(const char *path);
static char orbis_cwd[1024] = "/";

int __wrap_chdir(const char *path)
{
   int ret = __real_chdir(path);
   if (!ret && path[0] == '/' && strlen(path) < sizeof(orbis_cwd))
      strcpy(orbis_cwd, path);
   return ret;
}

char *__wrap_getcwd(char *buf, size_t size)
{
   size_t len = strlen(orbis_cwd) + 1;

   if (!buf)
   {
      if (size < len)
         size = len;
      if (!(buf = (char*)malloc(size)))
         return NULL;
   }
   else if (size < len)
   {
      errno = size ? ERANGE : EINVAL;
      return NULL;
   }
   memcpy(buf, orbis_cwd, len);
   return buf;
}

/* The toolchain's realpath() asks Linux's /proc and always fails. There are
 * no links to follow, so it is enough to clean up the path. */

char *__wrap_realpath(const char *path, char *resolved)
{
   struct stat st;
   char tmp[2 * sizeof(orbis_cwd)];
   char out[sizeof(orbis_cwd)];
   char *part, *next;
   size_t len = 0;

   if (!path || !*path)
   {
      errno = path ? ENOENT : EINVAL;
      return NULL;
   }
   if (snprintf(tmp, sizeof(tmp), "%s/%s", *path == '/' ? "" : orbis_cwd,
            path) >= (int)sizeof(out))
   {
      errno = ENAMETOOLONG;
      return NULL;
   }
   if (stat(path, &st))
      return NULL;

   for (part = tmp; part; part = next)
   {
      if ((next = strchr(part, '/')))
         *next++ = '\0';
      if (!*part || !strcmp(part, "."))
         continue;
      if (!strcmp(part, ".."))
         while (len && out[--len] != '/');
      else
      {
         out[len++] = '/';
         memcpy(out + len, part, strlen(part));
         len += strlen(part);
      }
   }
   if (!len)
      out[len++] = '/';
   out[len] = '\0';
   return resolved ? strcpy(resolved, out) : strdup(out);
}

/* Signals
 *
 * Recompilers write-protect memory and handle the fault. The headers'
 * SA_SIGINFO is the kernel's SA_RESETHAND: a handler got no siginfo_t (its
 * pointer was the signal's code, 1 or 2) and was removed after the first
 * fault. Registers are in another order in the context, too, SIGBUS has
 * another number, and the kernel reports a write to protected memory as
 * SIGBUS where Linux has SIGSEGV. */

#define KERNEL_SIGBUS         10
#define KERNEL_BUS_PAGE_FAULT 12
#define KERNEL_SIGNALS        128

struct kernel_sigaction
{
   void (*handler)(int, siginfo_t*, void*);
   int flags;
   sigset_t mask;
};

int __real_sigaction(int sig, const struct kernel_sigaction *act,
      struct kernel_sigaction *old);

static struct
{
   void (*handler)(int, siginfo_t*, void*);
   int flags;
} orbis_signals[KERNEL_SIGNALS];

static const struct { unsigned header; int kernel; } orbis_sa_flags[] = {
   { SA_NOCLDSTOP, 0x08 }, { SA_NOCLDWAIT, 0x20 }, { SA_SIGINFO,   0x40 },
   { SA_ONSTACK,   0x01 }, { SA_RESTART,   0x02 }, { SA_NODEFER,   0x10 },
   { SA_RESETHAND, 0x04 }
};

/* The kernel's order: rdi, rsi, rdx, rcx, r8, r9, rax, rbx, rbp, r10 to r15
 * from the second word of the machine context, which starts 0x40 bytes into
 * the context (measured on a PS4 by DolphinPS4; 0x10 in FreeBSD) */
static const struct { uint8_t header, kernel; } orbis_registers[] = {
   { REG_RDI,  1 }, { REG_RSI,  2 }, { REG_RDX,  3 }, { REG_RCX,  4 },
   { REG_R8,   5 }, { REG_R9,   6 }, { REG_RAX,  7 }, { REG_RBX,  8 },
   { REG_RBP,  9 }, { REG_R10, 10 }, { REG_R11, 11 }, { REG_R12, 12 },
   { REG_R13, 13 }, { REG_R14, 14 }, { REG_R15, 15 }, { REG_RIP, 20 },
   { REG_EFL, 22 }, { REG_RSP, 23 }
};

static void orbis_signal_handler(int sig, siginfo_t *info, void *context)
{
   size_t i;
   ucontext_t uc;
   int saved_errno = errno;
   int64_t *regs   = (int64_t*)((char*)context + 0x40);
   int from        = sig;
   siginfo_t si    = *info;

   if (sig == KERNEL_SIGBUS)
   {
      if (si.si_code == KERNEL_BUS_PAGE_FAULT && orbis_signals[SIGSEGV].handler)
      {
         from       = SIGSEGV;
         si.si_code = SEGV_ACCERR;
      }
      else if (si.si_code == KERNEL_BUS_PAGE_FAULT)
         si.si_code = BUS_ADRERR;
   }

   if (!orbis_signals[from].handler)
   {
      /* Nobody wants it: the fault happens again and ends the program */
      struct kernel_sigaction dfl;
      memset(&dfl, 0, sizeof(dfl));
      __real_sigaction(sig, &dfl, NULL);
      return;
   }

   si.si_signo = from == KERNEL_SIGBUS ? SIGBUS : from;
   /* The address of the memory, not of the instruction, as FreeBSD has it
    * in both places and the emulator shadPS4 only in the context */
   if (from == SIGSEGV && regs[17])
      si.si_addr = (void*)regs[17];

   memset(&uc, 0, sizeof(uc));
   for (i = 0; i < sizeof(orbis_registers) / sizeof(orbis_registers[0]); i++)
      uc.uc_mcontext.gregs[orbis_registers[i].header] = regs[orbis_registers[i].kernel];
   uc.uc_mcontext.gregs[REG_TRAPNO] = (uint32_t)regs[16];
   uc.uc_mcontext.gregs[REG_CR2]    = regs[17];
   uc.uc_mcontext.gregs[REG_ERR]    = regs[19];
   memcpy(&uc.uc_sigmask, context, sizeof(uc.uc_sigmask));

   orbis_signals[from].handler(si.si_signo, &si, &uc);

   for (i = 0; i < sizeof(orbis_registers) / sizeof(orbis_registers[0]); i++)
      regs[orbis_registers[i].kernel] = uc.uc_mcontext.gregs[orbis_registers[i].header];
   errno = saved_errno;
}

int __wrap_sigaction(int sig, const struct sigaction *act, struct sigaction *old)
{
   size_t i;
   struct kernel_sigaction kact, kold;
   int ksig = sig == SIGBUS ? KERNEL_SIGBUS : sig;

   if (ksig <= 0 || ksig >= KERNEL_SIGNALS)
   {
      errno = EINVAL;
      return -1;
   }

   if (__real_sigaction(ksig, NULL, &kold))
      return -1;
   if (old)
   {
      memset(old, 0, sizeof(*old));
      old->sa_mask = kold.mask;
      if (kold.handler != orbis_signal_handler)
      {
         old->sa_sigaction = kold.handler;
         for (i = 0; i < sizeof(orbis_sa_flags) / sizeof(orbis_sa_flags[0]); i++)
            if (kold.flags & orbis_sa_flags[i].kernel)
               old->sa_flags |= orbis_sa_flags[i].header;
      }
      else if (orbis_signals[ksig].handler)
      {
         old->sa_sigaction = orbis_signals[ksig].handler;
         old->sa_flags     = orbis_signals[ksig].flags;
      }
      /* else ours, for SIGSEGV's sake: SIG_DFL to the caller */
   }
   if (!act)
      return 0;

   memset(&kact, 0, sizeof(kact));
   kact.mask = act->sa_mask;
   for (i = 0; i < sizeof(orbis_sa_flags) / sizeof(orbis_sa_flags[0]); i++)
      if ((unsigned)act->sa_flags & orbis_sa_flags[i].header)
         kact.flags |= orbis_sa_flags[i].kernel;

   if (act->sa_handler == SIG_DFL || act->sa_handler == SIG_IGN)
   {
      kact.handler                = act->sa_sigaction;
      orbis_signals[ksig].handler = NULL;
      /* SIGBUS stays ours as long as there is a handler for SIGSEGV */
      if (ksig == KERNEL_SIGBUS && orbis_signals[SIGSEGV].handler)
         return 0;
   }
   else
   {
      kact.handler                = orbis_signal_handler;
      kact.flags                 |= 0x40;
      orbis_signals[ksig].flags   = act->sa_flags;
      orbis_signals[ksig].handler = act->sa_sigaction;
   }

   if (__real_sigaction(ksig, &kact, NULL))
      return -1;
   if (ksig == SIGSEGV && !orbis_signals[KERNEL_SIGBUS].handler)
      __real_sigaction(KERNEL_SIGBUS, &kact, NULL);
   return 0;
}
