/* Runtime feature probe for Node/V8/libuv dependencies on GNU/Hurd.
 * Build: gcc -O2 -o sysprobe sysprobe.c -lpthread */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <sys/auxv.h>
#include <pwd.h>
#include <grp.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <pty.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <execinfo.h>

static const char *en(int e) {
  if (!e) return "OK";
  const char *n = strerrorname_np(e);
  static char buf[64];
  if (n) return n;
  snprintf(buf, sizeof buf, "%d", e);
  return buf;
}
#define T(label, expr) do { errno = 0; long _r = (long)(expr); printf("  %-34s %s%s\n", label, _r < 0 ? "FAIL " : "OK ", _r < 0 ? en(errno) : ""); } while (0)
#define TS(label, expr) do { errno = 0; long _r = (long)(expr); printf("  %-34s %s = %ld\n", label, _r < 0 ? "FAIL" : "OK", _r); } while (0)

static int so(int fd, int lvl, int opt, int val) { return setsockopt(fd, lvl, opt, &val, sizeof val); }

static struct { int fd; long got; } rd;
static void *reader(void *p) { char b[65536]; ssize_t n; (void)p; while ((n = recv(rd.fd, b, sizeof b, 0)) > 0) rd.got += n; return 0; }

static void tcp(void) {
  int l = socket(AF_INET, SOCK_STREAM, 0), c = socket(AF_INET, SOCK_STREAM, 0), one = 1;
  struct sockaddr_in sa = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t sl = sizeof sa;
  puts("[tcp socket options, listening socket]");
  T("SO_REUSEADDR", so(l, SOL_SOCKET, SO_REUSEADDR, 1));
  T("SO_REUSEPORT", so(l, SOL_SOCKET, SO_REUSEPORT, 1));
  T("bind 127.0.0.1:0", bind(l, (struct sockaddr *)&sa, sl));
  T("listen 511", listen(l, 511));
  getsockname(l, (struct sockaddr *)&sa, &sl);
  puts("[tcp socket options, client socket before connect]");
  T("TCP_NODELAY", so(c, IPPROTO_TCP, TCP_NODELAY, 1));
  T("SO_KEEPALIVE", so(c, SOL_SOCKET, SO_KEEPALIVE, 1));
  T("TCP_KEEPIDLE=60", so(c, IPPROTO_TCP, TCP_KEEPIDLE, 60));
  T("TCP_KEEPINTVL=10", so(c, IPPROTO_TCP, TCP_KEEPINTVL, 10));
  T("TCP_KEEPCNT=3", so(c, IPPROTO_TCP, TCP_KEEPCNT, 3));
  T("TCP_MAXSEG=1400", so(c, IPPROTO_TCP, TCP_MAXSEG, 1400));
  T("TCP_CORK=0", so(c, IPPROTO_TCP, TCP_CORK, 0));
  T("TCP_QUICKACK=1", so(c, IPPROTO_TCP, TCP_QUICKACK, 1));
  T("IP_TOS=0x10", so(c, IPPROTO_IP, IP_TOS, 0x10));
  T("SO_OOBINLINE", so(c, SOL_SOCKET, SO_OOBINLINE, 1));
  struct linger lg = {1, 5};
  errno = 0; int r = setsockopt(c, SOL_SOCKET, SO_LINGER, &lg, sizeof lg); printf("  %-34s %s%s\n", "SO_LINGER", r ? "FAIL " : "OK ", r ? en(errno) : "");
  T("connect loopback", connect(c, (struct sockaddr *)&sa, sl));
  puts("[tcp socket options, connected socket]");
  T("TCP_KEEPIDLE=30 (after connect)", so(c, IPPROTO_TCP, TCP_KEEPIDLE, 30));
  T("TCP_KEEPINTVL=5 (after connect)", so(c, IPPROTO_TCP, TCP_KEEPINTVL, 5));
  T("TCP_KEEPCNT=2 (after connect)", so(c, IPPROTO_TCP, TCP_KEEPCNT, 2));
  T("TCP_NOTSENT_LOWAT=16384", so(c, IPPROTO_TCP, TCP_NOTSENT_LOWAT, 16384));
  T("TCP_USER_TIMEOUT", so(c, IPPROTO_TCP, TCP_USER_TIMEOUT, 1000));
  int a = accept(l, NULL, 0);
  char buf[128]; socklen_t bl = sizeof buf;
  T("getsockopt TCP_INFO", getsockopt(c, IPPROTO_TCP, TCP_INFO, buf, &bl));
  T("getsockopt SO_ERROR", getsockopt(c, SOL_SOCKET, SO_ERROR, buf, &bl));
  T("getsockopt TCP_MAXSEG", getsockopt(c, IPPROTO_TCP, TCP_MAXSEG, buf, &bl));
  T("send 5", send(c, "hello", 5, 0));
  T("recv 5", recv(a, buf, 5, 0));
  /* 16 MiB loopback throughput with a reader thread */
  rd.fd = a;
  pthread_t th;
  pthread_create(&th, 0, reader, &rd);
  struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
  char *pay = malloc(65536); memset(pay, 'x', 65536); long sent = 0;
  for (int i = 0; i < 256; i++) { ssize_t n = send(c, pay, 65536, MSG_NOSIGNAL); if (n < 0) break; sent += n; }
  shutdown(c, SHUT_WR);
  pthread_join(th, 0);
  clock_gettime(CLOCK_MONOTONIC, &t1);
  printf("  loopback throughput: sent %ld got %ld bytes in %.3fs (%.0f MiB/s)\n", sent, rd.got,
         (t1.tv_sec - t0.tv_sec) + 1e-9 * (t1.tv_nsec - t0.tv_nsec), rd.got / 1048576.0 / ((t1.tv_sec - t0.tv_sec) + 1e-9 * (t1.tv_nsec - t0.tv_nsec)));
  close(c); close(a);
}

