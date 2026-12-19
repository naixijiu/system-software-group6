#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>
#include <challenge1_schedulers.h>

/*
 * B (2512558): deficit/weighted priority Round-Robin.
 *
 * lab6_priority is the weight (zero is normalized to one).  lab6_stride is a
 * private credit counter in this scheduling configuration.  A process gets
 * one credit per configured weight and consumes one credit per dispatch;
 * once exhausted it is replenished when it next enters the ready queue.
 * Selecting the largest remaining credit gives a higher weight several
 * dispatches per round, while queue order breaks ties and provides the
 * round-robin order among processes with the same credit.
 */

static uint32_t
prr_weight(struct proc_struct *proc)
{
    return proc->lab6_priority == 0 ? 1U : proc->lab6_priority;
}

static void
prr_init(struct run_queue *rq)
{
    assert(rq != NULL);
    list_init(&rq->run_list);
    rq->proc_num = 0;
    if (rq->max_time_slice <= 0)
        rq->max_time_slice = MAX_TIME_SLICE;
}

static void
prr_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    assert(rq->max_time_slice > 0);
    assert(proc->rq == NULL && list_empty(&proc->run_link));

    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
        proc->time_slice = rq->max_time_slice;
    if (proc->lab6_stride == 0)
        proc->lab6_stride = prr_weight(proc);

    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void
prr_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    assert(proc->rq == rq && rq->proc_num > 0);

    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
prr_pick_next(struct run_queue *rq)
{
    assert(rq != NULL);
    if (list_empty(&rq->run_list)) {
        assert(rq->proc_num == 0);
        return NULL;
    }

    struct proc_struct *selected = NULL;
    for (list_entry_t *pos = list_next(&rq->run_list);
         pos != &rq->run_list;
         pos = list_next(pos)) {
        struct proc_struct *proc = le2proc(pos, run_link);
        if (proc->lab6_stride > 0 &&
            (selected == NULL || proc->lab6_stride > selected->lab6_stride))
            selected = proc;
    }

    /*
     * Credits can all be exhausted only after the queue was built in a way
     * that bypassed prr_enqueue (for example, a partially constructed mock
     * run queue).  Replenish deterministically instead of returning NULL.
     */
    if (selected == NULL) {
        for (list_entry_t *it = list_next(&rq->run_list);
             it != &rq->run_list;
             it = list_next(it)) {
            struct proc_struct *current = le2proc(it, run_link);
            current->lab6_stride = prr_weight(current);
            if (selected == NULL ||
                current->lab6_stride > selected->lab6_stride)
                selected = current;
        }
    }
    selected->lab6_stride--;
    return selected;
}

static void
prr_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    if (proc->time_slice > 0)
        proc->time_slice--;
    if (proc->time_slice <= 0) {
        proc->time_slice = 0;
        proc->need_resched = 1;
    }
}

struct sched_class prr_sched_class = {
    .name = "prr_scheduler",
    .init = prr_init,
    .enqueue = prr_enqueue,
    .dequeue = prr_dequeue,
    .pick_next = prr_pick_next,
    .proc_tick = prr_proc_tick,
};
