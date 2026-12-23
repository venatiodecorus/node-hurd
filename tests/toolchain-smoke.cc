// Toolchain smoke test for the Node.js port: one small program exercising what Node, V8
// and libuv ask of the cross toolchain and of Hurd's libc. Exits non-zero on any failure.
//   make toolchain-smoke   (cross-compiles with the hurdkit toolchain, runs in the VM)

#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <dirent.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <spawn.h>
#include <unistd.h>
// Hurd/Mach headers are C-only (no extern "C" guards).
extern "C" {
#include <hurd.h>
#include <hurd/process.h>
#include <mach/host_info.h>
#include <mach_init.h>
#include <mach/task_info.h>
}
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <mutex>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <version>

extern char **environ;

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #cond        \
                << " (errno " << errno << ": " << std::generic_category().message(errno) << ")\n"; \
      return 1;                                                                \
    }                                                                          \
  } while (0)

static thread_local int tls_counter = 0;

static int memory() {
  // V8's sandbox reservation: 1 TiB PROT_NONE, then commit one page with mprotect.
  constexpr size_t kTiB = size_t{1} << 40;
  void *p = mmap(nullptr, kTiB, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  CHECK(p != MAP_FAILED);
  char *far = static_cast<char *>(p) + (size_t{512} << 30);
  CHECK(mprotect(far, 4096, PROT_READ | PROT_WRITE) == 0);
  far[4095] = 42;
  CHECK(munmap(p, kTiB) == 0);
  // The JIT flow: write code into an RW page, turn it RX, execute it.
  unsigned char *code = static_cast<unsigned char *>(mmap(nullptr, 4096, PROT_READ | PROT_WRITE,
                                                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  CHECK(code != MAP_FAILED);
  const unsigned char mov_eax_7_ret[] = {0xb8, 0x07, 0x00, 0x00, 0x00, 0xc3};
  std::ranges::copy(mov_eax_7_ret, code);
  CHECK(mprotect(code, 4096, PROT_READ | PROT_EXEC) == 0);
  int (*fn)() = reinterpret_cast<int (*)()>(code);
  CHECK(fn() == 7);
  CHECK(munmap(code, 4096) == 0);
  return 0;
}

static int network() {
  struct addrinfo hints{}, *res = nullptr;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_family = AF_INET;
  CHECK(getaddrinfo("localhost", nullptr, &hints, &res) == 0 && res != nullptr);
  freeaddrinfo(res);
  int l = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  CHECK(l >= 0);
  sockaddr_in sa{};
  sa.sin_family = AF_INET;
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t sl = sizeof sa;
  CHECK(bind(l, reinterpret_cast<sockaddr *>(&sa), sl) == 0);
  CHECK(listen(l, 8) == 0);
  CHECK(getsockname(l, reinterpret_cast<sockaddr *>(&sa), &sl) == 0);
  int c = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  CHECK(c >= 0);
  int rc = connect(c, reinterpret_cast<sockaddr *>(&sa), sl);
  CHECK(rc == 0 || errno == EINPROGRESS);
  struct pollfd pfd{c, POLLOUT, 0};
  CHECK(poll(&pfd, 1, 5000) == 1);
  int err = 1;
  socklen_t el = sizeof err;
  CHECK(getsockopt(c, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0);
  int a = accept4(l, nullptr, nullptr, SOCK_CLOEXEC);
  CHECK(a >= 0);
  CHECK(send(c, "ping", 4, MSG_NOSIGNAL) == 4);
  char buf[16];
  CHECK(recv(a, buf, sizeof buf, 0) == 4 && std::string_view(buf, 4) == "ping");
  CHECK(shutdown(c, SHUT_WR) == 0);
  CHECK(recv(a, buf, sizeof buf, 0) == 0);  // half-close reaches the peer as EOF
  close(a);
  close(c);
  close(l);
  int sp[2], pp[2];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sp) == 0);
  CHECK(pipe2(pp, O_CLOEXEC) == 0);
  iovec iov[2]{{const_cast<char *>("a"), 1}, {const_cast<char *>("b"), 1}};
  CHECK(writev(pp[1], iov, 2) == 2);
  CHECK(read(pp[0], buf, 2) == 2);
  for (int fd : {sp[0], sp[1], pp[0], pp[1]}) close(fd);
  return 0;
}

static int files() {
  char dir[] = "/tmp/smokeXXXXXX";
  CHECK(mkdtemp(dir) != nullptr);
  std::string path = std::format("{}/f", dir);
  int fd = open(path.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  CHECK(fd >= 0);
  CHECK(fcntl(fd, F_GETFD) & FD_CLOEXEC);
  CHECK(write(fd, "abc", 3) == 3);
  CHECK(ftruncate(fd, 1 << 20) == 0);
  CHECK(fsync(fd) == 0);
  struct stat st{};
  CHECK(fstat(fd, &st) == 0 && st.st_size == (1 << 20));
  struct flock fl{};
  fl.l_type = F_WRLCK;
  fl.l_whence = SEEK_SET;
  fl.l_len = 0;
  CHECK(fcntl(fd, F_SETLK, &fl) == 0);
  close(fd);
  DIR *d = opendir(dir);
  CHECK(d != nullptr);
  int entries = 0;
  while (readdir(d)) entries++;
  closedir(d);
  CHECK(entries >= 3);  // ., .., f
  namespace fs = std::filesystem;
  CHECK(fs::exists(fs::path(path)));
  CHECK(fs::remove(fs::path(path)));
  CHECK(rmdir(dir) == 0);
  return 0;
}

static int processes() {
  pid_t pid = fork();
  CHECK(pid >= 0);
  if (pid == 0) {
    execl("/bin/sh", "sh", "-c", "exit 7", static_cast<char *>(nullptr));
    _exit(127);
  }
  int status = 0;
  CHECK(waitpid(pid, &status, 0) == pid);
  CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 7);
  pid_t child;
  char *const argv[] = {const_cast<char *>("sh"), const_cast<char *>("-c"),
                        const_cast<char *>("exit 3"), nullptr};
  CHECK(posix_spawn(&child, "/bin/sh", nullptr, nullptr, argv, environ) == 0);
  CHECK(waitpid(child, &status, 0) == child);
  CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 3);
  return 0;
}

int main() {
  std::cout << std::format("C++ {} on {} {}\n", __cplusplus, __GNUC__, __VERSION__);
  // C++20 features Node and V8 use: threads, atomics, ranges, format, filesystem, concepts.
  static_assert(__cpp_lib_format >= 201907L && __cpp_lib_ranges >= 202110L);
  static_assert(std::integral<int> && !std::integral<double>);
  std::atomic<int> total{0};
  std::mutex m;
  std::condition_variable cv;
  std::vector<std::jthread> threads;
  for (int i = 0; i < 16; ++i) {
    threads.emplace_back([&, i] {
      tls_counter = i;
      std::unique_lock lock(m);
      cv.wait_for(lock, std::chrono::milliseconds(1));
      total += tls_counter;
    });
  }
  for (auto &t : threads) t.join();
  CHECK(total == (15 * 16) / 2);
  char name[32] = {0};
  CHECK(pthread_setname_np(pthread_self(), "v8-worker") == 0);
  CHECK(pthread_getname_np(pthread_self(), name, sizeof name) == 0);
  CHECK(std::string_view(name) == "v8-worker");
  auto sum = std::views::iota(1, 5) | std::views::transform([](int x) { return x * x; }) |
             std::views::filter([](int x) { return x % 2 == 1; });
  int squares = 0;
  for (int x : sum) squares += x;
  CHECK(squares == 1 + 9);
  std::span<int> empty;
  CHECK(empty.empty());
  try {
    throw std::runtime_error("exceptions work");
  } catch (const std::runtime_error &e) {
    CHECK(std::string_view(e.what()) == "exceptions work");
  }
  if (int r = memory()) return r;
  if (int r = network()) return r;
  if (int r = files()) return r;
  if (int r = processes()) return r;
  // Random, time, backtrace, dlopen.
  unsigned char rnd[16];
  CHECK(getrandom(rnd, sizeof rnd, 0) == static_cast<int>(sizeof rnd));
  CHECK(getentropy(rnd, 8) == 0);
  timespec ts{};
  for (clockid_t c : {CLOCK_REALTIME, CLOCK_MONOTONIC, CLOCK_THREAD_CPUTIME_ID}) {
    CHECK(clock_gettime(c, &ts) == 0);
  }
  void *bt[32];
  CHECK(backtrace(bt, 32) >= 1);
  void *z = dlopen("libz.so.1", RTLD_NOW);
  if (!z) std::cerr << "(dlopen libz.so.1: " << dlerror() << ")\n";
  // Hurd specifics used by libuv's uv_exepath/uv_resident_set_memory/uv_get_total_memory.
  string_t exe{};
  kern_return_t kr = proc_get_exe(getproc(), getpid(), exe);
  if (kr) std::cerr << std::format("(proc_get_exe: {} {})\n", kr, std::generic_category().message(kr));
  else std::cout << std::format("proc_get_exe: {}\n", exe);
  task_basic_info_data_t tbi{};
  mach_msg_type_number_t count = TASK_BASIC_INFO_COUNT;
  CHECK(task_info(mach_task_self(), TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&tbi), &count) ==
        KERN_SUCCESS);
  host_basic_info_data_t hbi{};
  count = HOST_BASIC_INFO_COUNT;
  CHECK(host_info(mach_host_self(), HOST_BASIC_INFO, reinterpret_cast<host_info_t>(&hbi), &count) ==
        KERN_SUCCESS);
  std::cout << std::format("ok: {} threads, {} cpus, resident {} bytes, pid {}\n", 16,
                          hbi.avail_cpus, tbi.resident_size, getpid());
  return 0;
}
