#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>
#include <challenge1_schedulers.h>

/* B (2512558): non-preemptive first-in, first-out scheduling. */

static void
fifo_init(struct run_queue *rq)
{
    assert(rq != NULL);
    list_init(&rq->run_list);
    rq->proc_num = 0;
    if (rq->max_time_slice <= 0)
        rq->max_time_slice = MAX_TIME_SLICE;
}

static void
fifo_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    assert(rq->max_time_slice > 0);
    assert(proc->rq == NULL && list_empty(&proc->run_link));

    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
        proc->time_slice = rq->max_time_slice;

    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void
fifo_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    assert(proc->rq == rq && rq->proc_num > 0);

    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
fifo_pick_next(struct run_queue *rq)
{
    assert(rq != NULL);
    if (list_empty(&rq->run_list)) {
        assert(rq->proc_num == 0);
        return NULL;
    }
    return le2proc(list_next(&rq->run_list), run_link);
}

static void
fifo_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    /*
     * FCFS is deliberately non-preemptive.  A clock tick records no policy
     * state; blocking, yielding, or exiting invokes the common scheduler.
     */
    assert(rq != NULL && proc != NULL);
}

struct sched_class fifo_sched_class = {
    .name = "fifo_scheduler",
    .init = fifo_init,
    .enqueue = fifo_enqueue,
    .dequeue = fifo_dequeue,
    .pick_next = fifo_pick_next,
    .proc_tick = fifo_proc_tick,
};
