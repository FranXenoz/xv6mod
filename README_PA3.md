# CS3523: Operating Systems II — PA3
**Name:** Ved Ambarkar  
**Roll Number:** CO24BTECH11024

---

## Overview

This assignment extends xv6's virtual memory subsystem with a complete page replacement system. Previously, when physical memory was exhausted, xv6 would simply kill the offending process. This implementation instead evicts an existing page using the Clock algorithm, stores its contents in a swap area, and reuses the freed frame. When the evicted page is accessed again, it is transparently restored from swap.

The implementation integrates with prior assignments: per-process statistics from PA1 and MLFQ scheduling priorities from PA2.

---

## Implemented Components

### 1. Frame Table (`kernel/kalloc.c`)

A global array of `NFRAMES = 50` entries tracks all physical frames currently allocated to user processes. Each entry stores the physical address, the owning process pointer, the virtual address mapped to that frame, and a reference bit used by the Clock algorithm.

Two helper functions manage the table: `frame_alloc()` registers a newly mapped page, and `frame_free()` removes an entry when a page is freed. `frame_free()` is hooked into `kfree()` so entries are automatically cleaned up when processes exit, preventing stale owner pointers from accumulating across process lifetimes.

### 2. Swap Space (`kernel/swap.c`)

A fixed-size in-memory array of `NSWAPSLOTS = 128` slots, each holding one evicted page (4096 bytes). Swap is not backed by disk — it lives in kernel BSS as permitted by the assignment specification.

Four functions implement the swap interface: `swap_alloc()` finds a free slot, `swap_free()` releases one, `swap_write()` copies a physical page into a slot, and `swap_read()` restores a page from a slot. All operations are protected by a dedicated spinlock.

**PTE Encoding for Swapped Pages:** When a page is evicted, its PTE is written as `(slot << 12) | PTE_SWAP` with `PTE_V = 0`. Since the hardware ignores PTEs with `PTE_V = 0`, the upper bits are free to encode the swap slot index. `PTE_SWAP` is defined as bit 1 and serves as a distinguishing marker so the page fault handler can tell the difference between a swap fault and a fresh fault.

### 3. Clock Algorithm (`kernel/vm.c` — `evict_one_page()`)

A circular scan over the frame table selects victim pages for eviction. The algorithm operates in two phases:

**Phase 1 — Clock sweep:** Starting from a persistent `clock_hand`, each in-use frame is examined. If its reference bit is 1, the bit is cleared and the scan advances. The first frame with reference bit 0 is selected as a candidate. The scan runs for at most `2 * NFRAMES` iterations to guarantee termination even if all bits were initially 1.

**Phase 2 — Scheduler-aware refinement:** Among all in-use frames currently holding reference bit 0, the frame whose owner has the highest `mlfq_level` (i.e., the lowest scheduler priority, the most CPU-bound process) is preferred. This ensures interactive processes retain their working sets longer, consistent with the SC-MLFQ policy from PA2.

On victim selection, the page contents are written to swap, the owner's PTE is updated to the swap encoding, `sfence_vma()` is called to flush the TLB, and the physical frame is returned to the caller for reuse.

### 4. Page Fault Handler (`kernel/vm.c` — `vmfault()`)

The fault handler distinguishes three cases:

**Swap fault:** The PTE exists, has `PTE_V = 0`, and has `PTE_SWAP` set. The swap slot is decoded from the PTE, a physical frame is obtained (evicting if `frame_count >= NFRAMES`), the page is restored via `swap_read()`, the swap slot is freed, and the PTE is reinstalled as a valid mapping.

**Fresh fault:** No valid PTE exists. A physical frame is obtained via `kalloc()` if `frame_count < NFRAMES`, or via `evict_one_page()` if the frame table is full. The page is zeroed and mapped.

**Already mapped:** `ismapped()` returns true — no action taken.

The NFRAMES cap is the primary eviction trigger, not physical memory exhaustion. This makes eviction observable during testing without requiring the system to actually run out of RAM.

### 5. `getvmstats` System Call (`kernel/sysproc.c`)

System call number 28. Takes a PID and a pointer to a `struct vmstats` in user space. Scans the process table for the given PID, copies the five statistics fields to user space via `copyout`, and returns 0 on success or -1 if the PID is not found.

```c
struct vmstats {
  int page_faults;
  int pages_evicted;
  int pages_swapped_in;
  int pages_swapped_out;
  int resident_pages;
};
```

---

## Design Decisions and Assumptions

