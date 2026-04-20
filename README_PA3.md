# CS3523: Operating Systems II — PA3
**Name:** Ved Ambarkar  
**Roll Number:** CO24BTECH11024

---

## Overview

This assignment extends xv6's virtual memory subsystem with a complete page replacement system. Previously, when physical memory was exhausted, xv6 killed the offending process. This implementation instead evicts an existing page using the Clock algorithm, stores its contents in a swap area, and reuses the freed frame. When the evicted page is accessed again, it is transparently restored from swap. The implementation integrates with PA2's SC-MLFQ scheduler priorities to make eviction decisions and with PA1's per-process statistics infrastructure.

---

## Implemented Components

### 1. Frame Table (`kernel/kalloc.c`)

A global array of `NFRAMES = 128` entries tracks all physical frames currently allocated to user processes. Each entry stores the physical address, the owning process pointer, the virtual address mapped to that frame, and a reference bit used by the Clock algorithm.

`frame_alloc()` registers a newly mapped page in the table. Critically, newly allocated frames are given `ref_bit = 0` — this ensures they are immediately eligible for the scheduler-aware selection, which would otherwise be bypassed if frames were marked hot on allocation.

`frame_free()` removes an entry when a page is freed and decrements `resident_pages` on the owner directly without acquiring `p->lock`. This is intentional: `frame_free()` is called from `kfree()`, which is called from `freeproc()`, which already holds `p->lock`. Acquiring it again would deadlock.

`frame_free()` is hooked directly into `kfree()` so entries are automatically cleaned up when processes exit, preventing `frame_count` from drifting and preventing stale owner pointers from accumulating across process lifetimes.

### 2. Swap Space (`kernel/swap.c`)

A fixed-size in-memory array of `NSWAPSLOTS = 256` slots, each holding one evicted page (4096 bytes). Swap is not backed by disk — it lives in kernel BSS as permitted by the assignment specification. Total size is 256 × 4096 = 1MB.

`swap_alloc()` finds a free slot, `swap_free()` releases one, `swap_write()` copies a physical page into a slot, and `swap_read()` restores a page from a slot. All operations are protected by a dedicated spinlock.

`swap_free()` is also called from `uvmunmap()` whenever a PTE with `PTE_SWAP` set is encountered during address space shrinkage (`sbrk(-n)`). Without this, every shrink would permanently leak swap slots, eventually exhausting swap and crashing on subsequent allocations.

**PTE Encoding for Swapped Pages:** When a page is evicted, its PTE is written as `(slot << 12) | PTE_SWAP` with `PTE_V = 0`. Since the hardware ignores PTEs with `PTE_V = 0`, the upper bits freely encode the swap slot index. `PTE_SWAP` is defined as bit 1 and serves as a marker so the fault handler distinguishes swap faults from fresh faults.

### 3. Clock Algorithm + Scheduler-Aware Eviction (`kernel/vm.c` — `evict_one_page()`)

The eviction function runs in two phases:

**Phase 1 — Cold frame scan:** A linear scan over the entire frame table finds all frames with `ref_bit = 0` (naturally cold frames that have not been touched since the last eviction). Among these, the frame whose owner has the highest `mlfq_level` is selected as the victim. This is the scheduler-aware step: higher `mlfq_level` means the process is more CPU-bound and lower priority, so its pages are evicted first, preserving the working sets of interactive processes.

**Phase 2 — Fallback sweep:** If no cold frames exist (all ref_bits are 1), the entire frame table is swept, clearing all ref_bits to 0 (classic Clock behaviour). A second pass then selects the best victim by `mlfq_level` among all frames. This guarantees termination and maintains fairness.

On victim selection: page contents are written to swap, the owner's PTE is updated to the swap encoding while holding `owner->lock` (with explicit checks that the process is not ZOMBIE/UNUSED and that `pagetable != 0`), `sfence_vma()` flushes the TLB, stats are updated, and the physical frame is returned to the caller for reuse.

### 4. Page Fault Handler (`kernel/vm.c` — `vmfault()`)

The NFRAMES cap is the primary eviction trigger — eviction fires when `frame_count >= NFRAMES`, not when physical memory is exhausted. This makes eviction deterministic and testable without requiring genuine RAM pressure.

Three cases are handled:

**Swap fault:** PTE exists, `PTE_V = 0`, `PTE_SWAP` set. Slot decoded from PTE, frame obtained (evicting if needed), page restored via `swap_read()`, slot freed, PTE reinstalled as valid.

**Fresh fault:** No valid PTE. Frame obtained via `kalloc()` if below cap, or via `evict_one_page()` if at cap. Page zeroed and mapped.

**Already mapped:** `ismapped()` returns true, no action taken.

