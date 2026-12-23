/* Does a TCP half-close (shutdown(SHUT_WR)) deliver EOF to the peer on Hurd/pfinet?
 * Build: gcc -O2 -o halfclose halfclose.c -lpthread */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static int ls, as, cs;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + 1e-9 * t.tv_nsec; }

/* Server side: accept, then report what poll()/recv() see over time. */
static void *server(void *arg) {
  int expect_server_halfclose = *(int *)arg;
  struct sockaddr_in sa = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t sl = sizeof sa;
  bind(ls, (struct sockaddr *)&sa, sl); listen(ls, 1);
  as = accept(ls, NULL, 0);
  char b[256];
  /* Drain the greeting. */
  ssize_t n = recv(as, b, sizeof b, 0);
  printf("  server recv greeting -> %zd\n", n);
  if (expect_server_halfclose) { /* server half-closes its write side; client must see EOF */
    shutdown(as, SHUT_WR);
    return 0;
  }
  /* Wait for EOF / more data / hangup from the client. */
  for (int i = 0; i < 3; i++) {
    struct pollfd p = {.fd = as, .events = POLLIN};
    int pr = poll(&p, 1, 1500);
    printf("  server poll#%d -> %d%s%s (t=%.2fs)\n", i, pr, pr > 0 && (p.revents & POLLIN) ? " POLLIN" : "", pr > 0 && (p.revents & (POLLHUP | POLLERR)) ? " POLLHUP|ERR" : "", now());
    if (pr <= 0) break;
    n = recv(as, b, sizeof b, 0);
    printf("  server recv -> %zd%s\n", n, n < 0 ? strerror(errno) : "");
    if (n <= 0) break;
  }
  return 0;
}

int main(int argc, char **argv) {
  setvbuf(stdout, NULL, _IONBF, 0);
  int mode = argc > 1 && !strcmp(argv[1], "close") ? 1 : argc > 1 && !strcmp(argv[1], "server") ? 2 : 0;
  ls = socket(AF_INET, SOCK_STREAM, 0);
  pthread_t th;
  pthread_create(&th, 0, server, &(int){mode == 2});
  usleep(50000);
  struct sockaddr_in sa = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t sl = sizeof sa; getsockname(ls, (struct sockaddr *)&sa, &sl);
  cs = socket(AF_INET, SOCK_STREAM, 0);
  connect(cs, (struct sockaddr *)&sa, sl);
  send(cs, "hi", 2, 0);
  char b[256];
  if (mode == 2) { /* server half-closed: does the client see EOF while still allowed to send? */
    struct pollfd p = {.fd = cs, .events = POLLIN};
    int pr = poll(&p, 1, 1500);
    ssize_t n = recv(cs, b, sizeof b, 0);
    printf("server shutdown(SHUT_WR): client poll -> %d, recv -> %zd%s  => %s\n", pr, n, n < 0 ? strerror(errno) : "", n == 0 ? "EOF delivered" : "EOF NOT delivered");
    ssize_t w = send(cs, "x", 1, 0);
    printf("  client send after peer half-close -> %zd%s\n", w, w < 0 ? strerror(errno) : "");
  } else {
    if (mode == 1) close(cs); else shutdown(cs, SHUT_WR);
    pthread_join(th, 0);
    printf("%s: %s\n", mode ? "client close()" : "client shutdown(SHUT_WR)", "see events above");
  }
  return 0;
}
