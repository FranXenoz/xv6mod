#include "kernel/types.h"
#include "user/user.h"

int main(void) {
  volatile long x = 0;
  for(long i = 0; i < 500000000L; i++)
    x += i;

  struct mlfqinfo info;
  getmlfqinfo(getpid(), &info);
  printf("cpubound: level=%d ticks=[%d,%d,%d,%d] scheduled=%d\n",
    info.level,
    info.ticks[0], info.ticks[1], info.ticks[2], info.ticks[3],
    info.times_scheduled);
  exit(0);
}