Stats (`page_faults`, `resident_pages`, `pages_swapped_in`) are incremented as bare assignments with no lock — `vmfault()` always runs in the faulting process's own trap context so no concurrent modification is possible.

### 5. `getvmstats` System Call (`kernel/sysproc.c`)

System call number 28. Takes a PID and a user-space pointer to `struct vmstats`. Scans the process table, copies the five stat fields via `copyout`, returns 0 on success or -1 if the PID is not found.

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

**ref_bit = 0 on allocation:** Freshly allocated frames are marked cold, not hot. Marking them hot (ref_bit = 1) would make them immune to the scheduler-aware selection on the very next eviction, causing the wrong process to lose pages. Setting ref_bit = 0 ensures the mlfq_level comparison runs over all frames immediately.

**NFRAMES cap as eviction trigger:** `kalloc()` returns 0 only at true physical exhaustion (never during testing with 128MB RAM). Using `frame_count >= NFRAMES` as the trigger gives a predictable, testable threshold independent of actual memory pressure.

**No lock in frame_free() stat update:** Called transitively from `freeproc()` which holds `p->lock`. Acquiring it again deadlocks. The decrement is safe without the lock in this context since the process is exiting and no other thread is concurrently modifying its stats.

**Swap slot cleanup in uvmunmap():** `sbrk(-n)` calls `uvmdealloc()` → `uvmunmap()`. Without checking for `PTE_SWAP` entries here, every shrink permanently leaks swap slots. This is the correct place to free them since it's the authoritative path for removing address space mappings.

**sfence_vma() after every PTE write:** Both clearing a valid PTE (eviction) and reinstalling one (swap restore) are followed by a TLB flush to prevent stale translations from causing silent data corruption or spurious faults.

**Locking order:** `frame_lock` is never held while acquiring `p->lock`. Phase 4 and 5 of eviction explicitly release `frame_lock` before touching the owner's lock.

---

## Test Results

Tested against the PA3 test suite (`pa3t`):

```
[1] Basic: 64 pages, no eviction
  [PASS] page_faults == n
  [PASS] no evictions yet
  [PASS] resident == n

[2] Eviction + data integrity: 178 pages
  [PASS] data intact after eviction
  [PASS] evictions happened
  [PASS] swap_out == evicted
  [PASS] swap_in > 0
  [PASS] resident never exceeds NFRAMES

[3] Swap slot reuse across cycles
  [PASS] data correct across 5 swap cycles

[4] getvmstats invalid PID
  [PASS] returns -1 for PID 99999

[5] Scheduler-aware eviction
  [PASS] cpu-bound evicted >= syscall-heavy

=== Results: 11 passed, 0 failed ===
```

**Test 1** confirms that below the NFRAMES cap, no evictions occur and resident page counts are exact.

**Test 2** confirms correct eviction triggering, swap write/restore correctness under load, and that resident pages never exceed the frame cap.

**Test 3** confirms swap slot reuse is correct across multiple allocation/free cycles — no slot leaks.

**Test 4** confirms the syscall correctly rejects invalid PIDs.

**Test 5** confirms the scheduler-aware eviction policy: the CPU-bound process (demoted to high `mlfq_level` by the SC-MLFQ scheduler) loses at least as many pages as the syscall-heavy interactive process.

---

## Files Modified

| File | Change |
|------|--------|
| `kernel/proc.h` | Added `struct vmstats`; added 5 VM stat fields to `struct proc` |
| `kernel/proc.c` | Initialized all new fields to 0 in `allocproc()` |
| `kernel/kalloc.c` | Added frame table (`NFRAMES=128`), `frame_alloc()`, `frame_free()`; hooked `frame_free()` into `kfree()` |
| `kernel/swap.c` | New file — swap space (`NSWAPSLOTS=256`), `swapinit`, `swap_alloc/free/read/write` |
| `kernel/vm.c` | Added `evict_one_page()` with Clock + scheduler-aware selection; rewrote `vmfault()` for swap fault detection and NFRAMES-based eviction trigger; added `swap_free()` call in `uvmunmap()` for PTE_SWAP entries |
| `kernel/syscall.h` | Added `SYS_getvmstats = 28` |
| `kernel/syscall.c` | Registered `sys_getvmstats` |
| `kernel/sysproc.c` | Implemented `sys_getvmstats()` |
| `kernel/defs.h` | Added all new prototypes, `NFRAMES`, `NSWAPSLOTS`, `PTE_SWAP`, frame table extern declarations |
| `kernel/main.c` | Added `swapinit()` call during boot |
| `user/user.h` | Added `struct vmstats`, `getvmstats()` declaration |
| `user/usys.pl` | Added `getvmstats` stub entry |
| `Makefile` | Added `kernel/swap.o` to OBJS; added test programs to UPROGS |