static void sockmisc(void) {
  puts("[socket types]");
  int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  printf("  %-34s %s\n", "socket(SOCK_CLOEXEC|NONBLOCK)", s < 0 ? en(errno) : "OK");
  if (s >= 0) close(s);
  int p[2];
  T("pipe2(O_CLOEXEC)", pipe2(p, O_CLOEXEC));
  T("dup3(O_CLOEXEC)", dup3(p[0], 100, O_CLOEXEC));
  T("socketpair(AF_UNIX)", socketpair(AF_UNIX, SOCK_STREAM, 0, p));
  struct sockaddr_un u = {.sun_family = AF_UNIX};
  strcpy(u.sun_path, "/tmp/sp.sock");
  int us = socket(AF_UNIX, SOCK_STREAM, 0);
  T("unix bind", bind(us, (struct sockaddr *)&u, sizeof u));
  T("unix listen", listen(us, 1));
  int uc = socket(AF_UNIX, SOCK_STREAM, 0);
  T("unix connect", connect(uc, (struct sockaddr *)&u, sizeof u));
  T("unix accept4(CLOEXEC|NONBLOCK)", accept4(us, NULL, 0, SOCK_CLOEXEC | SOCK_NONBLOCK));
  T("unix sendmsg SCM_RIGHTS (fd passing)", send(uc, "f", 1, 0));
  unlink("/tmp/sp.sock");
  int d = socket(AF_INET, SOCK_DGRAM, 0);
  struct sockaddr_in da = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  T("udp bind", bind(d, (struct sockaddr *)&da, sizeof da));
  socklen_t dl = sizeof da; getsockname(d, (struct sockaddr *)&da, &dl);
  T("udp sendto loopback", sendto(d, "x", 1, 0, (struct sockaddr *)&da, dl));
  T("udp recvfrom", recvfrom(d, (char *)&p, 1, 0, (struct sockaddr *)&da, &dl));
  struct sockaddr_in6 s6 = {.sin6_family = AF_INET6, .sin6_addr = IN6ADDR_LOOPBACK_INIT};
  int s6fd = socket(AF_INET6, SOCK_STREAM, 0);
  printf("  %-34s %s\n", "socket(AF_INET6)", s6fd < 0 ? en(errno) : "OK");
  if (s6fd >= 0) { T("bind [::1]", bind(s6fd, (struct sockaddr *)&s6, sizeof s6)); int one = 1; T("IPV6_V6ONLY", so(s6fd, IPPROTO_IPV6, IPV6_V6ONLY, one)); close(s6fd); }
  struct addrinfo *ai = NULL, hints = {.ai_socktype = SOCK_STREAM, .ai_family = AF_UNSPEC};
  T("getaddrinfo(localhost)", getaddrinfo("localhost", "80", &hints, &ai));
  if (ai) { printf("  localhost -> %s\n", inet_ntop(ai->ai_family, &((struct sockaddr_in *)ai->ai_addr)->sin_addr, (char *)p, 64)); freeaddrinfo(ai); }
  hints.ai_flags = AI_ADDRCONFIG; ai = NULL;
  T("getaddrinfo(AI_ADDRCONFIG)", getaddrinfo("nodejs.org", "443", &hints, &ai));
  if (ai) { char nb[64]; void *src = ai->ai_family == AF_INET6 ? (void *)&((struct sockaddr_in6 *)ai->ai_addr)->sin6_addr : (void *)&((struct sockaddr_in *)ai->ai_addr)->sin_addr; printf("  nodejs.org -> %s (family %d)\n", inet_ntop(ai->ai_family, src, nb, 64), ai->ai_family); freeaddrinfo(ai); }
  char ifn[IF_NAMESIZE] = {0};
  T("if_indextoname(1)", if_indextoname(1, ifn) ? 0 : -1);
  printf("  if_indextoname(1) = %s\n", ifn);
  TS("if_nametoindex(lo)", if_nametoindex("lo"));
  struct ifaddrs *ifa = NULL;
  T("getifaddrs", getifaddrs(&ifa));
  for (struct ifaddrs *i = ifa; i; i = i->ifa_next) if (i->ifa_addr) printf("  ifaddrs: %s family=%d\n", i->ifa_name, i->ifa_addr->sa_family);
  if (ifa) freeifaddrs(ifa);
}

