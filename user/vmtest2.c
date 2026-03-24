#include "kernel/types.h"
#include "user/user.h"

int main(void)
{
  printf("=== vmtest2: scheduler-aware eviction ===\n");

  int pid1 = fork();
  if(pid1 == 0){
    // Child 1: CPU-bound — spins to get demoted to high mlfq_level
    for(volatile int i = 0; i < 5000000; i++);

    // Now allocate memory
    int n = 40 * 4096;
    char *p = sbrklazy(n);
    for(int i = 0; i < n; i += 4096)
      p[i] = 1;

    struct vmstats s;
    getvmstats(getpid(), &s);
    printf("CPU-bound child: evicted=%d swapped_out=%d\n",
      s.pages_evicted, s.pages_swapped_out);
    exit(0);
  }

  int pid2 = fork();
  if(pid2 == 0){
    // Child 2: interactive — pauses to stay at low mlfq_level
    pause(2);

    int n = 40 * 4096;
    char *p = sbrk(n);
    for(int i = 0; i < n; i += 4096)
      p[i] = 2;

    struct vmstats s;
    getvmstats(getpid(), &s);
    printf("Interactive child: evicted=%d swapped_out=%d\n",
      s.pages_evicted, s.pages_swapped_out);
    exit(0);
  }

  wait(0);
  wait(0);
  printf("vmtest2 done\n");
  exit(0);
}
