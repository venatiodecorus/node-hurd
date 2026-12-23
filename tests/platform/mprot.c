/* mprotect / mmap semantics probe for GNU/Hurd x86_64.
 * Each dangerous operation runs in a forked child, so a fault is a result,
 * not the end of the probe. Build: gcc -O2 -o mprot mprot.c */
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(MAP_NORESERVE)
#define HAVE_MAP_NORESERVE 1
#else
#define MAP_NORESERVE 0x4000 /* Linux value, to see whether Hurd rejects it */
#define HAVE_MAP_NORESERVE 0
#endif

static void show(const char *tag, void *a) {
  FILE *f = fopen("/proc/self/maps", "r");
  char line[512];
  uintptr_t p = (uintptr_t)a;
  if (!f) { printf("    maps: cannot open\n"); return; }
  while (fgets(line, sizeof line, f)) {
    uintptr_t lo, hi;
    if (sscanf(line, "%lx-%lx", &lo, &hi) == 2 && p >= lo && p < hi) {
      char *nl = strchr(line, '\n');
      if (nl) *nl = 0;
      /* trim the inode/path tail */
      char *s = strstr(line, " 00:00");
      if (s) *s = 0;
      printf("    maps[%s]: %s\n", tag, line);
      fclose(f);
      return;
    }
  }
  printf("    maps[%s]: (no entry)\n", tag);
  fclose(f);
}

#define IN_CHILD(expr)                                                        \
  ({ int _r; pid_t _p = fork();                                               \
     if (_p == 0) { _exit((expr) ? 0 : 3); }                                   \
     int _st = 0; waitpid(_p, &_st, 0);                                        \
     _r = WIFEXITED(_st) ? (WEXITSTATUS(_st) == 0 ? 1 : 0) : -(WTERMSIG(_st)); \
     _r; })

static int try_write(void *a) { int r = IN_CHILD((*(volatile char *)a = 1, 1)); return r; }
static int try_read(void *a) { int r = IN_CHILD((*(volatile char *)a, 1)); return r; }

static const unsigned char code7[] = {0xB8, 0x07, 0x00, 0x00, 0x00, 0xC3}; /* mov eax,7; ret */
static int try_exec(void *a) {
  pid_t p = fork();
  if (p == 0) {
    int (*fn)(void) = (int (*)(void))a;
    _exit(fn() == 7 ? 0 : 3);
  }
  int st = 0;
  waitpid(p, &st, 0);
  return WIFEXITED(st) ? (WEXITSTATUS(st) == 0 ? 1 : 0) : -(WTERMSIG(st));
}

