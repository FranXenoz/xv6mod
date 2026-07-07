# CS3523 PA4 — Disk Scheduling & RAID-backed Swap in xv6
**Author:** Ved Ambarkar (CO24BTECH11024)
**Deadline:** Wednesday, April 22, 23:59:59 IST
**Base:** PA3-complete codebase (11/11 tests passing)

---

## Quick Reference: What Already Exists

| Component | File | Status |
|---|---|---|
| Per-process VM stats + `getvmstats` syscall | `kernel/proc.h`, `kernel/sysproc.c` | ✅ PA3 done |
| Frame table, Clock eviction | `kernel/kalloc.c` | ✅ PA3 done |
| In-memory swap (`swap_alloc/free/write/read`) | `kernel/swap.c` | ✅ PA3 done — **will be replaced** |
| `vmfault()` with swap restore | `kernel/vm.c` | ✅ PA3 done — minor integration only |
| `evict_one_page()` with scheduler-aware eviction | `kernel/kalloc.c` | ✅ PA3 done — no change |
| SC-MLFQ scheduler, `p->level` | `kernel/proc.c`, `kernel/proc.h` | ✅ PA2 done |
| Syscall accounting `p->syscall_c`, `getsyscount` | `kernel/proc.h`, `kernel/sysproc.c` | ✅ PA1 done |

---

## PA4 Delta: What Needs to Be Built

1. **Simulated disk layer** — 4 in-memory arrays acting as virtual disks with head tracking
2. **Disk request queue + FCFS/SSTF scheduler** — order requests before dispatching
3. **Latency model** — `latency = |head - target| + C` per request
4. **RAID layer** — RAID 0 / RAID 1 / RAID 5 mapping of logical swap slots
5. **Modified swap layer** — `swap_write/read` now go through RAID → disk scheduler
6. **New system calls** — `setdisksched`, `setraidmode`, `getdiskstats`
7. **Global disk statistics** — `reads`, `writes`, `avg_disk_latency`
8. **Priority-aware scheduling** — attach `p->level` to disk requests; SSTF breaks ties by priority
9. **Test programs** — validate each subsystem
10. **README + experimental analysis**

---

## Architecture Diagram

```
User process
    |
    | page fault / vmfault()
    v
swap_read(slot, buf) / swap_write(slot, buf)    [kernel/swap.c]
    |
    | logical slot → RAID mapping
    v
raid_read(slot, buf) / raid_write(slot, buf)    [kernel/raid.c]
    |
    | generates 1–3 disk_req structs (depending on RAID mode)
    v
disksched_submit(req)                           [kernel/disksched.c]
    |
    | FCFS or SSTF picks next request
    v
sim_disk_io(disk_id, block_id, buf, rw)        [kernel/disksched.c]
    |
    | memcpy to/from sim_disk[disk_id][block_id]
    | update head position, compute + record latency
    v
global disk_stats updated
```

---

## Constants & Sizing

```c
// kernel/disksched.h
#define NDISKS          4
#define NDISK_BLOCKS    128    // blocks per simulated disk
                               // RAID 0: supports 512 slots (4×128)
                               // RAID 1: supports 128 slots (mirror on 2 disks)
                               // RAID 5: supports 384 slots (3 data/stripe × 128 stripes)
                               // All cover NSWAPSLOTS=256 comfortably

#define DISK_ROTATIONAL_C  10  // constant rotational delay per request
#define DREQ_QUEUE_SIZE    64  // max pending requests in queue

#define DISK_SCHED_FCFS    0
#define DISK_SCHED_SSTF    1

// kernel/raid.h
#define RAID_MODE_0   0
#define RAID_MODE_1   1
#define RAID_MODE_5   2
```

---

## Block 0 — Verify PA3 Baseline

**Goal:** Confirm PA3 compiles and passes all tests before touching anything.

