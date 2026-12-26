#include "fo4/text/bounded_regex.hpp"
#include <gtest/gtest.h>
#ifdef __linux__
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <fcntl.h>
#include <iterator>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {

bool refuse_clone3_and_close_range() {
  sock_filter filter[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_clone3, 1, 0),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_close_range, 0, 1),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
  };
  sock_fprog program{static_cast<unsigned short>(std::size(filter)), filter};
  return ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0 && ::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0;
}

// Constraint: the pipe descriptor must stay above the lowered limit, or the check proves nothing.
int search_in_a_strict_sandbox() {
  int ends[2];
  rlimit limit{};
  if (::pipe(ends) != 0 || ::getrlimit(RLIMIT_NOFILE, &limit) != 0) return 2;
  const int high = ::fcntl(ends[1], F_DUPFD, static_cast<int>(std::min<rlim_t>(limit.rlim_cur, 1024) / 2));
  ::close(ends[1]);
  if (high < 0) return 3;
  limit.rlim_cur = static_cast<rlim_t>(high / 2);
  if (::setrlimit(RLIMIT_NOFILE, &limit) != 0 || !refuse_clone3_and_close_range()) return 4;
  const fo4::text::BoundedRegex regex("a+", false, std::chrono::seconds(5));
  if (!regex.search("aaa")) return 5;
  ::close(high);
  char byte = 0;
  if (::fcntl(ends[0], F_SETFL, O_NONBLOCK) != 0) return 6;
  return ::read(ends[0], &byte, 1) == 0 ? 0 : 7;
}

TEST(BoundedRegex, StartsAnIsolatedWorkerWhereCloneThreeAndCloseRangeAreRefused) {
  GTEST_FLAG_SET(death_test_style, "threadsafe");
  EXPECT_EXIT(_exit(search_in_a_strict_sandbox()), ::testing::ExitedWithCode(0), "");
}

}  // namespace
#endif
