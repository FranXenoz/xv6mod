#include "kernel/types.h"
#include "user/user.h"

int main(void) {
  int pid = fork();
  if(pid == 0) {
    volatile long x = 0;
    for(long i = 0; i < 10000000000L; i++) x += i;
    exit(0);
  }

  printf("Boost test: watching pid=%d\n", pid);

  for(int t = 10; t <= 200; t += 10) {
    pause(10);
    struct mlfqinfo info;
    getmlfqinfo(pid, &info);
    printf("t=%d  lv=%d ticks=[%d,%d,%d,%d] scheduled=%d\n",
      t,
      info.level,
      info.ticks[0], info.ticks[1],
      info.ticks[2], info.ticks[3],
      info.times_scheduled);
  }

  kill(pid);
  wait(0);
  printf("Boost test done\n");
  exit(0);
}