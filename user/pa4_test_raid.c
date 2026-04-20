#include "kernel/types.h"
#include "kernel/disk.h"
#include "user/user.h"

#define PGSIZE 4096
#define NFRAMES 128

void test_raid(int mode) {
    int pid = fork();
    if(pid == 0) {
        setraidmode(mode);
        // Ensure disk stats don't skew timing or behavior
        setdisksched(0);

        int n = NFRAMES + 20; // enough to trigger swap
        char *b = sbrklazy(n * PGSIZE);
        
        for(int i = 0; i < n; i++) {
            b[i * PGSIZE] = (char)((mode + i) & 0xFF);
        }

        int ok = 1;
        for(int i = 0; i < n; i++) {
            if (b[i * PGSIZE] != (char)((mode + i) & 0xFF)) {
                ok = 0;
                break;
            }
        }

        if (ok) {
            printf("RAID mode %d: write/read OK\n", mode);
            exit(0);
        } else {
            printf("RAID mode %d: write/read FAILED\n", mode);
            exit(1);
        }
    }
    int st;
    wait(&st);
}

int main() {
    printf("=== PA4 Test RAID Modes ===\n");
    test_raid(0);
    test_raid(1);
    test_raid(2);
    exit(0);
}