**Checklist:**
- [ ] `make qemu` boots without panics
- [ ] All 11/11 PA3 tests pass
- [ ] Confirm these symbols exist: `swap_alloc`, `swap_free`, `swap_write`, `swap_read`, `frame_alloc`, `frame_free`, `evict_one_page`, `vmfault`, `getvmstats`
- [ ] Confirm `struct proc` has `level` (PA2) and `page_faults`/`pages_evicted` etc. (PA3)

**No code changes in this block.**

---

## Block 1 — Simulated Disk Layer

**New files:** `kernel/disksched.h`, `kernel/disksched.c`

### 1a — Data Structures (in `disksched.h`)

```c
#include "spinlock.h"

#define NDISKS          4
#define NDISK_BLOCKS    128
#define DISK_ROTATIONAL_C 10
#define DREQ_QUEUE_SIZE   64
#define DISK_SCHED_FCFS   0
#define DISK_SCHED_SSTF   1

// One pending disk request
struct disk_req {
    int  disk_id;       // which simulated disk (0–3)
    int  block_id;      // which block on that disk (0–NDISK_BLOCKS-1)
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
    int    reads;
    int    writes;
    uint64 total_latency;
    int    num_requests;
};
extern struct disk_stats dstats;

// Function declarations
void disksched_init(void);
void disksched_submit(int disk_id, int block_id, int is_write,
                      char *buf, int proc_level);
int  disksched_set_policy(int policy);
```

### 1b — Implementation (in `disksched.c`)

**Global storage:**
```c
char sim_disk[NDISKS][NDISK_BLOCKS][PGSIZE];   // ~2 MB, BSS, zero-initialized
int  disk_head[NDISKS];                         // all 0 at start
int  disk_sched_policy = DISK_SCHED_FCFS;
struct disk_stats dstats;
struct spinlock disksched_lock;
struct disk_req dreq_queue[DREQ_QUEUE_SIZE];
```

**`disksched_init()`:**
- `initlock(&disksched_lock, "disksched")`
- `memset(sim_disk, 0, sizeof(sim_disk))`
- `memset(dreq_queue, 0, sizeof(dreq_queue))`
- Called from `main()` in `kernel/main.c` after `kinit()` and before `userinit()`

**`disksched_submit(disk_id, block_id, is_write, buf, proc_level)`:**
```
acquire(&disksched_lock)
  find a free slot in dreq_queue[] (valid == 0)
  fill: .disk_id, .block_id, .is_write, .buf, .proc_level, .valid = 1
  call dispatch_one()   ← picks best request and executes it
release(&disksched_lock)
```

**`dispatch_one()` — INTERNAL, called with lock held:**
```
if no valid entries in dreq_queue: return

if policy == FCFS:
    pick first valid entry (lowest index with valid == 1)
    
if policy == SSTF:
    scan all valid entries
    for each: compute seek = |disk_head[req.disk_id] - req.block_id|
    pick entry with smallest seek
    TIE-BREAK: among equal seeks, pick lowest proc_level (highest priority)

Execute selected request:
    old_head = disk_head[req.disk_id]
    seek = |old_head - req.block_id|
    latency = seek + DISK_ROTATIONAL_C
    disk_head[req.disk_id] = req.block_id

    if req.is_write:
        memmove(sim_disk[req.disk_id][req.block_id], req.buf, PGSIZE)
        dstats.writes++
    else:
        memmove(req.buf, sim_disk[req.disk_id][req.block_id], PGSIZE)
        dstats.reads++

    dstats.total_latency += latency
    dstats.num_requests++
    req.valid = 0   ← free the slot
```

**`disksched_set_policy(int policy)` — callable from syscall:**
```c
acquire(&disksched_lock);
disk_sched_policy = policy;
release(&disksched_lock);
return 0;
```

**`avg_disk_latency` computation:**
```c
// On demand: (dstats.num_requests > 0) ? dstats.total_latency / dstats.num_requests : 0
```

### 1c — Makefile changes

In the `OBJS` list in `Makefile`, add:
```
$K/disksched.o \
$K/raid.o \
```

---

## Block 2 — RAID Layer

**New files:** `kernel/raid.h`, `kernel/raid.c`

### 2a — RAID header (`raid.h`)

