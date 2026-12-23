/* Loopback TCP data-flow wakeups under load, in three I/O models.
 *   A: reader thread in blocking recv(), writer blocking send()      (naive threaded model)
 *   B: single thread, both sockets non-blocking + poll()            (libuv / Node model)
 *   C: reader thread in poll()+recv(), writer non-blocking + poll() (mixed)
 * Build: gcc -O2 -o tput tput.c -lpthread */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static volatile long sent, got, rsleeps, wsleeps;
static volatile int done;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + 1e-9 * t.tv_nsec; }

static void onalarm(int s) {
  (void)s;
  printf("  STUCK after 10s: sent=%ld got=%ld reader_polls=%ld writer_polls=%ld\n", sent, got, rsleeps, wsleeps);
  _exit(3);
}

static void *reader_blocking(void *a) {
  int fd = (int)(long)a; char b[65536]; ssize_t n;
  while ((n = recv(fd, b, sizeof b, 0)) > 0) got += n;
  printf("  reader exit recv=%zd%s\n", n, n < 0 ? strerror(errno) : "");
  return 0;
}

static void *reader_poll(void *a) {
  int fd = (int)(long)a; char b[65536]; ssize_t n;
  for (;;) {
    struct pollfd p = {.fd = fd, .events = POLLIN};
    int pr = poll(&p, 1, -1); rsleeps++;
    if (pr <= 0) break;
    if (p.revents & (POLLHUP | POLLERR)) { n = recv(fd, b, sizeof b, 0); if (n <= 0) break; }
    while ((n = recv(fd, b, sizeof b, MSG_DONTWAIT)) > 0) got += n;
    if (n == 0) break;
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) break;
  }
  printf("  reader exit (poll model) got=%ld polls=%ld\n", got, rsleeps);
  return 0;
}

int main(int argc, char **argv) {
  setvbuf(stdout, NULL, _IONBF, 0);
  char mode = argc > 1 ? argv[1][0] : 'A';
  long target = argc > 2 ? atol(argv[2]) : 16L << 20;
  signal(SIGALRM, onalarm); alarm(10);
  int l = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in sa = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t sl = sizeof sa;
  bind(l, (struct sockaddr *)&sa, sl); listen(l, 1); getsockname(l, (struct sockaddr *)&sa, &sl);
  int c = socket(AF_INET, SOCK_STREAM, 0);
  connect(c, (struct sockaddr *)&sa, sl);
  int s = accept(l, NULL, 0);
  int bufsz = 1 << 20; setsockopt(c, SOL_SOCKET, SO_SNDBUF, &bufsz, sizeof bufsz); setsockopt(s, SOL_SOCKET, SO_RCVBUF, &bufsz, sizeof bufsz);
  int one = 1; setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  char *pay = malloc(65536); memset(pay, 'x', 65536);
  pthread_t th;
  double t0 = now();
  if (mode == 'A' || mode == 'C') {
    if (mode == 'C') fcntl(c, F_SETFL, O_NONBLOCK);
    pthread_create(&th, 0, mode == 'A' ? reader_blocking : reader_poll, (void *)(long)s);
    long off = 0;
    while (off < target) {
      ssize_t n = send(c, pay + (off % 65536), 65536 < target - off ? 65536 : target - off, mode == 'C' ? MSG_DONTWAIT : 0);
      if (n > 0) { off += n; sent = off; continue; }
      if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        struct pollfd p = {.fd = c, .events = POLLOUT}; poll(&p, 1, -1); wsleeps++; continue;
      }
      printf("  writer stop: %s\n", strerror(errno)); break;
    }
    shutdown(c, SHUT_WR);
    pthread_join(th, 0);
  } else {
    fcntl(c, F_SETFL, O_NONBLOCK); fcntl(s, F_SETFL, O_NONBLOCK);
    signal(SIGPIPE, SIG_IGN); /* as Node does */
    char b[65536];
    int writing = 1, shut = 0;
    while (!done) {
      struct pollfd pf[2] = {{.fd = c, .events = writing ? POLLOUT : 0}, {.fd = s, .events = POLLIN}};
      int pr = poll(pf, 2, 200); wsleeps++;
      if (pf[1].revents & (POLLIN | POLLHUP | POLLERR)) {
        ssize_t n;
        while ((n = recv(s, b, sizeof b, 0)) > 0) got += n;
        if (n == 0) done = 1;
        else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) { printf("  reader errno %s\n", strerror(errno)); done = 1; }
      }
      if (writing && (pf[0].revents & POLLOUT)) {
        ssize_t n = send(c, pay, sent + 65536 <= target ? 65536 : target - sent, 0);
        if (n > 0) sent += n;
        else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) { printf("  writer errno %s\n", strerror(errno)); writing = 0; done = 1; }
        if (sent >= target) { writing = 0; if (!shut) { shutdown(c, SHUT_WR); shut = 1; } }
      }
    }
  }
  double dt = now() - t0;
  printf("mode %c %ld bytes: sent=%ld got=%ld in %.3fs (%.1f MiB/s) reader_polls=%ld writer_polls=%ld %s\n", mode, target, sent, got, dt, got / 1048576.0 / dt, rsleeps, wsleeps, got == target ? "COMPLETE" : "INCOMPLETE");
  return got == target ? 0 : 2;
}
