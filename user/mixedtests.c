#include "kernel/types.h"
#include "user/user.h"

int main(void) {
  int pid = fork();
  if(pid == 0) {
    // child: cpu bound
    volatile long x = 0;
    for(long i = 0; i < 500000000L; i++) x += i;
    struct mlfqinfo info;
    getmlfqinfo(getpid(), &info);
    printf("child(cpu): level=%d ticks=[%d,%d,%d,%d]\n",
      info.level, info.ticks[0], info.ticks[1], info.ticks[2], info.ticks[3]);
    exit(0);
  } else {
    // parent: syscall heavy
    for(int i = 0; i < 100000; i++) getpid();
    struct mlfqinfo info;
    getmlfqinfo(getpid(), &info);
    printf("parent(syscall): level=%d ticks=[%d,%d,%d,%d]\n",
      info.level, info.ticks[0], info.ticks[1], info.ticks[2], info.ticks[3]);
    wait(0);
  }
  exit(0);
}