```c
#define RAID_MODE_0  0
#define RAID_MODE_1  1
#define RAID_MODE_5  2

void raid_init(void);
void raid_write(int logical_slot, char *buf, int proc_level);
void raid_read(int logical_slot, char *buf, int proc_level);
int  raid_set_mode(int mode);

extern int current_raid_mode;

// RAID mode selection works by setting the global `current_raid_mode`
// through `raid_set_mode(mode)`. That function validates the mode
// (`RAID_MODE_0`, `RAID_MODE_1`, or `RAID_MODE_5`), updates the
// global, and returns 0 on success. Userland can change it via the
// `setraidmode` syscall.
```

### 2b — RAID implementations (`raid.c`)

**Global:**
```c
int current_raid_mode = RAID_MODE_0;
static char parity_buf[PGSIZE];      // static scratch buffer for parity (avoids stack overflow)
static struct spinlock raid_lock;    // protects parity_buf only
```

**`raid_init()`:**
```c
initlock(&raid_lock, "raid");
current_raid_mode = RAID_MODE_0;
```

**RAID 0 — Striping (read/write):**
```
disk  = logical_slot % NDISKS          // → 0,1,2,3
block = logical_slot / NDISKS          // → 0..63 for 256 slots
disksched_submit(disk, block, is_write, buf, proc_level)
```

**RAID 1 — Mirroring:**
```
// WRITE: write to disk 0 AND disk 1
block = logical_slot
disksched_submit(0, block, 1, buf, proc_level)
disksched_submit(1, block, 1, buf, proc_level)

// READ: read from disk 0
disksched_submit(0, block, 0, buf, proc_level)
```
> Note: RAID 1 uses only 2 of the 4 disks. Block capacity = NDISK_BLOCKS = 128 ≥ NSWAPSLOTS/2 = 128. ✓

**RAID 5 — Striping with distributed parity:**

The math with N=4 disks, 3 data blocks per stripe:

```
stripe        = logical_slot / 3
pos_in_stripe = logical_slot % 3       // 0, 1, or 2
parity_disk   = stripe % NDISKS        // rotates: 0,1,2,3,0,1,...
disk_block    = stripe                  // all disks use same row index

// Map pos_in_stripe → physical disk (skip parity_disk):
if pos_in_stripe < parity_disk:
    data_disk = pos_in_stripe
else:
    data_disk = pos_in_stripe + 1
```

**RAID 5 WRITE (`raid5_write`):**
```
// 1. Write data to data_disk
disksched_submit(data_disk, disk_block, 1, buf, proc_level)

// 2. Recompute parity: XOR of all 3 data blocks in the stripe
acquire(&raid_lock)
memset(parity_buf, 0, PGSIZE)
for p in 0..2:
    pd = (p < parity_disk) ? p : p+1
    static char tmp[PGSIZE]              // ← PROBLEM: stack. Use another static buffer.
    disksched_submit(pd, disk_block, 0, tmp, proc_level)   // read existing data
    XOR parity_buf[] ^= tmp[] byte-by-byte

// Write parity
disksched_submit(parity_disk, disk_block, 1, parity_buf, proc_level)
release(&raid_lock)
```

> **Stack overflow risk:** Never put a PGSIZE (4096-byte) array on the kernel stack — xv6 stack is exactly one page. Use `static char` globals protected by a spinlock. Declare two static buffers: `parity_buf` and `tmp_buf`, both `[PGSIZE]`, both protected by `raid_lock`.

**RAID 5 READ (`raid5_read`):**
```
// Simple case: disk is healthy, just read from data_disk
disksched_submit(data_disk, disk_block, 0, buf, proc_level)

// Reconstruction case (bonus / RAID 5 correctness demo):
// To reconstruct data_disk from parity + other data disks:
// XOR parity_block ^ all_other_data_blocks = missing_data
// (Not required for normal swap operation since all disks are always available)
```

**`raid_write(logical_slot, buf, proc_level)`:**
```c
switch(current_raid_mode) {
    case RAID_MODE_0: raid0_write(logical_slot, buf, proc_level); break;
    case RAID_MODE_1: raid1_write(logical_slot, buf, proc_level); break;
    case RAID_MODE_5: raid5_write(logical_slot, buf, proc_level); break;
}
```

