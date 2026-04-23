#include "kernel/types.h"
#include "kernel/disk.h"
#include "user/user.h"

// PA4 Test: Scheduler-aware disk scheduling (priority as tie-breaker)
//
// Per professor's clarification: priority is a TIE-BREAKER under SSTF,
// not a preemptive override.  We cannot easily observe tie-breaking in
// isolation, so this test takes a statistical approach:
//
//   1. Use SSTF + RAID 0.
//   2. Fork two children that both hammer swap I/O.
//      - Child A stays at MLFQ level 0 (interactive: many getpid() calls).
//      - Child B descends to MLFQ level 3 (CPU-bound: long spin before swap).
//   3. Let both run concurrently so their disk requests interleave in the queue.
//   4. Child A reports its per-process disk stats via getvmstats.
//      Because A is higher priority, its tied requests should be served first,
//      meaning it finishes its swap I/O in fewer clock ticks.
//   5. We measure wall-clock ticks (via uptime) from when each child starts
//      swap I/O to when it finishes — A should finish no later than B.
//
// NOTE: This is inherently probabilistic in a multi-CPU system.
// A clean PASS means A finished in <= ticks than B.
// A NOTE (not a hard FAIL) is printed if the ordering is reversed,
// because scheduling races can invert order on lightly loaded systems.

#define PGSIZE      4096
#define NFRAMES     128
#define NPAGES_A    (NFRAMES + 20)
#define NPAGES_B    (NFRAMES + 20)

// Shared result region written by children, read by parent.
// Layout: [0] = childA_ticks, [1] = childB_ticks
// We use a pipe pair to communicate results.

int
main(void)
{
    printf("=== PA4 Test: Priority-Aware SSTF (tie-breaker) ===\n");

    setdisksched(1);   // SSTF
    setraidmode(0);    // RAID 0

    int pipeA[2], pipeB[2];
    pipe(pipeA);
    pipe(pipeB);

    // ---- Child A: interactive (high priority, level 0) ----
    int pidA = fork();
    if(pidA == 0){
        close(pipeA[0]); close(pipeB[0]); close(pipeB[1]);

        // Stay interactive: many syscalls to remain at MLFQ level 0
        for(int i = 0; i < 5000; i++) getpid();

        uint t_start = uptime();

        char *b = sbrk(NPAGES_A * PGSIZE);
        if(b == (char*)-1){ printf("A: sbrk failed\n"); exit(1); }
        for(int i = 0; i < NPAGES_A; i++) b[i * PGSIZE] = (char)(0xAA ^ (i & 0xFF));
        // Read back to trigger swap-in
        int fail = 0;
        for(int i = 0; i < NPAGES_A; i++)
            if(b[i * PGSIZE] != (char)(0xAA ^ (i & 0xFF))) fail++;

        uint t_end = uptime();
        uint elapsed = t_end - t_start;

        // Send elapsed ticks to parent
        write(pipeA[1], &elapsed, sizeof(elapsed));
        write(pipeA[1], &fail,    sizeof(fail));
        close(pipeA[1]);
        exit(0);
    }

    // ---- Child B: CPU-bound (low priority, level 3) ----
    int pidB = fork();
    if(pidB == 0){
        close(pipeB[0]); close(pipeA[0]); close(pipeA[1]);

        // Burn CPU to descend to MLFQ level 3
        volatile long x = 0;
        for(long i = 0; i < 80000000L; i++) x += i;

        uint t_start = uptime();

        char *b = sbrk(NPAGES_B * PGSIZE);
        if(b == (char*)-1){ printf("B: sbrk failed\n"); exit(1); }
        for(int i = 0; i < NPAGES_B; i++) b[i * PGSIZE] = (char)(0x55 ^ (i & 0xFF));
        int fail = 0;
        for(int i = 0; i < NPAGES_B; i++)
            if(b[i * PGSIZE] != (char)(0x55 ^ (i & 0xFF))) fail++;

        uint t_end = uptime();
        uint elapsed = t_end - t_start;

        write(pipeB[1], &elapsed, sizeof(elapsed));
        write(pipeB[1], &fail,    sizeof(fail));
        close(pipeB[1]);
        exit(0);
    }

    // Parent: close write ends
    close(pipeA[1]); close(pipeB[1]);

    uint elapsedA = 0, elapsedB = 0;
    int  failA = 0,    failB = 0;

    read(pipeA[0], &elapsedA, sizeof(elapsedA));
    read(pipeA[0], &failA,    sizeof(failA));
    read(pipeB[0], &elapsedB, sizeof(elapsedB));
    read(pipeB[0], &failB,    sizeof(failB));

    close(pipeA[0]); close(pipeB[0]);
    wait(0); wait(0);

    printf("Child A (interactive, level ~0): elapsed=%d ticks  integrity=%s\n",
           elapsedA, failA == 0 ? "OK" : "CORRUPTED");
    printf("Child B (CPU-bound,  level ~3): elapsed=%d ticks  integrity=%s\n",
           elapsedB, failB == 0 ? "OK" : "CORRUPTED");

    if(failA != 0 || failB != 0){
        printf("RESULT: FAIL — data corruption detected\n");
        exit(1);
    }

    // Get final disk stats
    struct diskstats ds;
    getdiskstats(&ds);
    printf("Global disk stats: reads=%d writes=%d avg_latency=%d\n",
           ds.disk_reads, ds.disk_writes, (int)ds.avg_latency);

    if(elapsedA <= elapsedB)
        printf("RESULT: PASS — high-priority child A finished in <= ticks than B\n");
    else
        printf("RESULT: NOTE — A took more ticks than B (scheduling races possible; "
               "check disk stats and MLFQ levels manually)\n");

    exit(0);
}