static void *worker(void *a) { (void)a; return a; }

static void thr(void) {
  puts("[threads]");
  struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
  pthread_t t[256]; int made = 0;
  for (; made < 256; made++) if (pthread_create(&t[made], 0, worker, 0) != 0) break;
  for (int i = 0; i < made; i++) pthread_join(t[i], 0);
  clock_gettime(CLOCK_MONOTONIC, &t1);
  printf("  created+joined %d threads in %.3fs\n", made, (t1.tv_sec - t0.tv_sec) + 1e-9 * (t1.tv_nsec - t0.tv_nsec));
  T("pthread_setname_np", pthread_setname_np(pthread_self(), "v8-worker"));
  char nm[64] = {0};
  T("pthread_getname_np", pthread_getname_np(pthread_self(), nm, sizeof nm));
  printf("  thread name = %s\n", nm);
  pthread_attr_t at; size_t ss = 0; void *ga = 0;
  pthread_getattr_np(pthread_self(), &at);
  T("pthread_attr_getstack", pthread_attr_getstack(&at, &ga, &ss));
  printf("  main thread stack size = %zu KiB\n", ss >> 10);
  pthread_condattr_t ca; pthread_cond_t cv; pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
  pthread_condattr_init(&ca);
  T("condattr_setclock(MONOTONIC)", pthread_condattr_setclock(&ca, CLOCK_MONOTONIC));
  pthread_cond_init(&cv, &ca);
  clock_gettime(CLOCK_MONOTONIC, &t0);
  struct timespec dl = {t0.tv_sec + (t0.tv_nsec + 200000000) / 1000000000, (t0.tv_nsec + 200000000) % 1000000000};
  pthread_mutex_lock(&m);
  T("cond_timedwait 200ms (times out: rc=ETIMEDOUT)", pthread_cond_timedwait(&cv, &m, &dl) == ETIMEDOUT ? 0 : -1);
  clock_gettime(CLOCK_MONOTONIC, &t1);
  printf("  cond_timedwait elapsed %.3fs\n", (t1.tv_sec - t0.tv_sec) + 1e-9 * (t1.tv_nsec - t0.tv_nsec));
  pthread_mutex_unlock(&m);
  cpu_set_t cs; CPU_ZERO(&cs);
  T("sched_getaffinity", sched_getaffinity(0, sizeof cs, &cs));
  T("sched_yield", sched_yield());
  struct rusage ru; getrusage(RUSAGE_SELF, &ru);
  printf("  getrusage maxrss=%ld KiB nthreads~%d\n", ru.ru_maxrss, made);
}