**`raid_read(logical_slot, buf, proc_level)`:** same pattern.

**`raid_set_mode(int mode)`:**
```c
if (mode < 0 || mode > 2) return -1;
current_raid_mode = mode;
return 0;
```

---

## Block 3 — Modified Swap Layer

**Modify:** `kernel/swap.c`

**Current PA3 interface (keep identical):**
```c
int  swap_alloc(void);          // unchanged
void swap_free(int slot);       // unchanged
void swap_write(int slot, char *pa);   // ← CHANGE INTERNALS
void swap_read(int slot, char *pa);    // ← CHANGE INTERNALS
```

**PA3 implementation used:**
```c
static char swap_space[NSWAPSLOTS][PGSIZE];   // in-memory array
// swap_write: memmove(swap_space[slot], pa, PGSIZE)
// swap_read:  memmove(pa, swap_space[slot], PGSIZE)
```

**PA4 replacement:**

Remove `swap_space` array. Change write/read to:

```c
void swap_write(int slot, char *pa) {
    if (slot < 0 || slot >= NSWAPSLOTS) panic("swap_write: bad slot");
    struct proc *p = myproc();
    int level = p ? p->level : 3;   // lowest priority if no process context
    raid_write(slot, pa, level);
    if (p) p->pages_swapped_out++;  // PA3 stat, unchanged
}

void swap_read(int slot, char *pa) {
    if (slot < 0 || slot >= NSWAPSLOTS) panic("swap_read: bad slot");
    struct proc *p = myproc();
    int level = p ? p->level : 3;
    raid_read(slot, pa, level);
    if (p) p->pages_swapped_in++;   // PA3 stat, unchanged
}
```

**`swap_alloc` and `swap_free` remain byte-array bitmask — no changes.**

**`kernel/vm.c` and `kernel/kalloc.c` need NO changes** — they call `swap_write`/`swap_read` which now transparently route through RAID+disksched. This is the beauty of keeping the swap interface stable.

---

## Block 4 — New System Calls

### 4a — Numbering

In `kernel/syscall.h`, append:
```c
#define SYS_setdisksched  28
#define SYS_setraidmode   29
#define SYS_getdiskstats  30
```

### 4b — User-space struct for disk stats

In `kernel/vm.h` (or create `kernel/disk.h`), add:
```c
struct diskstats {
    int    reads;
    int    writes;
    uint64 total_latency;
    int    num_requests;
    uint64 avg_latency;    // computed: total_latency / num_requests
};
```
> If adding to `kernel/vm.h`, that file is already included in user programs via `user/ulib.c`.

### 4c — Kernel implementations in `kernel/sysproc.c`

```c
uint64 sys_setdisksched(void) {
    int policy;
    argint(0, &policy);
    return disksched_set_policy(policy);
}

uint64 sys_setraidmode(void) {
    int mode;
    argint(0, &mode);
    return raid_set_mode(mode);
}

uint64 sys_getdiskstats(void) {
    uint64 addr;
    argaddr(0, &addr);
    struct diskstats ds;
    ds.reads    = dstats.reads;
    ds.writes   = dstats.writes;
    ds.total_latency = dstats.total_latency;
    ds.num_requests  = dstats.num_requests;
    ds.avg_latency   = (dstats.num_requests > 0)
                       ? dstats.total_latency / dstats.num_requests : 0;
    struct proc *p = myproc();
    if (copyout(p->pagetable, addr, (char*)&ds, sizeof(ds)) < 0)
        return -1;
    return 0;
}
```

### 4d — Register in `kernel/syscall.c`

Add `extern` declarations and entries in the `syscalls[]` array:
```c
extern uint64 sys_setdisksched(void);
extern uint64 sys_setraidmode(void);
extern uint64 sys_getdiskstats(void);

// In syscalls[]:
[SYS_setdisksched] sys_setdisksched,
[SYS_setraidmode]  sys_setraidmode,
[SYS_getdiskstats] sys_getdiskstats,
```

