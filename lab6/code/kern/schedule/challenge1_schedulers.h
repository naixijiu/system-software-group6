#ifndef __KERN_SCHEDULE_CHALLENGE1_SCHEDULERS_H__
#define __KERN_SCHEDULE_CHALLENGE1_SCHEDULERS_H__

#include <sched.h>

/*
 * B (2512558) Challenge 1 objects.  Each object owns a disjoint scheduling
 * configuration; KCFLAGS selects exactly one of them at link time.
 */
extern struct sched_class fifo_sched_class;
extern struct sched_class sjf_sched_class;
extern struct sched_class prr_sched_class;

/*
 * The SJF object interprets lab6_stride as the caller-supplied estimate of
 * remaining CPU ticks.  This helper changes the estimate only while the
 * process is outside a run queue.
 */
void challenge1_sjf_set_estimate(struct proc_struct *proc, uint32_t ticks);

#endif /* !__KERN_SCHEDULE_CHALLENGE1_SCHEDULERS_H__ */
