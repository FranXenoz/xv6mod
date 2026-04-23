#include "types.h"
#include "param.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
//PA4
#include "disksched.h"

#define NSWAPSLOTS 256

// PA4: swap_space array removed — storage is now in sim_disk via RAID+disksched.
// Only the bitmap remains for slot allocation.
static int         swap_used[NSWAPSLOTS];
static struct spinlock swap_lock;

void
swapinit(void)
{
  initlock(&swap_lock, "swap");
  for(int i = 0; i < NSWAPSLOTS; i++)
    swap_used[i] = 0;
}

// Returns a free slot index, or -1 if swap is full.
int
swap_alloc(void)
{
  acquire(&swap_lock);
  for(int i = 0; i < NSWAPSLOTS; i++){
    if(!swap_used[i]){
      swap_used[i] = 1;
      release(&swap_lock);
      return i;
    }
  }
  release(&swap_lock);
  return -1;
}

void
swap_free(int slot)
{
  if(slot < 0 || slot >= NSWAPSLOTS)
    return;
  acquire(&swap_lock);
  swap_used[slot] = 0;
  release(&swap_lock);
}

void
swap_write(int slot, char *pa)
{
  if(slot < 0 || slot >= NSWAPSLOTS)
    panic("swap_write: bad slot");
  struct proc *p = myproc();
  int level = p ? p->mlfq_level : 3;
  int req_before = dstats.num_requests;

  raid_write(slot, pa, level);

  if(p){
    int req_delta = dstats.num_requests - req_before;
    if(req_delta > 0){
      p->disk_writes += req_delta;
      p->avg_disk_latency = (dstats.num_requests > 0)
        ? (int)(dstats.total_latency / dstats.num_requests) : 0;
    }
  }
}

void
swap_read(int slot, char *pa)
{
  if(slot < 0 || slot >= NSWAPSLOTS)
    panic("swap_read: bad slot");
  struct proc *p = myproc();
  int level = p ? p->mlfq_level : 3;
  int req_before = dstats.num_requests;

  raid_read(slot, pa, level);

  if(p){
    int req_delta = dstats.num_requests - req_before;
    if(req_delta > 0){
      p->disk_reads += req_delta;
      p->avg_disk_latency = (dstats.num_requests > 0)
        ? (int)(dstats.total_latency / dstats.num_requests) : 0;
    }
  }
}