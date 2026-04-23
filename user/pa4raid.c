#include "kernel/types.h"
#include "kernel/disk.h"
#include "user/user.h"

// PA4 Test: RAID mode correctness
//
// For each RAID mode (0, 1, 2):
//   - Fork a child so its address space is isolated
//   - Allocate memory exceeding NFRAMES to trigger swap via RAID
//   - Write a unique per-page pattern
//   - Read back and verify every page matches
//
// This confirms that swap_write → raid_write → disksched_submit → sim_disk
// and swap_read → raid_read → disksched_submit → sim_disk round-trips
// correctly for every RAID mode.

#define PGSIZE  4096
#define NFRAMES 128
#define NPAGES  (NFRAMES + 40)   // well above cap — forces real eviction

static void
test_mode(int mode)
{
    const char *names[] = {"RAID-0 (stripe)", "RAID-1 (mirror)", "RAID-5 (parity)"};

    int pid = fork();
    if(pid == 0){
        setraidmode(mode);
        setdisksched(0);   // FCFS — deterministic

        char *b = sbrklazy(NPAGES * PGSIZE);
        if(b == (char*)-1){
            printf("  [%s] sbrklazy failed\n", names[mode]);
            exit(1);
        }

        // Write: each page byte = (mode*37 + page_index) & 0xFF
        for(int i = 0; i < NPAGES; i++)
            b[i * PGSIZE] = (char)((mode * 37 + i) & 0xFF);

        // Read back
        int failures = 0;
        for(int i = 0; i < NPAGES; i++){
            char expected = (char)((mode * 37 + i) & 0xFF);
            if(b[i * PGSIZE] != expected){
                if(failures < 3)
                    printf("  [%s] page %d: expected 0x%x got 0x%x\n",
                           names[mode], i,
                           (unsigned char)expected,
                           (unsigned char)b[i * PGSIZE]);
                failures++;
            }
        }

        if(failures == 0)
            printf("  [%s] PASS — all %d pages verified\n", names[mode], NPAGES);
        else
            printf("  [%s] FAIL — %d/%d pages corrupted\n", names[mode], failures, NPAGES);

        exit(failures == 0 ? 0 : 1);
    }

    int st;
    wait(&st);
    if(st != 0){
        printf("  [%s] child exited with error\n", names[mode]);
    }
}

int
main(void)
{
    printf("=== PA4 Test: RAID Mode Correctness ===\n");
    test_mode(0);
    test_mode(1);
    test_mode(2);
    printf("=== Done ===\n");
    exit(0);
}