#ifndef __KERN_SCHEDULE_CHALLENGE2_CFS_H__
#define __KERN_SCHEDULE_CHALLENGE2_CFS_H__
#include <sched.h>

extern struct sched_class cfs_sched_class;
/* Call after assigning every new PID, before wakeup_proc, even in Stride/RR. */
void challenge2_cfs_fork_init(struct proc_struct *proc);
/* Read-only evidence hook for C's interface tests. */
uint64_t challenge2_cfs_vruntime(struct proc_struct *proc);
#endif
