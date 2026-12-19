#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <challenge2_cfs.h>

/* Challenge 2: 2513582. Single-hart teaching CFS, NOT full Linux CFS.
 * All callbacks run with interrupts disabled. One active CFS queue only.
 * 64-bit sidecar avoids changing the shared PCB/alloc_proc contract.
 * PID reuse is reset explicitly by the C-owned do_fork hook. */
#define CFS_SCALE 1048576U
#define CFS_MAX_WEIGHT 1024U

struct cfs_entity {
    struct proc_struct *owner;
    uint64_t vruntime;
};
static struct cfs_entity entities[MAX_PID];
static uint64_t min_vruntime;

static struct cfs_entity *entity(struct proc_struct *proc)
{
    assert(proc->pid > 0 && proc->pid < MAX_PID);
    struct cfs_entity *se = &entities[proc->pid];
    if (se->owner != proc) {
        se->owner = proc;
        se->vruntime = min_vruntime;
    }
    return se;
}

void challenge2_cfs_fork_init(struct proc_struct *proc)
{
    assert(proc->pid > 0 && proc->pid < MAX_PID);
    entities[proc->pid].owner = proc;
    entities[proc->pid].vruntime = min_vruntime;
}

uint64_t challenge2_cfs_vruntime(struct proc_struct *proc)
{
    return entity(proc)->vruntime;
}

static void CFS_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    if (rq->max_time_slice <= 0) rq->max_time_slice = MAX_TIME_SLICE;
    min_vruntime = 0;
    for (unsigned int i = 0; i < MAX_PID; i++) {
        entities[i].owner = NULL;
        entities[i].vruntime = 0;
    }
}

static void CFS_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL && list_empty(&proc->run_link));
    assert(rq->max_time_slice > 0);
    struct cfs_entity *se = entity(proc);
    if (se->vruntime < min_vruntime) se->vruntime = min_vruntime;
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
        proc->time_slice = rq->max_time_slice;
    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void CFS_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->proc_num > 0);
    assert(!list_empty(&proc->run_link));
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *CFS_pick_next(struct run_queue *rq)
{
    struct proc_struct *best = NULL;
    for (list_entry_t *le = list_next(&rq->run_list);
         le != &rq->run_list; le = list_next(le)) {
        struct proc_struct *proc = le2proc(le, run_link);
        if (best == NULL || entity(proc)->vruntime < entity(best)->vruntime)
            best = proc;
    }
    assert((best == NULL) == (rq->proc_num == 0));
    return best;
}

static void CFS_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    uint32_t weight = proc->lab6_priority;
    if (weight == 0) weight = 1;
    if (weight > CFS_MAX_WEIGHT) weight = CFS_MAX_WEIGHT;
    struct cfs_entity *se = entity(proc);
    se->vruntime += (CFS_SCALE + weight - 1) / weight;

    struct proc_struct *next = CFS_pick_next(rq);
    uint64_t floor = se->vruntime;
    if (next != NULL && entity(next)->vruntime < floor)
        floor = entity(next)->vruntime;
    if (floor > min_vruntime) min_vruntime = floor;

    if (proc->time_slice > 0) proc->time_slice--;
    if (proc->time_slice <= 0) {
        proc->time_slice = 0;
        proc->need_resched = 1;
    }
    if (next != NULL && se->vruntime > entity(next)->vruntime &&
        se->vruntime - entity(next)->vruntime > CFS_SCALE)
        proc->need_resched = 1;
}

struct sched_class cfs_sched_class = {
    .name = "cfs_scheduler",
    .init = CFS_init,
    .enqueue = CFS_enqueue,
    .dequeue = CFS_dequeue,
    .pick_next = CFS_pick_next,
    .proc_tick = CFS_proc_tick,
};
