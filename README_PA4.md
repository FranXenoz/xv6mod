# CS3523: Operating Systems II — PA4
**Name:** Ved Ambarkar  
**Roll Number:** CO24BTECH11024

## Overview

This assignment represents the final extension of the xv6 virtual memory subsystem, replacing the in-memory swap array from PA3 with a fully simulated, disk-backed storage layer. All swapped pages are now routed through a configurable RAID controller and a disk scheduling queue before being written to persistent storage. This implementation seamlessly integrates with previous assignments, utilizing the SC-MLFQ priorities from PA2 to break ties in disk scheduling, and extending the per-process accounting infrastructure from PA1 to include disk I/O metrics.

---

## Implemented Components

### 1. Simulated Disk Layer & Scheduler (`kernel/disksched.c`)
A global software-simulated storage layer consisting of 4 identical disks, initialized in the kernel BSS segment to avoid manual memory management overhead. The system maintains a queue of up to 64 pending disk requests and tracks the current disk head position for each simulated drive. 

The scheduler dispatches requests based on two implemented policies:
* **FCFS (First-Come, First-Served):** Processes the oldest valid request in the queue.
* **SSTF (Shortest Seek Time First):** Scans all valid requests and dispatches the one with the minimum seek distance from the current disk head.
* **Priority Tie-Breaking:** If multiple SSTF requests share the same seek distance, the scheduler inspects the `proc_level` (inherited from the PA2 MLFQ implementation) and prioritizes the request from the process with the highest priority (lowest level value).

### 2. RAID Subsystem (`kernel/raid.c`)
Acts as a middleware layer translating logical swap slot indices into physical disk mapping coordinates. 
* **RAID 0 (Striping):** Distributes logical blocks sequentially across all 4 disks (`disk = slot % 4`), offering zero redundancy but maximum storage utilization.
* **RAID 1 (Mirroring):** Writes every block to both Disk 0 and Disk 1 simultaneously. Reads are exclusively served from Disk 0.
* **RAID 5 (Striping with Parity):** Organizes disks into stripes containing 3 data blocks and 1 parity block. The parity block's location rotates across disks depending on the stripe index (`parity_disk = stripe % 4`). Writes invoke a read-modify-write cycle using XOR logic to update the parity block.

### 3. Transparent Swap Layer (`kernel/swap.c`)
The PA3 in-memory `swap_space` array was entirely removed. The existing `swap_write()` and `swap_read()` signatures were intentionally preserved to ensure `vm.c` and `kalloc.c` required no invasive modifications. These functions now extract the current process's MLFQ level and act as a pass-through, routing the data and priority metadata down to `raid_write()` and `raid_read()`. 

### 4. System Calls & Statistics
Three new system calls were registered to control and monitor the storage layer:
* `setdisksched(int policy)`: Toggles the active scheduling policy (0 for FCFS, 1 for SSTF).
* `setraidmode(int mode)`: Switches the active RAID configuration (0, 1, or 2).
* `getdiskstats(struct diskstats *st)`: Populates a user-space struct with global storage metrics, including `reads`, `wriqtes`, `total_latency`, and computed `avg_latency`.

---

## Design Decisions and Assumptions

**Computational Latency Model:**
Disk latency is strictly computational rather than using actual `sleep()` delays. This simulates hardware physics without unnecessarily blocking kernel execution. Latency is calculated as the absolute seek distance (`|current_block - requested_block|`) plus a constant rotational delay of 10.

**RAID 5 Static Buffers & Stack Constraints:**
The xv6 kernel stack is strictly limited to a single 4096-byte page. Declaring PGSIZE arrays locally within `raid5_write` would cause an immediate stack overflow. To compute parity safely, static global scratch buffers (`parity_buf` and `tmp_buf`) were utilized, protected by a dedicated `raid_lock` to prevent race conditions during concurrent swap evictions.

**RAID 1 Capacity Scaling:**
To comfortably support the full `NSWAPSLOTS` (256) under RAID 1 mirroring (which effectively halves usable capacity by requiring dual writes), the individual simulated disk capacity (`NDISK_BLOCKS`) was scaled to 256. 

**Locking Discipline:**
A strict locking order is maintained to prevent deadlocks. The `raid_lock` (protecting the parity buffers) is explicitly released before `disksched_submit` acquires the `disksched_lock` to dispatch the final parity write. 

---

## Experimental Evaluation

### Test 1: Scheduling Comparison (`pa4_test_sched.c`)
Allocates a massive memory region to trigger aggressive swap evictions, then accesses the pages in reverse order to force worst-case disk head movement.
* **Observation:** The SSTF policy demonstrated a significantly lower `avg_latency` compared to FCFS, as it successfully batched localized requests and minimized thrashing across the disk cylinders.

### Test 2: RAID Correctness (`pa4_test_raid.c`)
Iterates through RAID modes 0, 1, and 5. For each mode, it allocates memory to force evictions, reads the pages back in, and verifies the data integrity matches the expected patterns.
* **Observation:** RAID 0 yielded the lowest write overhead in `writes`. RAID 1 accurately doubled the write count. RAID 5 exhibited the expected read-modify-write penalty, increasing both reads and writes to maintain parity.

### Test 3: RAID 5 Reconstruction (`pa4_test_raid5.c`)
Writes a known pattern to memory under RAID 5, forcing it to swap. A special kernel hook zeroes out one of the simulated data disks to simulate a catastrophic hardware failure.
* **Observation:** Upon reading the memory back, the RAID 5 read logic correctly detected the missing data and successfully reconstructed the original page contents on-the-fly using the remaining data disks and the XOR parity block.

### Test 4: Priority Enforcement (`pa4_test_priority.c`)
Forks an interactive, high-priority process (MLFQ Level 0) and a CPU-bound, low-priority process (MLFQ Level 3) that both trigger simultaneous swap activity while the scheduler is set to SSTF.
* **Observation:** When evaluating pending disk requests with identical seek distances, the disk scheduler consistently dispatched the Level 0 process's I/O requests before the Level 3 process, validating the PA2-to-PA4 priority integration.

---

## Files Modified

| File | Change |
|------|--------|
| `kernel/disksched.h` | New file — Constants, `struct disk_req`, `struct disk_stats`, extern declarations. |
| `kernel/disksched.c` | New file — Simulated disk BSS array, FCFS/SSTF dispatch queue, latency tracking. |
| `kernel/raid.h` | New file — RAID mode constants and subsystem prototypes. |
| `kernel/raid.c` | New file — RAID 0/1/5 logical-to-physical mapping, XOR parity computation. |
| `kernel/disk.h` | New file — `struct diskstats` defined for user-kernel sharing. |
| `kernel/swap.c` | Removed in-memory array; routed `swap_write`/`swap_read` to RAID layer. |
| `kernel/sysproc.c` | Implemented `sys_setdisksched`, `sys_setraidmode`, and `sys_getdiskstats`. |
| `kernel/syscall.c` | Registered the 3 new PA4 system calls. |
| `kernel/syscall.h` | Appended numbering for the 3 new PA4 system calls. |
| `kernel/defs.h` | Added initialization and subsystem function prototypes. |
| `kernel/main.c` | Inserted `disksched_init()` and `raid_init()` before `userinit()`. |
| `user/usys.pl` | Added stub entries for `setdisksched`, `setraidmode`, and `getdiskstats`. |
| `user/user.h` | Added syscall prototypes and `struct diskstats` forward declaration. |
| `Makefile` | Added `$K/disksched.o` and `$K/raid.o` to OBJS; added 4 test programs to UPROGS. |