static void fsx(void) {
  puts("[file system, /tmp]");
  char d[] = "/tmp/spXXXXXX"; char *dir = mkdtemp(d);
  printf("  mkdtemp %s\n", dir);
  char path[256], path2[256]; snprintf(path, sizeof path, "%s/f", dir); snprintf(path2, sizeof path2, "%s/g", dir);
  int fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
  printf("  %-34s %s\n", "open(O_CLOEXEC|O_EXCL)", fd < 0 ? en(errno) : "OK");
  printf("  %-34s cloexec=%d\n", "F_GETFD", fcntl(fd, F_GETFD) & FD_CLOEXEC);
  int nfd = fcntl(fd, F_DUPFD_CLOEXEC, 0);
  printf("  %-34s %s cloexec=%d\n", "F_DUPFD_CLOEXEC", nfd < 0 ? en(errno) : "OK", nfd >= 0 ? fcntl(nfd, F_GETFD) & FD_CLOEXEC : -1);
  if (nfd >= 0) close(nfd);
  T("write 8", write(fd, "abcdefgh", 8) == 8 ? 0 : -1);
  T("fsync", fsync(fd));
  T("fdatasync", fdatasync(fd));
  T("posix_fadvise(DONTNEED)", posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED));
  T("ftruncate 2MiB", ftruncate(fd, 2 << 20));
  T("posix_fallocate 64KiB", posix_fallocate(fd, 0, 65536));
  struct stat st;
  T("fstat", fstat(fd, &st));
  struct statx sx;
  T("statx(AT_EMPTY_PATH)", statx(fd, "", AT_EMPTY_PATH, STATX_BASIC_STATS, &sx));
  T("fchmod 600", fchmod(fd, 0600));
  T("fchown 0:0", fchown(fd, 0, 0));
  T("futimens UTIME_NOW/OMIT", futimens(fd, (struct timespec[]){{.tv_nsec = UTIME_OMIT}, {.tv_nsec = UTIME_NOW}}));
  T("lutimes", utimes(path, (struct timeval[]){{1, 0}, {2, 0}}));
  struct timespec ts[2] = {{5, 0}, {6, 0}};
  T("utimensat(AT_SYMLINK_NOFOLLOW)", utimensat(AT_FDCWD, path, ts, AT_SYMLINK_NOFOLLOW));
  struct statvfs sv;
  T("fstatvfs", fstatvfs(fd, &sv));
  void *lp = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  T("mlock", mlock(lp, 4096));
  T("munlock", munlock(lp, 4096));
  munmap(lp, 4096);
  void *m = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  printf("  %-34s %s\n", "mmap file MAP_SHARED RW", m == MAP_FAILED ? en(errno) : "OK");
  if (m != MAP_FAILED) { T("madvise(DONTNEED)", madvise(m, 65536, MADV_DONTNEED)); T("msync(MS_SYNC)", msync(m, 65536, MS_SYNC)); T("mincore", mincore(m, 65536, (unsigned char *)path2)); munmap(m, 65536); }
  T("posix_madvise(DONTNEED)", posix_madvise((void *)0, 0, POSIX_MADV_DONTNEED));
  int fd2 = open(path2, O_RDWR | O_CREAT | O_TRUNC, 0644);
  off_t off = 0;
  T("copy_file_range 4096", copy_file_range(fd, &off, fd2, &(off_t){0}, 4096, 0));
  T("sendfile 4096", sendfile(fd2, fd, &(off_t){0}, 4096));
  T("flock(LOCK_EX|LOCK_NB)", flock(fd, LOCK_EX | LOCK_NB));
  /* POSIX record locks across processes (sqlite) */
  struct flock fl = {.l_type = F_WRLCK, .l_whence = SEEK_SET, .l_len = 16};
  T("F_SETLK write lock", fcntl(fd, F_SETLK, &fl));
  pid_t child = fork();
  if (child == 0) { int cfd = open(path, O_RDWR); struct flock c = {.l_type = F_WRLCK, .l_whence = SEEK_SET, .l_len = 16}; _exit(fcntl(cfd, F_SETLK, &c) < 0 ? (errno == EAGAIN || errno == EACCES ? 0 : 2) : 1); }
  int cst = 0; waitpid(child, &cst, 0);
  printf("  %-34s %s\n", "child lock conflict (expect EAGAIN)", WIFEXITED(cst) && WEXITSTATUS(cst) == 0 ? "OK (EAGAIN)" : WIFEXITED(cst) ? "NO CONFLICT/OTHER" : "crashed");
  T("link", linkat(AT_FDCWD, path, AT_FDCWD, "/tmp/sp.link", 0) ? -1 : 0);
  T("symlinkat", symlinkat("f", AT_FDCWD, "/tmp/sp.sym"));
  char lb[256];
  T("readlinkat", readlinkat(AT_FDCWD, "/tmp/sp.sym", lb, sizeof lb));
  T("faccessat(AT_EACCESS)", faccessat(AT_FDCWD, path, R_OK | W_OK, AT_EACCESS));
  T("renameat2 RENAME_NOREPLACE (expect EEXIST)", renameat2(AT_FDCWD, "/tmp/sp.link", AT_FDCWD, "/tmp/sp.sym", RENAME_NOREPLACE) == -1 && (errno == EEXIST || errno == ENOSYS) ? (printf("  %-34s %s\n", "  renameat2 errno", en(errno)), 0) : -1);
  T("unlinkat", unlinkat(AT_FDCWD, "/tmp/sp.sym", 0) | unlinkat(AT_FDCWD, "/tmp/sp.link", 0));
  int tfd = open(dir, O_RDWR | O_TMPFILE, 0600);
  printf("  %-34s %s\n", "open(O_TMPFILE)", tfd < 0 ? en(errno) : "OK");
  if (tfd >= 0) close(tfd);
  int dfd = open(dir, O_RDONLY | O_DIRECTORY);
  T("fsync(directory)", fsync(dfd));
  DIR *dp = fdopendir(dfd); int n = 0; while (readdir(dp)) n++; closedir(dp);
  printf("  readdir entries = %d\n", n);
  T("mkdir", mkdirat(AT_FDCWD, "/tmp/sp.dir", 0755));
  T("fchmodat", fchmodat(AT_FDCWD, "/tmp/sp.dir", 0700, 0));
  T("fchownat", fchownat(AT_FDCWD, "/tmp/sp.dir", 0, 0, AT_SYMLINK_NOFOLLOW));
  T("rmdir", unlinkat(AT_FDCWD, "/tmp/sp.dir", AT_REMOVEDIR));
  char rp[4096];
  T("realpath", realpath("/proc/self/exe", rp) ? 0 : -1);
  printf("  realpath(/proc/self/exe) = %s\n", rp);
  T("readlink /proc/self/exe", readlink("/proc/self/exe", rp, sizeof rp));
  printf("  readlink -> %.*s\n", (int)strnlen(rp, 4096), rp);
  close(fd); close(fd2); unlink(path); unlink(path2); rmdir(dir);
  T("access(/proc/self/fd)", faccessat(AT_FDCWD, "/proc/self/fd", R_OK, 0));
  T("access(/proc/net/tcp)", faccessat(AT_FDCWD, "/proc/net/tcp", R_OK, 0));
  T("access(/proc/self/task)", faccessat(AT_FDCWD, "/proc/self/task", R_OK, 0));
}

