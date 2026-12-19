#include <defs.h>
#include <proc.h>
#include <sched.h>
#include <challenge2_cfs.h>
#include <stride_c_tests.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Challenge 2 tests: 2513582. Must run before the real proc_init.
static struct proc_struct tasks[5];
static struct run_queue queue;

static void reset(void)
{
    memset(&queue, 0, sizeof(queue));
    cfs_sched_class.init(&queue);
    memset(tasks, 0, sizeof(tasks));
    for (int i = 0; i < 5; i++) {
        tasks[i].pid = 200 + i;
        tasks[i].lab6_priority = i + 1;
        list_init(&tasks[i].run_link);
        challenge2_cfs_fork_init(&tasks[i]);
    }
}

static void ratio_test(bool equal)
{
    reset();
    struct sched_class *s = &cfs_sched_class;
    unsigned int ticks[5] = {0};
    for (int i = 0; i < 5; i++) {
        if (equal) tasks[i].lab6_priority = 1;
        s->enqueue(&queue, &tasks[i]);
    }
    struct proc_struct *running = NULL;
    for (int n = 0; n < 60000; n++) {
        if (running == NULL) {
            running = s->pick_next(&queue);
            s->dequeue(&queue, running);
            running->need_resched = 0;
        }
        ticks[running->pid - 200]++;
        s->proc_tick(&queue, running);
        if (running->need_resched) {
            s->enqueue(&queue, running);
            running = NULL;
        }
    }
    if (running != NULL) s->enqueue(&queue, running);
    for (int i = 0; i < 5; i++) {
        unsigned int target = equal ? 12000 : 4000 * (i + 1);
        assert(ticks[i] + target / 50 >= target && ticks[i] <= target + target / 50);
        cprintf("[C CFS %s] weight=%u ticks=%u target=%u\n",
                equal ? "equal" : "weighted", tasks[i].lab6_priority, ticks[i], target);
        s->dequeue(&queue, &tasks[i]);
    }
    assert(list_empty(&queue.run_list) && queue.proc_num == 0);
    cprintf("[C CFS %s] PASS\n", equal ? "equal" : "weighted");
}

void challenge2_cfs_selftest(void)
{
    struct sched_class *s = &cfs_sched_class;
    reset();
    assert(s->pick_next(&queue) == NULL);
    tasks[0].time_slice = -2;
    s->enqueue(&queue, &tasks[0]);
    assert(tasks[0].time_slice == MAX_TIME_SLICE && tasks[0].rq == &queue);
    assert(s->pick_next(&queue) == &tasks[0]);
    s->dequeue(&queue, &tasks[0]);
    assert(list_empty(&tasks[0].run_link) && tasks[0].rq == NULL);
    assert(challenge2_cfs_vruntime(&tasks[0]) == 0); // pick/yield without a tick
    tasks[0].lab6_priority = 0;
    tasks[0].time_slice = 1;
    s->proc_tick(&queue, &tasks[0]);
    assert(challenge2_cfs_vruntime(&tasks[0]) == 1048576U);
    assert(tasks[0].time_slice == 0 && tasks[0].need_resched);
    tasks[0].lab6_priority = 0xffffffffU;
    s->proc_tick(&queue, &tasks[0]);
    assert(challenge2_cfs_vruntime(&tasks[0]) == 1048576U + 1024U);
    s->enqueue(&queue, &tasks[1]); // sleeping/new task must join the current floor
    assert(challenge2_cfs_vruntime(&tasks[1]) == challenge2_cfs_vruntime(&tasks[0]));
    s->dequeue(&queue, &tasks[1]);
    cprintf("[C CFS boundaries/wakeup] PASS\n");

    reset();
    s->enqueue(&queue, &tasks[1]); // keeps min_vruntime at zero
    for (int i = 0; i < 10; i++) s->proc_tick(&queue, &tasks[0]);
    assert(challenge2_cfs_vruntime(&tasks[0]) > 0);
    challenge2_cfs_fork_init(&tasks[0]); // same PID AND PCB address reused
    assert(challenge2_cfs_vruntime(&tasks[0]) == 0);
    s->dequeue(&queue, &tasks[1]);
    cprintf("[C CFS PID reuse] PASS\n");
    ratio_test(1);
    ratio_test(0);
    reset(); // leave no mock ownership for the real startup
}
