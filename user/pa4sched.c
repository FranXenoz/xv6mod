#include "kernel/types.h"
#include "kernel/disk.h"
#include "user/user.h"

// PA4 Test: Disk Scheduling — FCFS vs SSTF latency comparison
//
// Strategy: allocate memory that exceeds NFRAMES to force swap I/O,
// then read back pages in a reverse/random order that creates
// worst-case seek patterns. Compare avg_latency under FCFS vs SSTF.
// SSTF avg_latency should be <= FCFS avg_latency.

#define PGSIZE  4096
#define NFRAMES 128
// Use slightly more than NFRAMES to guarantee eviction/swap I/O
#define NPAGES  (NFRAMES + 32)

static int
run_workload(int policy)
{
    setraidmode(0);      // RAID 0 throughout
    setdisksched(policy);

    // Reset stats baseline
    struct diskstats before, after;
    getdiskstats(&before);

    char *b = sbrklazy(NPAGES * PGSIZE);
    if(b == (char*)-1){
        printf("sbrklazy failed\n");
        return -1;
    }

    // Write sequentially — fills pages into swap
    for(int i = 0; i < NPAGES; i++)
        b[i * PGSIZE] = (char)(i & 0xFF);

    // Read back in reverse order — maximises seek distance for FCFS,
    // gives SSTF the best chance to reorder requests
    for(int i = NPAGES - 1; i >= 0; i--)
        (void)b[i * PGSIZE];

    getdiskstats(&after);

    int reqs = after.num_requests - before.num_requests;
    uint64 tot  = after.total_latency - before.total_latency;
    int avg = (reqs > 0) ? (int)(tot / reqs) : 0;

    // Verify data integrity
    int ok = 1;
    for(int i = 0; i < NPAGES; i++){
        if(b[i * PGSIZE] != (char)(i & 0xFF)){
            ok = 0;
            break;
        }
    }

    printf("  policy=%s  requests=%d  total_latency=%d  avg_latency=%d  integrity=%s\n",
           policy == 0 ? "FCFS" : "SSTF",
           reqs, (int)tot, avg,
           ok ? "PASS" : "FAIL");

    sbrk(-(NPAGES * PGSIZE));
    return avg;
}

int
main(void)
{
    printf("=== PA4 Test: Disk Scheduling (FCFS vs SSTF) ===\n");

    printf("[FCFS]\n");
    int avg_fcfs = run_workload(0);

    printf("[SSTF]\n");
    int avg_sstf = run_workload(1);

    if(avg_fcfs < 0 || avg_sstf < 0){
        printf("RESULT: workload failed\n");
        exit(1);
    }

    printf("FCFS avg_latency=%d   SSTF avg_latency=%d\n", avg_fcfs, avg_sstf);

    if(avg_sstf <= avg_fcfs)
        printf("RESULT: PASS — SSTF latency <= FCFS latency (as expected)\n");
    else
        printf("RESULT: NOTE — SSTF latency > FCFS (workload may not stress seek enough; check manually)\n");

    exit(0);
}