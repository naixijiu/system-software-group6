#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>
#include <challenge1_schedulers.h>

/*
 * B (2512558): non-preemptive shortest-job-first scheduling.
 *
 * lab6_stride is a scheduling-configuration-local field here.  For SJF it is
 * the caller's estimated number of remaining CPU ticks.  Keeping the estimate
 * in the PCB avoids another allocation or a global PID side table.  Ties are
 * broken by queue order, which makes equal-estimate behavior deterministic.
 */

void
challenge1_sjf_set_estimate(struct proc_struct *proc, uint32_t ticks)
{
    assert(proc != NULL);
    assert(proc->rq == NULL);
    proc->lab6_stride = ticks;
}

static void
sjf_init(struct run_queue *rq)
{
    assert(rq != NULL);
    list_init(&rq->run_list);
    rq->proc_num = 0;
    if (rq->max_time_slice <= 0)
        rq->max_time_slice = MAX_TIME_SLICE;
}

static void
sjf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    assert(rq->max_time_slice > 0);
    assert(proc->rq == NULL && list_empty(&proc->run_link));

    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
        proc->time_slice = rq->max_time_slice;

    list_entry_t *pos;
    for (pos = list_next(&rq->run_list);
         pos != &rq->run_list;
         pos = list_next(pos)) {
        struct proc_struct *queued = le2proc(pos, run_link);
        if (proc->lab6_stride < queued->lab6_stride)
            break;
    }
    list_add_before(pos, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void
sjf_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    assert(proc->rq == rq && rq->proc_num > 0);

    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
sjf_pick_next(struct run_queue *rq)
{
    assert(rq != NULL);
    if (list_empty(&rq->run_list)) {
        assert(rq->proc_num == 0);
        return NULL;
    }
    return le2proc(list_next(&rq->run_list), run_link);
}

static void
sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    /*
     * Service reduces the estimate for the selected job.  No preemption is
     * requested: the choice is reconsidered on blocking, yielding, or exit.
     */
    assert(rq != NULL && proc != NULL);
    if (proc->lab6_stride > 0)
        proc->lab6_stride--;
}

struct sched_class sjf_sched_class = {
    .name = "sjf_scheduler",
    .init = sjf_init,
    .enqueue = sjf_enqueue,
    .dequeue = sjf_dequeue,
    .pick_next = sjf_pick_next,
    .proc_tick = sjf_proc_tick,
};