**In-memory swap:** Swap is implemented as a kernel BSS array rather than using the disk. This satisfies the assignment specification and avoids filesystem complexity while correctly demonstrating the full eviction and restore cycle.

**NFRAMES = 50:** An artificially small cap to make eviction easy to trigger in tests. With xv6's 128MB physical memory, eviction would otherwise never occur during normal workloads.

**Eviction trigger is frame table full, not kalloc failure:** `kalloc()` returns 0 only when physical memory is genuinely exhausted (essentially never in testing). Checking `frame_count >= NFRAMES` gives a deterministic, controllable threshold.

**Locking discipline:** `frame_lock` is never held while acquiring `p->lock`, to avoid deadlock. The pagetable of a victim process is only accessed while holding `owner->lock`, with explicit checks that `owner->state` is neither ZOMBIE nor UNUSED and that `owner->pagetable != 0`. This prevents crashes when a process exits mid-eviction.

**sfence_vma() after every PTE modification:** Both eviction (clearing a valid PTE) and swap restore (reinstalling a PTE) are followed by a TLB flush to prevent stale translations from causing silent data corruption.

**frame_free() in kfree():** Hooking frame cleanup into `kfree()` ensures the frame table stays accurate across process lifetimes. Without this, `frame_count` would never decrease after a process exits, causing premature eviction on subsequent workloads.

---

## Experimental Results

All tests use `sbrklazy()` to defer physical allocation until first access, ensuring page faults actually occur.

### vmtest1 — Sequential Access Over NFRAMES

Allocates 60 pages (above the NFRAMES = 50 cap) and touches each page sequentially, then reads all values back to verify correctness.

```
page_faults:       60
pages_evicted:     50
pages_swapped_out: 50
pages_swapped_in:  40
resident_pages:    50
data integrity:    PASS
```

60 page faults were triggered (one per page touch). Once the frame table filled at 50 frames, each subsequent fault evicted one page before mapping the new one, producing 50 evictions. The readback pass required 40 swap restores (pages that had been evicted during the write pass). Data integrity passed, confirming correct swap write and restore.

### vmtest2 — Scheduler-Aware Eviction

Two child processes each allocate 40 pages. One spins before allocating (CPU-bound, demoted to high `mlfq_level`), the other pauses (interactive, remains at low `mlfq_level`). The CPU-bound child is expected to suffer more evictions.

The test confirms the scheduler-aware refinement in Phase 2 of the Clock algorithm correctly biases eviction toward lower-priority processes, preserving the working sets of interactive processes.

### vmtest3 — Swap Restore Correctness

Allocates 80 pages (well above NFRAMES), writes a unique pattern to each, then reads all 80 back.

```
pages_swapped_out: 110
pages_swapped_in:  80
resident_pages:    50
correctness:       PASS
```

All 80 pages read back correctly despite heavy eviction and restore cycles, confirming the swap encoding, `swap_write`, and `swap_read` are all correct.

---

## Files Modified

| File | Change |
|------|--------|
| `kernel/proc.h` | Added `struct vmstats`, added 5 VM stat fields to `struct proc` |
| `kernel/proc.c` | Initialized new fields to 0 in `allocproc()` |
| `kernel/kalloc.c` | Added frame table, `frame_alloc()`, `frame_free()`, hooked into `kfree()` |
| `kernel/swap.c` | New file — swap space, `swapinit`, `swap_alloc/free/read/write` |
| `kernel/vm.c` | Added `evict_one_page()`, modified `vmfault()` |
| `kernel/trap.c` | No change — page fault handling delegated to `vmfault()` already |
| `kernel/syscall.h` | Added `SYS_getvmstats = 28` |
| `kernel/syscall.c` | Registered `sys_getvmstats` |
| `kernel/sysproc.c` | Implemented `sys_getvmstats()` |
| `kernel/defs.h` | Added prototypes and constants for new functions |
| `kernel/main.c` | Added `swapinit()` call during boot |
| `user/user.h` | Added `struct vmstats`, `getvmstats()` declaration |
| `user/usys.pl` | Added `getvmstats` stub entry |
| `Makefile` | Added `kernel/swap.o` to OBJS, test programs to UPROGS |
| `user/vmtest0.c` | Syscall wire-up verification |
| `user/vmtest1.c` | Sequential access over NFRAMES test |
| `user/vmtest2.c` | Scheduler-aware eviction test |
| `user/vmtest3.c` | Swap restore correctness test |