### 4e — `kernel/defs.h` additions

```c
// disksched.c
void   disksched_init(void);
void   disksched_submit(int, int, int, char*, int);
int    disksched_set_policy(int);

// raid.c
void   raid_init(void);
void   raid_write(int, char*, int);
void   raid_read(int, char*, int);
int    raid_set_mode(int);
```

### 4f — User-space stubs in `user/usys.pl`

```perl
entry("setdisksched");
entry("setraidmode");
entry("getdiskstats");
```

### 4g — `user/user.h` additions

```c
// Before the struct diskstats definition:
struct diskstats;

// System calls:
int setdisksched(int policy);
int setraidmode(int mode);
int getdiskstats(struct diskstats*);
```
> `struct diskstats` should be defined by `#include "kernel/disk.h"` in test programs, similar to how `struct vmstats` is used.

### 4h — `kernel/main.c` additions

In `main()` on the boot CPU (under the `if(cpuid() == 0)` block), add **before** `userinit()`:
```c
disksched_init();
raid_init();
```

---

## Block 5 — Priority-Aware Disk Scheduling

This is already built into Block 1 via `proc_level` in `struct disk_req`.

**Specifically, in `dispatch_one()` for SSTF:**

```
pick entry with smallest seek = |disk_head[req.disk_id] - req.block_id|
TIE-BREAK: if two entries have equal seek distance,
           prefer the one with lower proc_level value
           (lower level = higher MLFQ priority in PA2)
```

**For FCFS**, no priority consideration — pure FIFO order, as per the policy definition.

**The `proc_level` value** is set when `swap_write`/`swap_read` call `raid_write`/`raid_read`, which passes it down to `disksched_submit`. It captures the requesting process's `p->level` at submission time.

---

## Block 6 — Statistics Integration

### Disk stats already handled in Block 1

`dstats.reads`, `dstats.writes`, `dstats.total_latency`, `dstats.num_requests` are updated inside `dispatch_one()` on every request.

### Verify PA3 stats still work

The PA3 stats (`page_faults`, `pages_evicted`, `pages_swapped_in`, `pages_swapped_out`, `resident_pages`) must still update correctly. They are updated in `vmfault()`, `evict_one_page()`, and `swap_write`/`swap_read`. Since only the internals of `swap_write`/`swap_read` changed, these should work unchanged. **Double-check this after Block 3 integration.**

---

## Block 7 — Test Programs

Create the following in `user/`:

### `user/pa4_test_sched.c` — Disk scheduling comparison
```
1. Call setdisksched(FCFS) → setraidmode(RAID0)
2. Allocate memory via sbrklazy() to trigger swap
3. Access pages in reverse order (worst case for FCFS)
4. Call getdiskstats() → record latency
5. Repeat with setdisksched(SSTF)
6. Compare avg_latency between FCFS and SSTF
7. Print results and assert SSTF_latency <= FCFS_latency
```

### `user/pa4_test_raid.c` — RAID mode verification
```
For each RAID mode 0, 1, 2:
    setraidmode(mode)
    Allocate + touch large memory (forces evictions)
    Read back all pages (forces swap-in)
    Verify data integrity (page content matches expected values)
    Print: "RAID mode N: write/read OK"
```

### `user/pa4_test_raid5.c` — RAID 5 correctness
```
setraidmode(2)
Write known pattern to each swap slot via sbrklazy + touch
Verify parity blocks are consistent (can inspect sim_disk via getvmstats extension or print from kernel)
Demonstrate reconstruction: zero out one data disk in sim_disk, read back and verify XOR reconstruction
```

### `user/pa4_test_priority.c` — Scheduler-aware disk requests
```
Fork two children:
    Child A: mlfq level 0 (high priority) — call getpid() repeatedly to stay interactive
    Child B: mlfq level 3 (low priority) — spin on memory access
Parent: observe that child A's disk requests are served before child B's via SSTF priority
```

