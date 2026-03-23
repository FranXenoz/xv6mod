#include "kernel/types.h"
#include "user/user.h"

int main(void) {
  int cpu_pid = fork();
  if(cpu_pid == 0) {
    volatile long x = 0;
    for(long i = 0; i < 2000000000L; i++) x += i;
    exit(0);
  }

  int sys_pid = fork();
  if(sys_pid == 0) {
    for(;;) getpid();
    exit(0);
  }

  printf("Long test: cpu_pid=%d  sys_pid=%d\n", cpu_pid, sys_pid);

  for(int t = 10; t <= 120; t += 10) {
    pause(10);
    struct mlfqinfo cpu_info, sys_info;
    getmlfqinfo(cpu_pid, &cpu_info);
    getmlfqinfo(sys_pid, &sys_info);
    printf("t=%d  CPU: lv=%d ticks=[%d,%d,%d,%d] scheduled=%d  "
           "SYS: lv=%d ticks=[%d,%d,%d,%d] scheduled=%d\n",
      t,
      cpu_info.level,
      cpu_info.ticks[0], cpu_info.ticks[1],
      cpu_info.ticks[2], cpu_info.ticks[3],
      cpu_info.times_scheduled,
      sys_info.level,
      sys_info.ticks[0], sys_info.ticks[1],
      sys_info.ticks[2], sys_info.ticks[3],
      sys_info.times_scheduled);
  }

  kill(cpu_pid);
  kill(sys_pid);
  wait(0);
  wait(0);
  printf("Long test done\n");
  exit(0);
}
