#include "kernel/types.h"
#include "user/user.h"

int main(void) {
  struct vmstats s;
  int pid = getpid();
  int r = getvmstats(pid, &s);
  if(r != 0){
    printf("getvmstats failed\n");
    exit(1);
  }
  printf("pid=%d page_faults=%d resident=%d evicted=%d\n",
    pid, s.page_faults, s.resident_pages, s.pages_evicted);
  printf("Chunk 1 OK\n");
  exit(0);
}