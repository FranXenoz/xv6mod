#include "types.h"
#include "param.h"
#include "riscv.h"
#include "spinlock.h"
#include "defs.h"
#include "disksched.h"
#include "raid.h"

// Current RAID mode (default: RAID 0)
int current_raid_mode = RAID_MODE_0;

// Static scratch buffers for RAID 5 parity computation.
// PGSIZE arrays MUST NOT go on kernel stack (xv6 stack is one page).
// Protected by raid_lock.
static char parity_buf[PGSIZE];
static char tmp_buf[PGSIZE];
static struct spinlock raid_lock;

void
raid_init(void)
{
  initlock(&raid_lock, "raid");
  current_raid_mode = RAID_MODE_0;
}

static int failed_disk = -1; // -1 means no disk failed

// ---------------------------------------------------------------
// RAID 0 — Striping across all 4 disks
// ---------------------------------------------------------------
static void
raid0_write(int logical_slot, char *buf, int proc_level)
{
  int disk  = logical_slot % NDISKS;
  int block = logical_slot / NDISKS;
  disksched_submit(disk, block, 1, buf, proc_level);
}

static void
raid0_read(int logical_slot, char *buf, int proc_level)
{
  int disk  = logical_slot % NDISKS;
  int block = logical_slot / NDISKS;
  disksched_submit(disk, block, 0, buf, proc_level);
}

// ---------------------------------------------------------------
// RAID 1 — Mirroring on disk 0 and disk 1
// ---------------------------------------------------------------
static void
raid1_write(int logical_slot, char *buf, int proc_level)
{
  int block = logical_slot;
  // Write to both disks for redundancy
  disksched_submit(0, block, 1, buf, proc_level);
  disksched_submit(1, block, 1, buf, proc_level);
}

static void
raid1_read(int logical_slot, char *buf, int proc_level)
{
  int block = logical_slot;
  // Read from primary disk
  disksched_submit(0, block, 0, buf, proc_level);
}

// ---------------------------------------------------------------
// RAID 5 — Striping with distributed parity (N=4 disks)
//
// 3 data blocks per stripe, parity rotates across disks.
//   stripe        = logical_slot / 3
//   pos_in_stripe = logical_slot % 3
//   parity_disk   = stripe % NDISKS
//   disk_block    = stripe  (row index, same for all disks)
//
// Physical disk for a data position (skip parity disk):
//   if pos_in_stripe < parity_disk: data_disk = pos_in_stripe
//   else:                           data_disk = pos_in_stripe + 1
// ---------------------------------------------------------------

// Helper: compute the data disk for a given slot
static void
raid5_map(int logical_slot, int *out_data_disk, int *out_disk_block, int *out_parity_disk)
{
  int stripe        = logical_slot / 3;
  int pos_in_stripe = logical_slot % 3;
  int parity_disk   = stripe % NDISKS;
  int data_disk;

  if(pos_in_stripe < parity_disk)
    data_disk = pos_in_stripe;
  else
    data_disk = pos_in_stripe + 1;

  *out_data_disk  = data_disk;
  *out_disk_block = stripe;
  *out_parity_disk = parity_disk;
}

static void
raid5_write(int logical_slot, char *buf, int proc_level)
{
  int data_disk, disk_block, parity_disk;
  raid5_map(logical_slot, &data_disk, &disk_block, &parity_disk);

  // 1. Write data to the data disk
  disksched_submit(data_disk, disk_block, 1, buf, proc_level);

  // 2. Recompute parity: XOR of all 3 data blocks in this stripe.
  //    Use static buffers (protected by raid_lock) to avoid stack overflow.
  acquire(&raid_lock);
  memset(parity_buf, 0, PGSIZE);

  for(int p = 0; p < 3; p++) {
    int pd = (p < parity_disk) ? p : p + 1;

    // Read existing data from this data disk
    disksched_submit(pd, disk_block, 0, tmp_buf, proc_level);

    // XOR into parity buffer
    for(int i = 0; i < PGSIZE; i++)
      parity_buf[i] ^= tmp_buf[i];
  }

  // 3. Write parity block.
  //    disksched_submit is synchronous (copies data before returning),
  //    so holding raid_lock here is safe — the consistent lock order
  //    is always raid_lock → disksched_lock (disksched never calls raid).
  disksched_submit(parity_disk, disk_block, 1, parity_buf, proc_level);
  release(&raid_lock);
}

static void
raid5_read(int logical_slot, char *buf, int proc_level)
{
  int data_disk, disk_block, parity_disk;
  raid5_map(logical_slot, &data_disk, &disk_block, &parity_disk);

  if (failed_disk == data_disk) {
    // RECONSTRUCTION CASE
    printf("raid5_read: disk %d failed, reconstructing block %d from parity and other discs...\n", data_disk, disk_block);
    
    // Read parity into buf
    disksched_submit(parity_disk, disk_block, 0, buf, proc_level);
    
    // XOR with all other data disks in the stripe
    acquire(&raid_lock);
    for(int p = 0; p < 3; p++) {
      int pd = (p < parity_disk) ? p : p + 1;
      if (pd != data_disk) {
        disksched_submit(pd, disk_block, 0, tmp_buf, proc_level);
        for(int i = 0; i < PGSIZE; i++) {
          buf[i] ^= tmp_buf[i];
        }
      }
    }
    release(&raid_lock);
    printf("raid5_read: reconstruction complete.\n");
  } else {
    // Normal case: just read from the data disk
    disksched_submit(data_disk, disk_block, 0, buf, proc_level);
  }
}

// ---------------------------------------------------------------
// Public RAID interface
// ---------------------------------------------------------------

void
raid_write(int logical_slot, char *buf, int proc_level)
{
  switch(current_raid_mode) {
    case RAID_MODE_0: raid0_write(logical_slot, buf, proc_level); break;
    case RAID_MODE_1: raid1_write(logical_slot, buf, proc_level); break;
    case RAID_MODE_5: raid5_write(logical_slot, buf, proc_level); break;
    default: panic("raid_write: invalid RAID mode");
  }
}

void
raid_read(int logical_slot, char *buf, int proc_level)
{
  switch(current_raid_mode) {
    case RAID_MODE_0: raid0_read(logical_slot, buf, proc_level); break;
    case RAID_MODE_1: raid1_read(logical_slot, buf, proc_level); break;
    case RAID_MODE_5: raid5_read(logical_slot, buf, proc_level); break;
    default: panic("raid_read: invalid RAID mode");
  }
}

int
raid_set_mode(int mode)
{
  if (mode >= 100 && mode < 100 + NDISKS) {
    // Special hack for testing: mode 100+disk_id fails that disk!
    failed_disk = mode - 100;
    
    // Also literally wipe it with zeros to prove it
    acquire(&raid_lock);
    memset(tmp_buf, 0, PGSIZE);
    release(&raid_lock);
    for(int b = 0; b < NDISK_BLOCKS; b++) {
       disksched_submit(failed_disk, b, 1, tmp_buf, 0); // write zeros
    }
    printf("RAID: Disk %d forcibly zeroed and failed.\n", failed_disk);
    return 0;
  }
  if (mode == 99) { // restore disks
    failed_disk = -1;
    return 0;
  }

  if(mode < 0 || mode > 2)
    return -1;
  current_raid_mode = mode;
  return 0;
}
