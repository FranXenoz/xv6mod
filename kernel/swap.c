#include "types.h"
#include "param.h"
#include "riscv.h"
#include "spinlock.h"
#include "defs.h"

#define NSWAPSLOTS 128

static char        swap_space[NSWAPSLOTS][PGSIZE];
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

// Copy a physical page into a swap slot.
void
swap_write(int slot, char *pa)
{
  if(slot < 0 || slot >= NSWAPSLOTS)
    panic("swap_write: bad slot");
  acquire(&swap_lock);
  memmove(swap_space[slot], pa, PGSIZE);
  release(&swap_lock);
}

// Copy a swap slot back into a physical page.
void
swap_read(int slot, char *pa)
{
  if(slot < 0 || slot >= NSWAPSLOTS)
    panic("swap_read: bad slot");
  acquire(&swap_lock);
  memmove(pa, swap_space[slot], PGSIZE);
  release(&swap_lock);
}