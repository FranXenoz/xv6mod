#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int main() {
  printf("Mixed workload test started\n");
  for(int i = 0; i < 5; i++) {
    if(fork() == 0) {
      // child: CPU-bound
      for(int j = 0; j < 10000000; j++) {
        // busy
      }
      exit(0);
    }
  }
  for(int i = 0; i < 3; i++) {
    if(fork() == 0) {
      // child: syscall-heavy
      for(int j = 0; j < 1000; j++) {
        getpid();
      }
      exit(0);
    }
  }
  // wait for all
  for(int i = 0; i < 8; i++) {
    wait(0);
  }
  printf("Mixed workload test finished\n");
  exit(0);
}
