#include "kernel/types.h"
#include "user/user.h"

int main(void) {
  for(int i = 0; i < 100000; i++)
    getpid();

  struct mlfqinfo info;
  getmlfqinfo(getpid(), &info);
  printf("syscallheavy: level=%d ticks=[%d,%d,%d,%d] scheduled=%d syscalls=%d\n",
    info.level,
    info.ticks[0], info.ticks[1], info.ticks[2], info.ticks[3],
    info.times_scheduled, info.total_syscalls);
  exit(0);
}
