#include "kernel/types.h"
#include "user/user.h"

int main(void)
{
  printf("=== vmtest3: swap restore correctness ===\n");

  // Allocate 80 pages — well over NFRAMES, forces heavy eviction
  int npages = 80;
  int n = npages * 4096;
  char *p = sbrklazy(n);
  if(p == (char*)-1){
    printf("sbrk failed\n");
    exit(1);
  }

  // Write a unique pattern to every page
  for(int i = 0; i < npages; i++)
    p[i * 4096] = (char)(i + 1);

  // Read back all pages — requires swap restore for evicted ones
  int failures = 0;
  for(int i = 0; i < npages; i++){
    if(p[i * 4096] != (char)(i + 1)){
      printf("page %d: expected %d got %d\n",
        i, (i+1)&0xff, (unsigned char)p[i*4096]);
      failures++;
    }
  }

  struct vmstats s;
  getvmstats(getpid(), &s);

  printf("pages_swapped_out: %d\n", s.pages_swapped_out);
  printf("pages_swapped_in:  %d\n", s.pages_swapped_in);
  printf("resident_pages:    %d\n", s.resident_pages);
  printf("correctness: %s\n", failures == 0 ? "PASS" : "FAIL");
  exit(0);
}
