#ifndef _RAID_H_
#define _RAID_H_

#define RAID_MODE_0  0
#define RAID_MODE_1  1
#define RAID_MODE_5  2

void raid_init(void);
void raid_write(int logical_slot, char *buf, int proc_level);
void raid_read(int logical_slot, char *buf, int proc_level);
int  raid_set_mode(int mode);

extern int current_raid_mode;

#endif // _RAID_H_
