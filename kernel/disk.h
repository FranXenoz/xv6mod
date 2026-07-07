#ifndef _DISK_H_
#define _DISK_H_

// User-visible disk statistics structure (shared kernel/user)
struct diskstats {
    int    reads;
    int    writes;
    int total_latency;
    int    num_requests;
    int avg_latency;    // computed: total_latency / num_requests
};

#endif // _DISK_H_
