CS3523: Operating Systems II - PA1
**Name:** Ved Ambarkar
**Roll Number:** CO24BTECH11024

## Overview
This assignment asks to add five new system calls to expand the xv6 OS. These calls include print functions, process relationship tracking and system call accounting. 
The concepts include the system call interface, metadata in `struct proc`, and how to safely access kernel data structs.

Disclaimer: Since taking help from GenAI is allowed, this README file has been made with the help of AI refining in order to make it easier for the readers.

---

## Part A: Warm-up System Calls

### 1. `hello()`
* **Description:** Prints "Hello from the kernel!" to the console.
* **Implementation:** * Registered the system call in `user/user.h`, `user/usys.pl`, `kernel/syscall.h`, and `kernel/syscall.c`.
    * Implemented `sys_hello` in `kernel/sysproc.c` using `printf`.
* **Testing:** Created `user/test_hello.c` which calls `hello()`. 
Typing the 'test_hello' in the xv6 boot confirms the functionality of this call.

### 2. `getpid2()`
* **Description:** Returns the PID of the calling process.
* **Implementation:** * Implemented independently of the existing `getpid`.
    * Retrieves the current process structure via `myproc()` and returns `p->pid`.
* **Testing:** Created `user/test_pid.c` which compares the return values of `getpid()` and `getpid2()`. The test passes if both values match.

---

## Part B: Process Relationships

### 3. `getppid()`
* **Description:** Returns the Process ID of the parent process
Returns `-1` if no parent exists.
* **Implementation:** * Accesses `myproc()->parent`.
    * Checks if the parent pointer is valid before accessing its PID to prevent null pointer dereferences.
* **Testing:** Verified using `user/test_partb.c` where a child process confirms its parent's PID matches the expected value.

### 4. `getnumchild()`
* **Description:** Returns the number of active (non-zombie) child processes.
* **Implementation:** * Added a helper function `count_active_children()` in `kernel/proc.c`.
    * Iterates through the global process table (`proc[NPROC]`).
    * **Locking Discipline:** Acquires `p->lock` for each process before checking its `parent` and `state`.
    * **Logic:** Increments count only if `p->parent == myproc()` AND `p->state != ZOMBIE`.
* **Testing:** `user/test_partb.c` forks a process and verifies that the parent sees 1 child, while the child sees 0.

---

## Part C: System Call Accounting

### 5. `getsyscount()` & System Call Tracking
* [cite_start]**Description:** Returns the total number of system calls invoked by the calling process [cite: 116-117].
* **Core Modifications:**
    * **`kernel/proc.h`**: Added `int syscall_c` (count of syscalls) to `struct proc`.
    * **`kernel/proc.c`**: Initialized `syscall_c = 0` in `allocproc()` to ensure new processes start clean.
    * **`kernel/syscall.c`**: Modified `syscall()` to increment `p->syscall_c++` every time a system call is dispatched.
* **Testing:** Created `user/test_partc.c` which calls `getpid()` multiple times and verifies that `getsyscount()` increases exactly by the number of calls made.

### 6. `getchildsyscount(int pid)`
* [cite_start]**Description:** Returns the system call count for a specific child process identified by `pid` [cite: 118-120].
* **Implementation:**
    * Added helper function `get_child_syscall_count(int pid)` in `kernel/proc.c`.
    * Iterates through the process table to find the target `pid`.
    * [cite_start]**Security Check:** Strictly validates that `p->parent == myproc()` to ensure processes cannot spy on non-children [cite: 122-123].
    * Returns `-1` if the PID is not found or is not a child.
* **Testing:** Verified as part of Part C tests where a parent process queries a child's syscall count after the child performs operations.

---

## How to Compile and Run
1.  **Build the Kernel:**
    ```bash
    make qemu
    ```
2.  **Run Tests:**
    From the xv6 shell, execute the user programs added to the Makefile:
    ```bash
    $ test_hello
    $ test_pid
    $ test_partb
    $ test_partc
    ```
