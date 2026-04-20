#ifndef _DISKSCHED_H_
#define _DISKSCHED_H_

#include "spinlock.h"

#define NDISKS          4
#define NDISK_BLOCKS    256     // blocks per simulated disk (256 to support RAID 1 with NSWAPSLOTS=256)
#define DISK_ROTATIONAL_C 10   // constant rotational delay per request
#define DREQ_QUEUE_SIZE   64   // max pending requests in queue
#define DISK_SCHED_FCFS   0
#define DISK_SCHED_SSTF   1

// One pending disk request
struct disk_req {
    int  disk_id;       // which simulated disk (0-3)
    int  block_id;      // which block on that disk (0-NDISK_BLOCKS-1)
    int  is_write;      // 0 = read, 1 = write
    char *buf;          // caller-provided PGSIZE buffer
    int  proc_level;    // p->level of requesting process (0=highest priority)
    int  valid;         // 1 if this slot is occupied
};

// Global disk state (defined in disksched.c)
extern char sim_disk[NDISKS][NDISK_BLOCKS][PGSIZE];  // the actual storage
extern int  disk_head[NDISKS];                        // current head position
extern int  disk_sched_policy;                        // FCFS or SSTF

// Disk statistics
struct disk_stats {
    int    disk_reads;
    int    disk_writes;
    uint64 total_latency;
    int    num_requests;
};
extern struct disk_stats dstats;

// Function declarations
void disksched_init(void);
void disksched_submit(int disk_id, int block_id, int is_write,
                      char *buf, int proc_level);
int  disksched_set_policy(int policy);

#endif // _DISKSCHED_H_
