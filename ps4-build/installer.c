/* "RetroArch Cores": copies the cores in this package to the place where
 * RetroArch looks for them. A PS4 title cannot open another title's
 * package, and the cores have to stay below /data/self/ to be started.
 *
 * Every file is written beside its target and renamed, so an interrupted
 * run leaves no half core behind; the next run carries on. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <orbis/libkernel.h>

#define SRC_CORES "/app0/cores"
#define DST_ROOT  "/data/self/retroarch-1.22"
#define DST_CORES DST_ROOT "/cores"
#define SRC_ID    "/app0/build-id.txt"
#define DST_ID    DST_ROOT "/build-id.txt"
#define SRC_PSP   "/app0/system/PPSSPP"
#define DST_PSP   "/data/retroarch/system/PPSSPP"

static char buf[4 * 1024 * 1024];
static unsigned done, total, failed, copied;
static int last_error;

static void notify(const char *fmt, ...)
{
   static OrbisNotificationRequest req;
   va_list ap;
   memset(&req, 0, sizeof(req));
   req.type     = NotificationRequest;
   req.targetId = -1;
   va_start(ap, fmt);
   vsnprintf(req.message, sizeof(req.message), fmt, ap);
   va_end(ap);
   sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

static int read_id(const char *path, char *id, size_t len)
{
   ssize_t n;
   int fd = open(path, O_RDONLY);
   id[0]  = '\0';
   if (fd < 0)
      return -1;
   n = read(fd, id, len - 1);
   close(fd);
   if (n < 0)
      return -1;
   id[n] = '\0';
   return 0;
}

static int write_all(int fd, const char *p, size_t len)
{
   while (len)
   {
      ssize_t w = write(fd, p, len);
      if (w <= 0)
         return -1;
      p   += w;
      len -= (size_t)w;
   }
   return 0;
}

static int copy_file(const char *src, const char *dst)
{
   char part[1024];
   ssize_t n;
   int ret = -1;
   int in  = open(src, O_RDONLY);
   int out;

   if (in < 0)
   {
      last_error = errno;
      return -1;
   }
   snprintf(part, sizeof(part), "%s.part", dst);
   out = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0777);
   if (out >= 0)
   {
      while ((n = read(in, buf, sizeof(buf))) > 0)
         if (write_all(out, buf, (size_t)n) != 0)
            break;
      ret = n == 0 ? 0 : -1;
      if (ret)
         last_error = errno;
      if (close(out) != 0)
         ret = -1;
      if (!ret)
      {
         chmod(part, 0777);
         if (rename(part, dst) != 0)
         {
            last_error = errno;
            ret        = -1;
         }
      }
      if (ret)
         unlink(part);
   }
   else
      last_error = errno;
   close(in);
   return ret;
}

/* With count set, only counts the files. force replaces files of equal size. */
static void walk(const char *src, const char *dst, int count, int force)
{
   struct dirent *e;
   DIR *d = opendir(src);

   if (!d)
      return;
   if (!count)
      mkdir(dst, 0777);
   while ((e = readdir(d)))
   {
      char s[1024], t[1024];
      struct stat a, b;

      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
         continue;
      snprintf(s, sizeof(s), "%s/%s", src, e->d_name);
      snprintf(t, sizeof(t), "%s/%s", dst, e->d_name);
      if (stat(s, &a) != 0)
         continue;
      if (S_ISDIR(a.st_mode))
      {
         walk(s, t, count, force);
         continue;
      }
      if (count)
      {
         total++;
         continue;
      }
      if (force || stat(t, &b) != 0 || b.st_size != a.st_size)
      {
         if (copy_file(s, t) == 0)
            copied++;
         else
            failed++;
      }
      done++;
      if (!strcmp(src, SRC_CORES) && done % 10 == 0)
         notify("RetroArch Cores: %u von %u", done, total);
   }
   closedir(d);
}

int main(void)
{
   char id[128], old[128];
   int force;

   read_id(SRC_ID, id, sizeof(id));
   force = read_id(DST_ID, old, sizeof(old)) != 0 || strcmp(id, old) != 0;

   mkdir("/data/self", 0777);
   mkdir(DST_ROOT, 0777);
   mkdir("/data/retroarch", 0777);
   mkdir("/data/retroarch/system", 0777);

   walk(SRC_CORES, DST_CORES, 1, 0);
   notify("RetroArch Cores: kopiere %u Cores\nBitte die App nicht beenden", total);
   walk(SRC_CORES, DST_CORES, 0, force);
   /* Never replaces PPSSPP files that are there already. */
   {
      struct stat st;
      if (stat(DST_PSP "/compat.ini", &st) != 0)
         walk(SRC_PSP, DST_PSP, 0, 0);
   }

   if (failed || !total)
      notify("RetroArch Cores: Fehler %d bei %u Dateien\nGenug Speicher frei? Danach erneut starten",
            last_error, failed);
   else
   {
      int fd = open(DST_ID, O_WRONLY | O_CREAT | O_TRUNC, 0777);
      if (fd >= 0)
      {
         write_all(fd, id, strlen(id));
         close(fd);
      }
      notify(copied ? "RetroArch Cores: fertig, %u Cores installiert\nJetzt RetroArch starten"
            : "RetroArch Cores: %u Cores sind schon aktuell", total);
   }
   sceKernelUsleep(8000000);
   kill(getpid(), SIGTERM);
   return 0;
}
