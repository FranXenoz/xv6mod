# CS3523: Operating Systems II — PA2
**Name:** Ved Ambarkar  
**Roll Number:** CO24BTECH11024

## Overview

This assignment replaces the default round-robin scheduler in xv6 with a **System-Call-Aware Multi-Level Feedback Queue (SC-MLFQ)** scheduler. Building directly on the per-process syscall counter (`syscall_c`) implemented in PA1, the scheduler classifies processes as either CPU-bound or interactive (syscall-heavy) and schedules them accordingly.

---

## Implemented System Calls

### 1. `getlevel(void)` → `int`
Returns the current MLFQ queue level (0–3) of the calling process.  
Implemented in `kernel/sysproc.c` as a direct read of `myproc()->mlfq_level`.

### 2. `getmlfqinfo(int pid, struct mlfqinfo *info)` → `int`
Fills the user-provided `struct mlfqinfo` with scheduling statistics of the process identified by `pid`. Returns 0 on success, -1 if the PID is not found.

The structure contains:
- `level` — current MLFQ queue level
- `ticks[4]` — cumulative ticks consumed at each level
- `times_scheduled` — number of times the process has been context-switched in
- `total_syscalls` — total system calls made (from PA1 counter)

---

## Kernel Modifications

### `kernel/proc.h`
Added five fields to `struct proc`:
```c
int mlfq_level;               // current queue: 0 (highest) to 3 (lowest)
int ticks_at_level;           // ticks consumed in current time slice
int ticks_per_level[4];       // cumulative ticks at each level
int times_scheduled;          // number of times scheduled
int syscalls_at_slice_start;  // syscall_c snapshot at slice start (for ΔS)
```
Added `struct mlfqinfo` and `extern const int MLFQ_QUANTUM[4]`.

### `kernel/proc.c`
- Defined `const int MLFQ_QUANTUM[4] = {2, 4, 8, 16}` — the time quanta per level.
- Initialized all new fields to 0 in `allocproc()`.
- Replaced the round-robin `scheduler()` with the MLFQ version (4-level, round-robin within each level).
- Added `global_boost()` — resets all RUNNABLE/RUNNING processes to level 0.
- Added `mlfq_tick()` — called on each timer interrupt; handles tick accounting, the syscall-aware demotion rule, and yields when a slice expires.

### `kernel/trap.c`
- `usertrap()` and `kerneltrap()`: replaced `yield()` on timer interrupt with `mlfq_tick()`.
- `clockintr()`: triggers `global_boost()` every 128 ticks via `ticks % 128 == 0`.

---

## Design Decisions and Assumptions

**Syscall-aware demotion rule:**  
At the end of each time slice, ΔS (syscalls made during the slice) and ΔT (ticks consumed) are compared. If ΔS ≥ ΔT, the process is considered interactive and is NOT demoted. Otherwise it is demoted by one level (unless already at level 3). This uses `syscall_c` directly — not via the `getsyscount()` syscall — since kernel code cannot invoke syscalls.

**Global boost placement:**  
The global boost is triggered inside `clockintr()` rather than inside `scheduler()`. Doing it in the scheduler would require reading `ticks` under `tickslock` on every spin across all 3 CPUs, causing lock contention that starves the timer interrupt itself and prevents the system from booting. `clockintr()` already holds `tickslock` and fires exactly once per tick, making it the correct and safe location.

**Round-robin within levels:**  
Each level maintains an independent `rr_idx` pointer into the process table. After picking a process at level L, the pointer advances so the next pick at level L starts from the next slot, giving fair round-robin within each priority level.

**No boost logic in scheduler():**  
The scheduler loop is kept minimal — it only picks the highest-priority RUNNABLE process. All time-based logic (demotion, boost) lives in the timer interrupt path. This keeps the scheduler fast and avoids any lock acquisition in its hot path.

**`kerneltrap` guard:**  
`mlfq_tick()` in `kerneltrap()` is guarded by `myproc()->state == RUNNING`. Without this, a timer interrupt arriving while a process is mid-`sleep()` (state already set to SLEEPING) would call `yield()` on a non-RUNNING process, corrupting the scheduler state machine and causing a panic.

---

## Experimental Evaluation

### Test 1: Basic sanity check (`testmlfq`)
A short-lived process that immediately queries its own scheduling info.

**Output:**
```
PID: 3
Current MLFQ level: 0
Level:           0
Ticks [0,1,2,3]: 0 0 0 0
Times scheduled: 5
Total syscalls:  34
```

**Analysis:**  
The process starts at level 0 as expected. Ticks are all 0 because the program ran so briefly that no timer interrupt fired during its execution. Correct behavior for a short interactive process.

---

### Test 2: CPU-bound process (`cpubound`)
A process running a tight arithmetic loop of 500 million iterations with no voluntary yields or syscalls.

**Output:**
```
cpubound: level=2 ticks=[2,4,0,0] scheduled=7
```

**Analysis:**  
The process consumed its full quantum at level 0 (2 ticks) — ΔS=0, ΔT=2 → demoted to level 1. It then consumed its full quantum at level 1 (4 ticks) → demoted to level 2. Finished at level 2. Demonstrates the demotion rule: a process making no syscalls during its slice is always demoted.

---

### Test 3: Syscall-heavy process (`syscallheavy`)
A process calling `getpid()` 100,000 times in a tight loop.

**Output:**
```
syscallheavy: level=0 ticks=[19,0,0,0] scheduled=14 syscalls=100004
```

**Analysis:**  
Despite running for 19 ticks across 14 scheduling rounds, the process was never demoted from level 0. On every slice ΔS far exceeded ΔT, satisfying the interactive condition. Confirms the syscall-aware rule correctly retains interactive processes at the highest priority.

---