static void report(const char *what, int r) {
  if (r == 1) printf("    %-28s OK\n", what);
  else if (r == 0) printf("    %-28s FAILED (wrong result)\n", what);
  else printf("    %-28s CRASHED (signal %d)\n", what, -r);
}

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  void *a;
  int rc;

  puts("1. plain anonymous mmap(PROT_READ|PROT_WRITE)");
  a = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
  printf("  addr=%p\n", a); show("new", a);
  report("read", try_read(a)); report("write", try_write(a));
  munmap(a, 4096);

  puts("2. malloc'd memory (glibc malloc path)");
  a = malloc(1 << 20); memset(a, 1, 4096); report("write 4K", try_write(a)); free(a);

  puts("3. PROT_NONE -> mprotect(RW) -> write");
  a = mmap(NULL, 4096, PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
  rc = mprotect(a, 4096, PROT_READ|PROT_WRITE); printf("  mprotect rc=%d errno=%d\n", rc, errno); show("rw", a);
  report("read", try_read(a)); report("write", try_write(a));

  puts("4. -> mprotect(R): readable, not writable");
  rc = mprotect(a, 4096, PROT_READ); show("r", a);
  report("read", try_read(a)); report("write (expect crash)", try_write(a));

  puts("5. -> mprotect(RW) again, write code, -> mprotect(RX), execute  (JIT W^X flow)");
  rc = mprotect(a, 4096, PROT_READ|PROT_WRITE); memcpy(a, code7, sizeof code7);
  rc = mprotect(a, 4096, PROT_READ|PROT_EXEC); show("rx", a);
  report("exec on RX page", try_exec(a));
  puts("6. toggle RX->RW->write->RX->exec again");
  mprotect(a, 4096, PROT_READ|PROT_WRITE); memcpy(a, code7, sizeof code7);
  mprotect(a, 4096, PROT_READ|PROT_EXEC);
  report("exec after 2nd RW->RX", try_exec(a));
  munmap(a, 4096);

  puts("7. mmap(PROT_READ|PROT_WRITE|PROT_EXEC): V8's default RWX code pages");
  a = mmap(NULL, 4096, PROT_READ|PROT_WRITE|PROT_EXEC, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
  show("rwx", a); memcpy(a, code7, sizeof code7);
  report("write", try_write(a)); report("exec", try_exec(a));
  mprotect(a, 4096, PROT_READ|PROT_EXEC); report("exec after mprotect(RX)", try_exec(a));
  munmap(a, 4096);

  puts("8. file-backed private mapping: write (COW), then mprotect(RX)");
  system("printf '//bin/sh\\n' > /tmp/mprot.txt");
  FILE *f = fopen("/tmp/mprot.txt", "r+");
  a = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_PRIVATE, fileno(f), 0);
  show("file rw", a); report("read", try_read(a)); report("write (COW)", try_write(a));
  munmap(a, 4096);

  puts("9. MAP_FIXED inside an own 8GiB reservation (V8 cage carve-up)");
  a = mmap(NULL, (size_t)8 << 30, PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
  uintptr_t base = (uintptr_t)a, sub = (base + (2ull << 30)) & ~((2ull << 30) - 1);
  printf("  reservation=%p\n", a);
  void *b = mmap((void *)sub, 2ull << 30, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
  printf("  MAP_FIXED %p -> %p errno=%d honored=%d\n", (void *)sub, b, errno, b == (void *)sub);
  show("sub", (void *)sub);
  report("write sub", try_write((void *)sub)); report("write sub end", try_write((void *)(sub + (2ull << 30) - 4096)));
  report("read outside sub (expect crash)", try_read((void *)(sub - 4096)));

  puts("10. MAP_NORESERVE");
  printf("  MAP_NORESERVE defined by headers: %d\n", HAVE_MAP_NORESERVE);
  errno = 0;
  b = mmap(NULL, (size_t)1 << 30, PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE, -1, 0);
  printf("  1GiB PROT_NONE|MAP_NORESERVE -> %p errno=%d\n", b, errno);
  if (b != MAP_FAILED) munmap(b, (size_t)1 << 30);

  puts("11. big reservations (V8 sandbox is 1TiB, cage 4GiB)");
  size_t sizes[] = {(size_t)4 << 30, (size_t)32 << 30, (size_t)1 << 40};
  for (int i = 0; i < 3; i++) {
    b = mmap(NULL, sizes[i], PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    printf("  %4zu GiB PROT_NONE -> %s (errno %d)\n", sizes[i] >> 30, b == MAP_FAILED ? "FAIL" : "ok", b == MAP_FAILED ? errno : 0);
    if (b != MAP_FAILED) {
      uintptr_t far = (uintptr_t)b + sizes[i] - 4096;
      rc = mprotect((void *)far, 4096, PROT_READ|PROT_WRITE);
      printf("    mprotect(RW) last page rc=%d; write: ", rc); fflush(stdout);
      report("", try_write((void *)far));
      munmap(b, sizes[i]);
    }
  }

  puts("12. trimming an over-reservation to a 4GiB-aligned cage (munmap head/tail, then MAP_FIXED inside)");
  a = mmap(NULL, (size_t)8 << 30, PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
  base = (uintptr_t)a;
  uintptr_t aligned = (base + ((4ull << 30) - 1)) & ~((4ull << 30) - 1);
  size_t head = aligned - base;
  if (head) munmap(a, head);
  munmap((void *)(aligned + (4ull << 30)), (size_t)8 << 30 - head - (4ull << 30));
  show("cage start", (void *)aligned); show("cage end", (void *)(aligned + (4ull << 30) - 4096)); show("cage+1 (expect none)", (void *)(aligned + (4ull << 30)));
  b = mmap((void *)aligned, 1ull << 30, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
  printf("  MAP_FIXED cage[0..1GiB) -> %p honored=%d\n", b, b == (void *)aligned);
  report("write cage[0]", try_write(b));
  munmap((void *)aligned, 4ull << 30);
  unlink("/tmp/mprot.txt");
  puts("done");
  return 0;
}
