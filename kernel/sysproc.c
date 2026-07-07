#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"
#include "disksched.h"
#include "disk.h"

extern struct proc proc[];

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0;  // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if(t == SBRK_EAGER || n < 0) {
    if(growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if(addr + n < addr)
      return -1;
    if(addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if(n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while(ticks - ticks0 < n){
    if(killed(myproc())){
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

uint64
sys_hello(void)
{
  printf("Hello from the kernel!\n");
  return 0;
}

uint64
sys_getpid2(void)
{
  struct proc *p = myproc();
  return p->pid;
}

uint64
sys_getppid(void)
{
struct proc *p = myproc();
if(p->parent){
return p->parent->pid;
}
return -1;
}

uint64
sys_getnumchild(void){
return count_active_children();
}

uint64
sys_getsyscount(void)
{
return myproc()->syscall_c;
}

uint64
sys_getchildsyscount(void)
{
	int pid;
	argint(0, &pid);
	return get_child_syscall_count(pid);
}

uint64
sys_getlevel(void)
{
  return myproc()->mlfq_level;
}

uint64
sys_getmlfqinfo(void)
{
  int    pid;
  uint64 addr;

  argint(0, &pid);
  argaddr(1, &addr);

  struct proc *caller = myproc();
  struct proc *p;

  for(p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if(p->pid == pid) {
      struct mlfqinfo info;
      info.level           = p->mlfq_level;
      info.ticks[0]        = p->ticks_per_level[0];
      info.ticks[1]        = p->ticks_per_level[1];
      info.ticks[2]        = p->ticks_per_level[2];
      info.ticks[3]        = p->ticks_per_level[3];
      info.times_scheduled = p->times_scheduled;
      info.total_syscalls  = p->syscall_c;
      release(&p->lock);
      if(copyout(caller->pagetable, addr, (char*)&info, sizeof(info)) < 0)
        return -1;
      return 0;
    }
    release(&p->lock);
  }
  return -1;
}

uint64
sys_getvmstats(void)
{
  int pid;
  uint64 addr;
  argint(0, &pid);
  argaddr(1, &addr);

  struct proc *p;
  for(p = proc; p < &proc[NPROC]; p++){
    acquire(&p->lock);
    if(p->pid == pid){
      struct vmstats stats;
      stats.page_faults    = p->page_faults;
      stats.pages_evicted  = p->pages_evicted;
      stats.pages_swapped_in  = p->pages_swapped_in;
      stats.pages_swapped_out = p->pages_swapped_out;
      stats.resident_pages = p->resident_pages;
      stats.reads = p->reads;
      stats.writes = p->writes;
      stats.avg_disk_latency = p->avg_disk_latency;
      release(&p->lock);
      if(copyout(myproc()->pagetable, addr, (char*)&stats, sizeof(stats)) < 0)
        return -1;
      return 0;
    }
    release(&p->lock);
  }
  return -1;
}

// PA4: Set disk scheduling policy (0=FCFS, 1=SSTF)
uint64
sys_setdisksched(void)
{
  int policy;
  argint(0, &policy);
  return disksched_set_policy(policy);
}

// PA4: Set RAID mode (0=RAID0, 1=RAID1, 2=RAID5)
uint64
sys_setraidmode(void)
{
  int mode;
  argint(0, &mode);
  return raid_set_mode(mode);
}

// PA4: Get disk statistics
/*uint64
sys_getdiskstats(void)
{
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
  if(copyout(p->pagetable, addr, (char*)&ds, sizeof(ds)) < 0)
    return -1;
  return 0;
}*/

uint64
sys_getdiskstats(void)
{
  struct proc *p = myproc();

  // 1. Fetch arguments directly from the RISC-V trapframe
  // a0 holds the 1st argument (int pid)
  // a1 holds the 2nd argument (uint64 addr)
  int pid = (int) p->trapframe->a0;
  uint64 addr = p->trapframe->a1;

  // 2. Validate the PID (Catches the invalid PID tests in PA4_12)
  if(pid < 0)
    return -1;

  // Assuming a process should only be able to query its own stats
  if(pid != p->pid)
    return -1;

  // 3. Populate your struct
  struct diskstats ds;
  ds.reads         = dstats.reads;
  ds.writes        = dstats.writes;
  ds.total_latency = dstats.total_latency;
  ds.num_requests  = dstats.num_requests;
  ds.avg_latency   = (dstats.num_requests > 0) 
                     ? dstats.total_latency / dstats.num_requests : 0;

  // 4. Copy the struct back to user space using the 'addr' we pulled from a1
  if(copyout(p->pagetable, addr, (char*)&ds, sizeof(ds)) < 0)
    return -1;

  return 0;
}

// PA4: setraid — mirrors friend's interface (modes 0, 1, 5)
uint64
sys_setraid(void)
{
  int policy;
  argint(0, &policy);
  // friend uses 0=RAID0, 1=RAID1, 5=RAID5
  // map to your internal modes 0=RAID0, 1=RAID1, 2=RAID5
  int mode;
  if(policy == 0)      mode = 0;
  else if(policy == 1) mode = 1;
  else if(policy == 5) mode = 2;
  else return -1;
  return raid_set_mode(mode);
}

// PA4: faildisk — simulate disk failure for RAID5 reconstruction testing
// disk=-1 restores all disks, disk=0..3 fails that disk
uint64
sys_faildisk(void)
{
  int disk;
  argint(0, &disk);
  if(disk < -1 || disk > 3)
    return -1;
  // use the special hack in raid_set_mode: mode=100+disk_id fails that disk
  // mode=99 restores
  if(disk == -1)
    return raid_set_mode(99);
  else
    return raid_set_mode(100 + disk);
}