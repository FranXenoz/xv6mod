#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int main(void) {
  int pid = getpid();
  printf("PID: %d\n", pid);
  printf("Current MLFQ level: %d\n", getlevel());

  struct mlfqinfo info;
  if(getmlfqinfo(pid, &info) == 0) {
    printf("Level:           %d\n", info.level);
    printf("Ticks [0,1,2,3]: %d %d %d %d\n",
           info.ticks[0], info.ticks[1], info.ticks[2], info.ticks[3]);
    printf("Times scheduled: %d\n", info.times_scheduled);
    printf("Total syscalls:  %d\n", info.total_syscalls);
  } else {
    printf("getmlfqinfo failed\n");
  }
  exit(0);
}
