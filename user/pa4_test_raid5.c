#include "kernel/types.h"
#include "kernel/disk.h"
#include "user/user.h"

#define PGSIZE 4096
#define NFRAMES 128

int main() {
    printf("=== PA4 Test RAID 5 Correctness ===\n");
    
    // We do this in a fork so we clean up memory on exit without hassle
    int pid = fork();
    if(pid == 0) {
        setraidmode(2); // RAID 5
        setdisksched(0);

        int n = NFRAMES + 30; // trigger some swaps
        char *b = sbrklazy(n * PGSIZE);
        
        printf("Writing pattern to swap slots...\n");
        for(int i = 0; i < n; i++) {
            b[i * PGSIZE] = (char)(0x5A ^ (i % 256));
        }

        printf("Pattern written. Testing reconstruction...\n");
        // Use our special mode 100+disk_id to fail and zero out disk 0!
        setraidmode(100 + 0);

        // Now, read the pages back. 
        // Some of these pages will correspond to data stored on disk 0.
        // During read, the kernel will print the reconstruction trace
        // and XOR from the remaining disks and parity.
        int ok = 1;
        for(int i = 0; i < n; i++) {
            if (b[i * PGSIZE] != (char)(0x5A ^ (i % 256))) {
                ok = 0;
                break;
            }
        }
        
        if (ok) {
            printf("RAID 5 Reconstruction Verification: PASSED\n");
            exit(0);
        } else {
            printf("RAID 5 Reconstruction Verification: FAILED (Data corruption)\n");
            exit(1);
        }
    }
    
    int st;
    wait(&st);
    
    exit(st);
}
