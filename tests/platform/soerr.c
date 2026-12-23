/* Does a failed setsockopt leak into getsockopt(SO_ERROR), which libuv reports as the connect status?
 * Build: gcc -O2 -o soerr soerr.c -lpthread */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int ls, as, cs;
static const char *en(int e) { const char *n = strerrorname_np(e); static char b[32]; if (n) return n; snprintf(b, sizeof b, "%d", e); return b; }
static int soerr(int fd) { int v = -1; socklen_t l = sizeof v; getsockopt(fd, SOL_SOCKET, SO_ERROR, &v, &l); return v; }
static void step(const char *what, int fd) { int v = soerr(fd); printf("  %-46s SO_ERROR = %s\n", what, v == 0 ? "0" : en(v)); }

static int so(int fd, int lvl, int opt, int val) { return setsockopt(fd, lvl, opt, &val, sizeof val); }

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  struct sockaddr_in sa = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t sl = sizeof sa;
  ls = socket(AF_INET, SOCK_STREAM, 0);
  bind(ls, (struct sockaddr *)&sa, sl); listen(ls, 16); getsockname(ls, (struct sockaddr *)&sa, &sl);

  puts("[1] plain blocking connect, then SO_ERROR");
  cs = socket(AF_INET, SOCK_STREAM, 0);
  printf("  connect rc=%d\n", connect(cs, (struct sockaddr *)&sa, sl));
  step("after connect", cs);

  puts("[2] failed setsockopt after connect");
  printf("  setsockopt(TCP_KEEPIDLE) rc=%d errno=%s\n", so(cs, IPPROTO_TCP, TCP_KEEPIDLE, 60), en(errno));
  step("after failed TCP_KEEPIDLE", cs);
  step("SO_ERROR again (cleared?)", cs);
  printf("  setsockopt(TCP_KEEPINTVL) rc=%d errno=%s\n", so(cs, IPPROTO_TCP, TCP_KEEPINTVL, 10), en(errno));
  step("after failed TCP_KEEPINTVL", cs);
  printf("  setsockopt(SO_KEEPALIVE) rc=%d errno=%s\n", so(cs, SOL_SOCKET, SO_KEEPALIVE, 1), en(errno));
  step("after successful SO_KEEPALIVE", cs);
  printf("  setsockopt(SO_REUSEPORT) rc=%d errno=%s\n", so(cs, SOL_SOCKET, SO_REUSEPORT, 1), en(errno));
  step("after failed SO_REUSEPORT", cs);
  as = accept(ls, NULL, 0);

  puts("[3] libuv's flow: nonblocking connect + failed keepalive setsockopt before completion");
  cs = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  int rc = connect(cs, (struct sockaddr *)&sa, sl);
  printf("  connect rc=%d errno=%s\n", rc, rc ? en(errno) : "-");
  so(cs, SOL_SOCKET, SO_KEEPALIVE, 1);
  errno = 0; so(cs, IPPROTO_TCP, TCP_KEEPIDLE, 60);
  printf("  (undici: setKeepAlive(true, 60000) -> TCP_KEEPIDLE errno=%s)\n", en(errno));
  struct pollfd p = {.fd = cs, .events = POLLOUT};
  int pr = poll(&p, 1, 2000);
  printf("  poll(POLLOUT) -> %d%s\n", pr, pr > 0 && (p.revents & (POLLERR | POLLHUP)) ? " (POLLERR|HUP)" : "");
  step("SO_ERROR at writability (= libuv connect status)", cs);
  as = accept(ls, NULL, 0);
  printf("  send -> %zd\n", send(cs, "x", 1, 0));

  puts("[4] same, but failed setsockopt BEFORE connect()");
  cs = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  errno = 0; so(cs, IPPROTO_TCP, TCP_KEEPIDLE, 60);
  printf("  TCP_KEEPIDLE before connect: errno=%s\n", en(errno));
  step("SO_ERROR before connect", cs);
  rc = connect(cs, (struct sockaddr *)&sa, sl);
  printf("  connect rc=%d errno=%s\n", rc, rc ? en(errno) : "-");
  pr = poll(&p, 1, 2000);
  printf("  poll(POLLOUT) -> %d\n", pr);
  step("SO_ERROR at writability", cs);
  as = accept(ls, NULL, 0);

  puts("[5] control: nonblocking connect with no failing setsockopt");
  cs = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  rc = connect(cs, (struct sockaddr *)&sa, sl);
  printf("  connect rc=%d errno=%s\n", rc, rc ? en(errno) : "-");
  pr = poll(&p, 1, 2000);
  printf("  poll(POLLOUT) -> %d\n", pr);
  step("SO_ERROR at writability", cs);
  as = accept(ls, NULL, 0);
  return 0;
}