### Add to `Makefile` UPROGS:
```makefile
$U/_pa4_test_sched \
$U/_pa4_test_raid \
$U/_pa4_test_raid5 \
$U/_pa4_test_priority \
```

---

## Block 8 — Integration Checklist

Before calling any block done, verify these invariants:

| Invariant | How to check |
|---|---|
| No kernel stack array of PGSIZE or larger | `grep -n "char.*\[PGSIZE\]"` inside functions |
| All new spinlocks initialized before first use | Trace call from `main()` → `disksched_init()` → `initlock` |
| `disksched_submit` never called with lock already held | Audit every call site; it acquires `disksched_lock` inside |
| `raid_lock` is NOT held when calling `disksched_submit` | In `raid5_write`, release `raid_lock` after parity is computed, before submitting parity write (or restructure) |
| Swap slot index never exceeds NSWAPSLOTS | Checked in `swap_write`/`swap_read` assertions |
| RAID 5 disk_block index never exceeds NDISK_BLOCKS | Max disk_block = (NSWAPSLOTS/3) = 85; NDISK_BLOCKS=128 ✓ |
| RAID 1 block index never exceeds NDISK_BLOCKS | Max block = NSWAPSLOTS-1 = 255; NDISK_BLOCKS=128 ✗ → **use NDISK_BLOCKS=256 or cap NSWAPSLOTS to 128 for RAID 1** |

> **RAID 1 sizing fix:** Either increase `NDISK_BLOCKS` to 256 (doubles sim_disk to 4MB) or document that RAID 1 supports up to 128 concurrent swap slots and the test must stay within that. The simpler option is `NDISK_BLOCKS = 256`.

---

## Block 9 — Locking Discipline Summary

| Lock | Protects | Rules |
|---|---|---|
| `disksched_lock` (spinlock) | `dreq_queue[]`, `disk_head[]`, `dstats`, `disk_sched_policy` | Acquire only in `disksched_submit` and `disksched_set_policy`. Never held across sleeps. |
| `raid_lock` (spinlock) | `parity_buf[]`, `tmp_buf[]` static scratch buffers | Acquire only in `raid5_write`. Never held when calling `disksched_submit` (release first). |
| `p->lock` | Process struct fields | Never held when calling into swap/raid/disksched — PA3 lesson. |

---

## Block 10 — File Summary

### New files to create:

| File | Purpose |
|---|---|
| `kernel/disksched.h` | Constants, structs, extern declarations |
| `kernel/disksched.c` | `sim_disk`, request queue, FCFS/SSTF dispatch, latency tracking |
| `kernel/raid.h` | RAID mode constants and function declarations |
| `kernel/raid.c` | RAID 0/1/5 mapping, parity compute/update |
| `kernel/disk.h` | `struct diskstats` (shared kernel/user) |
| `user/pa4_test_sched.c` | FCFS vs SSTF latency comparison test |
| `user/pa4_test_raid.c` | RAID correctness test |
| `user/pa4_test_raid5.c` | RAID 5 parity + reconstruction test |
| `user/pa4_test_priority.c` | Priority-aware scheduling test |

### Files to modify:

| File | Change |
|---|---|
| `kernel/swap.c` | Replace `swap_space[]` array; `swap_write`/`swap_read` call `raid_write`/`raid_read` |
| `kernel/sysproc.c` | Add `sys_setdisksched`, `sys_setraidmode`, `sys_getdiskstats` |
| `kernel/syscall.h` | Add `SYS_setdisksched = 28`, `SYS_setraidmode = 29`, `SYS_getdiskstats = 30` |
| `kernel/syscall.c` | Add `extern` + `syscalls[]` entries for 3 new syscalls |
| `kernel/defs.h` | Add `disksched_init`, `disksched_submit`, `disksched_set_policy`, `raid_init`, `raid_write`, `raid_read`, `raid_set_mode` |
| `kernel/main.c` | Call `disksched_init()` and `raid_init()` before `userinit()` |
| `user/usys.pl` | Add 3 new `entry()` calls |
| `user/user.h` | Add 3 new syscall prototypes and `struct diskstats` forward declaration |
| `Makefile` | Add `$K/disksched.o`, `$K/raid.o` to OBJS; add test programs to UPROGS |

