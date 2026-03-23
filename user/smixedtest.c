#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int main() {
  int cpu_pid, sys_pid;

  // CPU-bound child
  if((cpu_pid = fork()) == 0){
    volatile long x = 0;
    while(1) x++;
    exit(0);
  }

  // Syscall-heavy child
  if((sys_pid = fork()) == 0){
    while(1) getpid();
    exit(0);
  }

  printf("Mixed test: cpu_pid=%d  sys_pid=%d\n", cpu_pid, sys_pid);

  for(int t = 10; t <= 200; t += 10){
    // wait ~10 ticks
    for(volatile long i = 0; i < 5000000L; i++);

    struct mlfqinfo cpu_info, sys_info;
    getmlfqinfo(cpu_pid, &cpu_info);
    getmlfqinfo(sys_pid, &sys_info);

    printf("t=%d  CPU: lv=%d ticks=[%d,%d,%d,%d] scheduled=%d  SYS: lv=%d ticks=[%d,%d,%d,%d] scheduled=%d\n",
      t,
      cpu_info.level, cpu_info.ticks[0], cpu_info.ticks[1], cpu_info.ticks[2], cpu_info.ticks[3], cpu_info.times_scheduled,
      sys_info.level, sys_info.ticks[0], sys_info.ticks[1], sys_info.ticks[2], sys_info.ticks[3], sys_info.times_scheduled);
  }

  kill(cpu_pid);
  kill(sys_pid);
  wait(0);
  wait(0);
  printf("Mixed test done\n");
  exit(0);
}
