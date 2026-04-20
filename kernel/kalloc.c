// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

//PA3 Addition
#include "spinlock.h"
#include "proc.h"

#define NFRAMES 128

struct frame_entry {
  int      in_use;
  struct proc *owner;
  uint64   va;
  int      ref_bit;
  uint64   pa;
};

struct frame_entry frame_table[NFRAMES];
struct spinlock    frame_lock;
int                frame_count = 0;  // how many user frames currently allocated
//PA3 Addition complete

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

struct {
  struct spinlock lock;
  struct run *freelist;
} kmem;

void
kinit()
{
  initlock(&kmem.lock, "kmem");
  initlock(&frame_lock, "frametable");
  memset(frame_table, 0, sizeof(frame_table));
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
    kfree(p);
}

// Free the page of physical memory pointed at by pa,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(void *pa)
{
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  frame_free((uint64)pa);

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;

  acquire(&kmem.lock);
  r->next = kmem.freelist;
  kmem.freelist = r;
  release(&kmem.lock);
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;

  acquire(&kmem.lock);
  r = kmem.freelist;
  if(r)
    kmem.freelist = r->next;
  release(&kmem.lock);

  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  return (void*)r;
}

//PA3 Addition
// Register a newly allocated user page in the frame table.
// Returns 1 on success, 0 if table is full (caller must evict).
int
frame_alloc(uint64 pa, uint64 va, struct proc *owner)
{
  acquire(&frame_lock);
  if(frame_count >= NFRAMES){
    release(&frame_lock);
    return 0;  // table full — caller must evict
  }
  for(int i = 0; i < NFRAMES; i++){
    if(!frame_table[i].in_use){
      frame_table[i].in_use  = 1;
      frame_table[i].pa      = pa;
      frame_table[i].va      = va;
      frame_table[i].owner   = owner;
      frame_table[i].ref_bit = 0;  // freshly allocated = recently used
      frame_count++;
      release(&frame_lock);
      return 1;
    }
  }
  release(&frame_lock);
  return 0;
}

// Remove a frame table entry by physical address.
// Called when a page is freed (freeproc, uvmunmap paths).

/*void
frame_free(uint64 pa)
{
  acquire(&frame_lock);
  for(int i = 0; i < NFRAMES; i++){
    if(frame_table[i].in_use && frame_table[i].pa == pa){
      struct proc *owner = frame_table[i].owner;
      frame_table[i].in_use  = 0;
      frame_table[i].owner   = 0;
      frame_table[i].va      = 0;
      frame_table[i].ref_bit = 0;
      frame_table[i].pa      = 0;
      frame_count--;
      release(&frame_lock);
      // Decrement resident_pages of owner
      if(owner){
        acquire(&owner->lock);
        if(owner->state != UNUSED && owner->state != ZOMBIE)
          owner->resident_pages--;
        release(&owner->lock);
      }
      return;
    }
  }
  release(&frame_lock);
}*/

void
frame_free(uint64 pa)
{
  acquire(&frame_lock);
  for(int i = 0; i < NFRAMES; i++){
    if(frame_table[i].in_use && frame_table[i].pa == pa){
      struct proc *owner = frame_table[i].owner;
      frame_table[i].in_use  = 0;
      frame_table[i].owner   = 0;
      frame_table[i].va      = 0;
      frame_table[i].ref_bit = 0;
      frame_table[i].pa      = 0;
      frame_count--;
      release(&frame_lock);
      // No lock here — called from kfork/freeproc which may already hold p->lock
      if(owner && owner->state != UNUSED && owner->state != ZOMBIE)
        owner->resident_pages--;
      return;
    }
  }
  release(&frame_lock);
}