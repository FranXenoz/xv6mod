#include "kernel/types.h"
#include "kernel/disk.h"
#include "user/user.h"

#define PGSIZE 4096
#define NFRAMES 128

int main() {
    printf("=== PA4 Test Priority-Aware Disk Scheduling ===\n");
    
    setdisksched(1); // SSTF priority-aware
    setraidmode(0);

    int pidA = fork();
    if(pidA == 0) { 
        // Child A (High Priority: keep MLFQ Level 0 by taking short timeslices)
        for(int i=0; i<100; i++) getpid(); 
        
        struct diskstats d1, d2;
        getdiskstats(&d1);
        int n = NFRAMES + 10;
        char *b = sbrklazy(n * PGSIZE);
        for(int i=0; i<n; i++) b[i*PGSIZE] = 1;
        
        getdiskstats(&d2);
        
        int req = d2.num_requests - d1.num_requests;
        uint64 lat = d2.total_latency - d1.total_latency;
        int avg = req > 0 ? (int)(lat / req) : 0;
        exit(avg);
    }

    int pidB = fork();
    if(pidB == 0) { 
        // Child B (Low Priority: burn CPU to drop to MLFQ Level 3)
        volatile long x = 0;
        for(long i=0; i<50000000; i++) x += i;
        
        struct diskstats d1, d2;
        getdiskstats(&d1);
        int n = NFRAMES + 20;
        char *b = sbrklazy(n * PGSIZE);
        for(int i=0; i<n; i++) b[i*PGSIZE] = 2; // trigger swap
        
        getdiskstats(&d2);
        
        int req = d2.num_requests - d1.num_requests;
        uint64 lat = d2.total_latency - d1.total_latency;
        int avg = req > 0 ? (int)(lat / req) : 0;
        exit(avg);
    }
    
    int st, wpid;
    int stA = -1, stB = -1;
    
    wpid = wait(&st);
    if(wpid == pidA) stA = st; else stB = st;
    wpid = wait(&st);
    if(wpid == pidA) stA = st; else stB = st;
    
    printf("Child A (High Priority / Level 0) disk latency: %d\n", stA);
    printf("Child B (Low Priority / Level 3) disk latency: %d\n", stB);
    
    if(stA <= stB) {
        printf("Priority scheduling PASSED! (High priority was served with equal or better latency)\n");
    } else {
        printf("Priority scheduling WARNING/FAIL. (High priority got worse latency)\n");
    }
    
    exit(0);
}
