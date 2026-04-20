#ifndef _DISK_H_
#define _DISK_H_

// User-visible disk statistics structure (shared kernel/user)
struct diskstats {
    int    disk_reads;
    int    disk_writes;
    uint64 total_latency;
    int    num_requests;
    uint64 avg_latency;    // computed: total_latency / num_requests
};

#endif // _DISK_H_