static void procx(void) {
  puts("[process]");
  struct utsname un; uname(&un); printf("  uname: %s %s %s\n", un.sysname, un.release, un.machine);
  TS("sysconf(_SC_NPROCESSORS_ONLN)", sysconf(_SC_NPROCESSORS_ONLN));
  TS("sysconf(_SC_PHYS_PAGES)", sysconf(_SC_PHYS_PAGES));
  TS("sysconf(_SC_AVPHYS_PAGES)", sysconf(_SC_AVPHYS_PAGES));
  TS("sysconf(_SC_PAGESIZE)", sysconf(_SC_PAGESIZE));
  TS("sysconf(_SC_OPEN_MAX)", sysconf(_SC_OPEN_MAX));
  TS("sysconf(_SC_THREAD_STACK_MIN)", sysconf(_SC_THREAD_STACK_MIN));
  TS("sysconf(_SC_GETPW_R_SIZE_MAX)", sysconf(_SC_GETPW_R_SIZE_MAX));
  TS("sysconf(_SC_CLK_TCK)", sysconf(_SC_CLK_TCK));
  double la[3] = {0}; T("getloadavg", getloadavg(la, 3));
  printf("  loadavg %.2f %.2f %.2f\n", la[0], la[1], la[2]);
  const int clocks[] = {CLOCK_REALTIME, CLOCK_MONOTONIC, CLOCK_MONOTONIC_RAW, CLOCK_PROCESS_CPUTIME_ID, CLOCK_THREAD_CPUTIME_ID};
  const char *cn[] = {"REALTIME", "MONOTONIC", "MONOTONIC_RAW", "PROCESS_CPUTIME", "THREAD_CPUTIME"};
  for (int i = 0; i < 5; i++) { struct timespec ts; T(cn[i], clock_gettime(clocks[i], &ts)); }
  struct timespec q = {0, 2000000}, rem;
  struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); nanosleep(&q, &rem); clock_gettime(CLOCK_MONOTONIC, &b);
  printf("  nanosleep(2ms) took %.3fms\n", ((b.tv_sec - a.tv_sec) + 1e-9 * (b.tv_nsec - a.tv_nsec)) * 1e3);
  q.tv_nsec = 1000000;
  a = (struct timespec){0}; b = (struct timespec){0};
  clock_gettime(CLOCK_MONOTONIC, &a); poll(&(struct pollfd){.fd = -1}, 0, 5); clock_gettime(CLOCK_MONOTONIC, &b);
  printf("  poll(timeout 5ms) took %.3fms\n", ((b.tv_sec - a.tv_sec) + 1e-9 * (b.tv_nsec - a.tv_nsec)) * 1e3);
  unsigned char rb[16];
  T("getrandom 16", getrandom(rb, sizeof rb, 0) == 16 ? 0 : -1);
  T("getentropy 16", getentropy(rb, 16));
  TS("getauxval(AT_PAGESZ)", getauxval(AT_PAGESZ));
  TS("getauxval(AT_HWCAP)", getauxval(AT_HWCAP));
  pid_t pid = fork();
  if (pid == 0) execl("/bin/sh", "sh", "-c", "exit 7", (char *)0), _exit(127);
  int cst = 0; waitpid(pid, &cst, 0);
  printf("  fork+exec+waitpid: exit %d\n", WIFEXITED(cst) ? WEXITSTATUS(cst) : -1);
  pid = fork();
  if (pid == 0) _exit(setsid() < 0 ? 1 : 0);
  waitpid(pid, &cst, 0); printf("  %-34s %s\n", "setsid in child", WIFEXITED(cst) && WEXITSTATUS(cst) == 0 ? "OK" : "FAIL");
  struct sigaction sa = {.sa_handler = SIG_IGN};
  T("sigaction(SIGPIPE, SIG_IGN)", sigaction(SIGPIPE, &sa, NULL));
  stack_t ss = {.ss_sp = malloc(65536), .ss_size = 65536, .ss_flags = 0};
  T("sigaltstack", sigaltstack(&ss, NULL));
  void *bt[32];
  int n = backtrace(bt, 32);
  printf("  backtrace frames = %d (expect >=1)\n", n < 0 ? -1 : n);
  char **sy = backtrace_symbols(bt, n > 0 ? n : 1);
  if (sy && n > 0) printf("  backtrace_symbols[0] = %s\n", sy[0]);
  T("dlopen(libz.so.1)", dlopen("libz.so.1", RTLD_NOW) ? 0 : (printf("  dlopen error: %s\n", dlerror()), -1));
  struct rlimit rl;
  T("getrlimit(RLIMIT_NOFILE)", getrlimit(RLIMIT_NOFILE, &rl));
  printf("  RLIMIT_NOFILE = %lld / %lld\n", (long long)rl.rlim_cur, (long long)rl.rlim_max);
  rl.rlim_cur = 2048;
  T("setrlimit(RLIMIT_NOFILE 2048)", setrlimit(RLIMIT_NOFILE, &rl));
  T("nice(-1) (root, may be OK)", nice(-1));
  char login[64] = {0};
  T("getlogin_r", getlogin_r(login, sizeof login));
  struct passwd pw, *pwr = NULL; char buf[4096];
  T("getpwuid_r(root)", getpwuid_r(0, &pw, buf, sizeof buf, &pwr));
  gid_t groups[64];
  T("getgrouplist(root)", getgrouplist("root", 0, groups, &(int){64}));
  char hn[256] = {0};
  T("gethostname", gethostname(hn, sizeof hn));
  T("getcwd", getcwd(hn, sizeof hn) ? 0 : -1);
  int amaster;
  pid = forkpty(&amaster, NULL, NULL, NULL);
  if (pid == 0) { execl("/bin/sh", "sh", "-c", "tty", (char *)0); _exit(127); }
  int n2 = read(amaster, buf, 256); waitpid(pid, &cst, 0);
  printf("  forkpty tty output: %.*s", n2 > 0 ? n2 : 0, n2 > 0 ? buf : "\n");
  struct stat stm; T("fstat(stdout)", fstat(1, &stm));
  T("isatty(1)", isatty(1) ? 0 : -1);
}

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  tcp();
  sockmisc();
  thr();
  fsx();
  procx();
  puts("done");
  return 0;
}