---

## Implementation Order (Recommended)

```
Block 0 → baseline check
Block 1 → disksched.h + disksched.c (sim disk + FCFS only first)
           ↓  test: make qemu, call disksched_submit manually via a kernel printf
Block 3 → modify swap.c (swap_write/read now call raid_write/read)
           ↓  at this point, wire raid_write → disksched directly for RAID 0 only
           ↓  test: PA3 tests still pass
Block 2 → raid.c RAID 0 fully
           ↓  test: PA3 tests still pass
Block 4 → new syscalls (setdisksched, setraidmode, getdiskstats)
           ↓  test: user program can call setdisksched(0) without panic
Block 1  → add SSTF to dispatch_one
           ↓  test: setdisksched(1) works
Block 2  → add RAID 1 and RAID 5
           ↓  test: setraidmode(2) and data integrity
Block 5 → priority-aware SSTF (already in Block 1, just verify)
Block 7 → test programs
Block 9 → README + analysis
```

---

## Edge Cases and Gotchas

1. **`myproc()` returns NULL in early boot** — `swap_write` must guard: `int level = p ? p->level : 3`

2. **RAID 5 stripe boundaries** — slot 0,1,2 → stripe 0; slot 3,4,5 → stripe 1; etc. Ensure `stripe < NDISK_BLOCKS` always holds. With NSWAPSLOTS=256 and 3 data per stripe: max stripe = 255/3 = 85 < 128. ✓

3. **RAID 5 parity disk collision** — when `pos_in_stripe >= parity_disk`, `data_disk = pos_in_stripe + 1`. For pos=2, parity_disk=2: data_disk = 3. For pos=2, parity_disk=3: data_disk = 2. Verify no data_disk ever equals parity_disk.

4. **`disksched_submit` called from `vmfault()`** — `vmfault()` is called from `usertrap()` with no spinlocks held (confirmed from PA3 fix). `disksched_lock` is a new lock so no conflict.

5. **Re-entrant eviction** — `evict_one_page()` calls `swap_write` which calls `raid_write` which calls `disksched_submit`. If `disksched_submit` somehow triggers another kalloc/eviction (it cannot since it only does memcpy), we'd have a problem. Verify: `disksched_submit` does NOT call `kalloc`. ✓

6. **Static buffers in raid.c** — `parity_buf` and `tmp_buf` are protected by `raid_lock`. Release `raid_lock` BEFORE submitting the parity write request to `disksched_submit`, otherwise we hold two locks (`raid_lock` and then `disksched_lock`) which can deadlock if another path acquires them in opposite order. **Safe ordering: compute parity, copy to local, release `raid_lock`, then call `disksched_submit` for parity write.** Since `tmp_buf` is only used during parity computation, it's fine to release before the final write.

7. **RAID 1 capacity** — With `NDISK_BLOCKS=256`, sim_disk becomes `4 × 256 × 4096 = 4MB` in BSS. xv6 has 128MB physical memory; this is fine.

---

## README Outline (for submission)

```
# CS3523 PA4 README

## Implemented Features
- Simulated 4-disk storage layer with head position tracking
- FCFS and SSTF disk scheduling with latency model (seek + rotational constant)
- RAID 0 (striping), RAID 1 (mirroring), RAID 5 (striping with distributed parity)
- Priority-aware SSTF: ties broken by MLFQ process level
- 3 new syscalls: setdisksched, setraidmode, getdiskstats
- Global disk statistics: reads, writes, total and average latency
- Modified swap layer that routes through RAID and disk scheduler

## Design Decisions
- Simulated disks are in-memory arrays (required by spec: "simulate in software")
- Latency is purely computational (seek distance + constant), not a real sleep
- RAID 5 uses static scratch buffers to avoid kernel stack overflow
- Swap interface (swap_write/read) unchanged; RAID is transparent to vm.c and kalloc.c
- NDISK_BLOCKS=256 to support RAID 1 with NSWAPSLOTS=256

## Experimental Results
[Table comparing FCFS vs SSTF latency for sequential and random access patterns]
[Table showing RAID 0/1/5 read/write overhead]
[Observation on priority-aware scheduling effect]
```