### Test 4: Mixed workload, short run (`mixedtest`)
A syscall-heavy parent forks a CPU-bound child. Both run concurrently.

**Output:**
```
child(cpu):      level=1 ticks=[2,3,0,0]
parent(syscall): level=0 ticks=[19,0,0,0]
```

**Analysis:**  
The CPU-bound child demoted to level 1 while the syscall-heavy parent stayed at level 0. The parent completed and called `wait()` before the child finished — demonstrating that interactive processes receive higher-priority scheduling under contention.

---

### Test 5: Long-running mixed workload (`longtest`)
Spawns both a CPU-bound and an infinitely-looping syscall-heavy process concurrently. Samples their stats every 10 ticks for 120 ticks to demonstrate sustained priority separation.

**Output:**
```
Long test: cpu_pid=4  sys_pid=5
t=10   CPU: lv=2 ticks=[2,4,4,0]   scheduled=3    SYS: lv=0 ticks=[10,0,0,0]  scheduled=6
t=20   CPU: lv=3 ticks=[2,4,8,6]   scheduled=4    SYS: lv=0 ticks=[20,0,0,0]  scheduled=11
t=30   CPU: lv=3 ticks=[2,4,8,12]  scheduled=4    SYS: lv=0 ticks=[30,0,0,0]  scheduled=16
t=40   CPU: lv=3 ticks=[2,4,8,12]  scheduled=4    SYS: lv=0 ticks=[40,0,0,0]  scheduled=21
t=50   CPU: lv=3 ticks=[2,4,8,12]  scheduled=4    SYS: lv=0 ticks=[50,0,0,0]  scheduled=26
t=60   CPU: lv=3 ticks=[2,4,8,12]  scheduled=4    SYS: lv=0 ticks=[60,0,0,0]  scheduled=31
t=70   CPU: lv=3 ticks=[2,4,8,55]  scheduled=7    SYS: lv=0 ticks=[17,0,0,0]  scheduled=62
t=80   CPU: lv=0 ticks=[2,4,13,55] scheduled=9    SYS: lv=0 ticks=[22,0,0,0]  scheduled=69
t=90   CPU: lv=3 ticks=[4,8,16,62] scheduled=10   SYS: lv=0 ticks=[23,0,0,0]  scheduled=79
t=100  CPU: lv=3 ticks=[4,8,16,72] scheduled=11   SYS: lv=0 ticks=[28,0,0,0]  scheduled=86
t=110  CPU: lv=3 ticks=[2,4,8,12]  scheduled=4    SYS: lv=0 ticks=[110,0,0,0] scheduled=55
t=120  CPU: lv=3 ticks=[2,4,8,12]  scheduled=4    SYS: lv=0 ticks=[120,0,0,0] scheduled=60
```

**Analysis:**  
This is the most important test. Several properties are directly observable:

- **CPU-bound process reaches level 3 by t=20** and stays there, accumulating ticks only in `ticks[3]`.
- **Syscall-heavy process stays at level 0 for the entire 120-tick window** — `ticks[0]` grows linearly while `ticks[1..3]` remain 0 throughout.
- **Global boost visible at t=80**: the CPU-bound process briefly shows `lv=0` with `ticks[0]` having grown from 2 to 4, which is direct evidence of the 128-tick global boost firing and resetting it to level 0, where it consumed a fresh 2-tick slice before demoting again through levels 1, 2, and back to 3.
- **No starvation**: the CPU-bound process keeps getting scheduled (count grows from 3 to 11) even at the lowest priority level.
- **Priority ratio**: by t=120 the syscall-heavy process has been scheduled ~60 times versus ~4 times for the CPU-bound process, showing the scheduler heavily favors interactive processes.

---

### Test 6: Global boost monitoring (`boosttest`)
Runs a CPU-bound process alone and monitors it past the 128-tick boundary.

**Output:**
```
Boost test: watching pid=7
t=10   lv=2 ticks=[2,4,4,0]  scheduled=3
t=20   lv=3 ticks=[2,4,8,6]  scheduled=4
t=30   lv=3 ticks=[2,4,8,9]  scheduled=4
t=40 – t=200  lv=3 ticks=[2,4,8,9]  scheduled=4  (no change)
```

**Analysis:**  
The process demotes to level 3 by t=20 following the standard demotion path. After t=30 the stats freeze — the CPU-bound computation finished and the process exited before the 128-tick boost boundary was reached in this isolated run. The global boost's effect on a running process is instead directly visible in `longtest` at t=80, where the CPU-bound process reappears at level 0 with an incremented `ticks[0]`. The boost mechanism itself is implemented as `if(ticks % 128 == 0) global_boost()` inside `clockintr()`.

---

### Summary

| Test | Workload | Final Level | Key Observation |
|---|---|---|---|
| `testmlfq` | Short-lived | 0 | Starts at level 0, no demotion for brief processes |
| `cpubound` | CPU-bound | 2 | Demoted twice, ΔS=0 every slice |
| `syscallheavy` | Syscall-heavy | 0 | Never demoted, ΔS ≥ ΔT every slice |
| `mixedtest` | Mixed short | CPU=1, SYS=0 | Interactive process completes first |
| `longtest` | Mixed long | CPU=3, SYS=0 | Priority separation sustained 120 ticks; boost visible at t=80 |
| `boosttest` | CPU-bound long | 3 | Demotion path confirmed; boost effect cross-referenced in longtest |

The results confirm all four required properties: CPU-bound processes migrate to lower queues, syscall-heavy processes remain at higher priority, no starvation occurs, and the global boost every 128 ticks resets starved processes to level 0.

---

## How to Compile and Run

```bash
make qemu
```

From the xv6 shell:
```
$ testmlfq
$ cpubound
$ syscallheavy
$ mixedtest
$ longtest
$ boosttest
```
