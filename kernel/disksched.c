#include "types.h"
#include "param.h"
#include "riscv.h"
#include "spinlock.h"
#include "defs.h"
#include "disksched.h"

// Global simulated disk storage (~4 MB in BSS, zero-initialized)
char sim_disk[NDISKS][NDISK_BLOCKS][PGSIZE];

// Current head position for each disk (all start at 0)
int disk_head[NDISKS];

// Current scheduling policy (default: FCFS)
int disk_sched_policy = DISK_SCHED_FCFS;

// Global disk statistics
struct disk_stats dstats;

// Lock protecting dreq_queue[], disk_head[], dstats, disk_sched_policy
struct spinlock disksched_lock;

// Request queue
struct disk_req dreq_queue[DREQ_QUEUE_SIZE];

// Internal: absolute value helper
static int
abs_val(int x)
{
  return x < 0 ? -x : x;
}

// Internal: pick and execute the best request from the queue.
// Called with disksched_lock held.
static void
dispatch_one(void)
{
  int best = -1;
  int best_seek = -1;
  int best_level = -1;

  if(disk_sched_policy == DISK_SCHED_FCFS) {
    // FCFS: pick first valid entry (lowest index)
    for(int i = 0; i < DREQ_QUEUE_SIZE; i++) {
      if(dreq_queue[i].valid) {
        best = i;
        break;
      }
    }
  } else {
    // SSTF: pick entry with smallest seek distance
    // Tie-break: lowest proc_level (highest MLFQ priority)
    for(int i = 0; i < DREQ_QUEUE_SIZE; i++) {
      if(!dreq_queue[i].valid)
        continue;
      int seek = abs_val(disk_head[dreq_queue[i].disk_id] - dreq_queue[i].block_id);
      if(best == -1 || seek < best_seek ||
         (seek == best_seek && dreq_queue[i].proc_level < best_level)) {
        best = i;
        best_seek = seek;
        best_level = dreq_queue[i].proc_level;
      }
    }
  }

  if(best == -1)
    return;  // no valid entries

  struct disk_req *req = &dreq_queue[best];

  // Compute latency
  int old_head = disk_head[req->disk_id];
  int seek = abs_val(old_head - req->block_id);
  int latency = seek + DISK_ROTATIONAL_C;

  // Update head position
  disk_head[req->disk_id] = req->block_id;

  // Execute the I/O
  if(req->is_write) {
    memmove(sim_disk[req->disk_id][req->block_id], req->buf, PGSIZE);
    dstats.disk_writes++;
  } else {
    memmove(req->buf, sim_disk[req->disk_id][req->block_id], PGSIZE);
    dstats.disk_reads++;
  }

  // Update statistics
  dstats.total_latency += latency;
  dstats.num_requests++;

  // Free the slot
  req->valid = 0;
}

// Initialize the disk scheduler subsystem.
// Called from main() after kinit() and before userinit().
void
disksched_init(void)
{
  initlock(&disksched_lock, "disksched");
  memset(sim_disk, 0, sizeof(sim_disk));
  memset(dreq_queue, 0, sizeof(dreq_queue));
  memset(&dstats, 0, sizeof(dstats));
  for(int i = 0; i < NDISKS; i++)
    disk_head[i] = 0;
}

// Submit a disk request and immediately dispatch it.
void
disksched_submit(int disk_id, int block_id, int is_write,
                 char *buf, int proc_level)
{
  acquire(&disksched_lock);

  // Find a free slot in the request queue
  int slot = -1;
  for(int i = 0; i < DREQ_QUEUE_SIZE; i++) {
    if(!dreq_queue[i].valid) {
      slot = i;
      break;
    }
  }

  if(slot == -1) {
    release(&disksched_lock);
    panic("disksched_submit: request queue full");
  }

  // Fill the request
  dreq_queue[slot].disk_id = disk_id;
  dreq_queue[slot].block_id = block_id;
  dreq_queue[slot].is_write = is_write;
  dreq_queue[slot].buf = buf;
  dreq_queue[slot].proc_level = proc_level;
  dreq_queue[slot].valid = 1;

  // Dispatch the best request
  dispatch_one();

  release(&disksched_lock);
}

// Set the disk scheduling policy (FCFS or SSTF).
// Returns 0 on success, -1 on invalid policy.
int
disksched_set_policy(int policy)
{
  if(policy != DISK_SCHED_FCFS && policy != DISK_SCHED_SSTF)
    return -1;
  acquire(&disksched_lock);
  disk_sched_policy = policy;
  release(&disksched_lock);
  return 0;
}
