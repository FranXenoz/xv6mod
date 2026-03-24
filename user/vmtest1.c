#include "kernel/types.h"
#include "user/user.h"

int main(void)
{
  int pid = getpid();
  struct vmstats before, after;

  getvmstats(pid, &before);

  // Allocate 60 pages worth of memory (more than NFRAMES=50)
  // This forces eviction
  int n = 60 * 4096;
  char *p = sbrklazy(n);
  if(p == (char*)-1){
    printf("sbrk failed\n");
    exit(1);
  }

  // Touch every page sequentially
  for(int i = 0; i < n; i += 4096)
    p[i] = (char)(i & 0xff);

  // Read back to verify swap restore works
  int ok = 1;
  for(int i = 0; i < n; i += 4096){
    if(p[i] != (char)(i & 0xff)){
      printf("data mismatch at page %d\n", i/4096);
      ok = 0;
    }
  }

  getvmstats(pid, &after);

  printf("=== vmtest1: sequential access over NFRAMES ===\n");
  printf("page_faults:     %d\n", after.page_faults     - before.page_faults);
  printf("pages_evicted:   %d\n", after.pages_evicted   - before.pages_evicted);
  printf("pages_swapped_out: %d\n", after.pages_swapped_out - before.pages_swapped_out);
  printf("pages_swapped_in:  %d\n", after.pages_swapped_in  - before.pages_swapped_in);
  printf("resident_pages:  %d\n", after.resident_pages);
  printf("data integrity:  %s\n", ok ? "PASS" : "FAIL");
  exit(0);
}