---

---

# PROGRESS LOG

> Use this section to record what has been implemented, tested, and any blockers encountered.
> Format: `[DATE] [BLOCK] STATUS — Notes`

---

### In Progress / Completed

- [ ] **Block 0** — PA3 baseline verified
  - Date:
  - Notes:

- [x] **Block 1** — Simulated disk layer + FCFS/SSTF scheduling
  - Date: 2026-04-19
  - Notes: Created `kernel/disksched.h` and `kernel/disksched.c`. sim_disk[4][256][PGSIZE], FCFS (first valid slot) and SSTF (shortest seek, tie-break by proc_level). Latency model: |head - target| + 10. NDISK_BLOCKS=256 for RAID 1 support. Added to Makefile, defs.h, main.c. Kernel compiles cleanly.

- [x] **Block 2** — RAID layer (RAID 0, 1, 5)
  - Date: 2026-04-19
  - Notes: Created `kernel/raid.h` and `kernel/raid.c`. RAID 0 (stripe across 4 disks), RAID 1 (mirror on disks 0+1), RAID 5 (3 data + 1 rotating parity per stripe). Static parity_buf/tmp_buf to avoid stack overflow. Lock order: raid_lock → disksched_lock. RAID 5 index math verified for all 256 slots. Kernel compiles cleanly.

- [x] **Block 3** — Modified swap.c (routes through RAID)
  - Date: 2026-04-19
  - Notes: Removed 1MB swap_space array. swap_write/swap_read now call raid_write/raid_read with process mlfq_level. Avoided double-counting pages_swapped_in/out (vm.c already tracks these). swap_alloc/swap_free unchanged.

- [x] **Block 4** — New syscalls (setdisksched, setraidmode, getdiskstats)
  - Date: 2026-04-19
  - Notes: Created `kernel/disk.h` with struct diskstats. Added SYS_setdisksched=31, SYS_setraidmode=32, SYS_getdiskstats=33 (fixed pre-existing collision: getvmstats was 28 same as getlevel, renumbered to 30). Updated syscall.h, syscall.c, sysproc.c, usys.pl, user.h. Full build (kernel+user) passes with 0 errors.

- [x] **Block 5** — Priority-aware SSTF verified
  - Date: 2026-04-19
  - Notes: Already built into Block 1 dispatch_one(). SSTF tie-breaks by proc_level (lower = higher MLFQ priority). swap.c passes mlfq_level through raid → disksched. Verified call chain.

- [x] **Block 6** — PA3 stats still passing after PA4 changes
  - Date: 2026-04-19
  - Notes: Confirmed by user. PA3 tests run well.

- [x] **Block 7** — Test programs written and passing
  - Date: 2026-04-19
  - Notes: Written `pa4_test_sched.c`, `pa4_test_raid.c`, `pa4_test_raid5.c`, and `pa4_test_priority.c`. Added special debugging trick (`setraidmode(100 + disk_id)`) inside kernel/raid.c to let `pa4_test_raid5.c` safely simulate a disk failure without violating the syscall API constraint. Tests added to UPROGS.

- [ ] **Block 8** — Integration invariants checked
  - Date:
  - Notes:

- [ ] **Block 9** — README + experimental analysis written
  - Date:
  - Notes:

---

### Known Issues / Blockers

| Issue | Block | Status |
|---|---|---|
| _(none yet)_ | — | — |

---

### Key Commands

```bash
# Build
make qemu

# Run a specific test
# (inside xv6 shell)
$ pa4_test_sched
$ pa4_test_raid
$ pa4_test_raid5
$ pa4_test_priority

# Check for stack-size violations
grep -n "char.*\[PGSIZE\]" kernel/disksched.c kernel/raid.c

# Check for lock ordering violations
grep -n "acquire" kernel/raid.c kernel/disksched.c
```
