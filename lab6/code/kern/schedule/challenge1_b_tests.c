#include <defs.h>
#include <proc.h>
#include <sched.h>
#include <default_sched.h>
#include <challenge1_schedulers.h>
#include <challenge1_b_tests.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* B (2512558): invoke the production callbacks with mock PCBs. */

static struct proc_struct tasks[5];
static struct run_queue queue;

static void
reset(struct sched_class *scheduler)
{
    memset(&queue, 0, sizeof(queue));
    scheduler->init(&queue);
    memset(tasks, 0, sizeof(tasks));
    for (int i = 0; i < 5; i++) {
        tasks[i].pid = 300 + i;
        tasks[i].lab6_priority = i + 1;
        list_init(&tasks[i].run_link);
        skew_heap_init(&tasks[i].lab6_run_pool);
    }
}

static void
assert_interface(struct sched_class *scheduler, const char *name)
{
    assert(scheduler->name != NULL);
    assert(strcmp(scheduler->name, name) == 0);
    assert(scheduler->init != NULL && scheduler->enqueue != NULL);
    assert(scheduler->dequeue != NULL && scheduler->pick_next != NULL);
    assert(scheduler->proc_tick != NULL);
}

static void
assert_empty(struct sched_class *scheduler)
{
    assert(scheduler->pick_next(&queue) == NULL);
    assert(queue.proc_num == 0 && list_empty(&queue.run_list));
    for (int i = 0; i < 5; i++)
        assert(tasks[i].rq == NULL && list_empty(&tasks[i].run_link));
}

static void
test_round_robin(void)
{
    struct sched_class *s = &default_sched_class;
    assert_interface(s, "RR_scheduler");
    reset(s);
    assert(queue.max_time_slice == MAX_TIME_SLICE);
    assert_empty(s);

    tasks[0].time_slice = -1;
    tasks[1].time_slice = MAX_TIME_SLICE + 20;
    s->enqueue(&queue, &tasks[0]);
    s->enqueue(&queue, &tasks[1]);
    assert(tasks[0].rq == &queue && tasks[1].rq == &queue);
    assert(tasks[0].time_slice == MAX_TIME_SLICE);
    assert(tasks[1].time_slice == MAX_TIME_SLICE);
    assert(queue.proc_num == 2);
    assert(s->pick_next(&queue) == &tasks[0]);
    s->dequeue(&queue, &tasks[0]);
    assert(tasks[0].rq == NULL && list_empty(&tasks[0].run_link));
    assert(queue.proc_num == 1);
    assert(s->pick_next(&queue) == &tasks[1]);
    s->dequeue(&queue, &tasks[1]);

    tasks[0].time_slice = 1;
    tasks[0].need_resched = 0;
    s->proc_tick(&queue, &tasks[0]);
    assert(tasks[0].time_slice == 0 && tasks[0].need_resched);
    tasks[0].time_slice = -4;
    tasks[0].need_resched = 0;
    s->proc_tick(&queue, &tasks[0]);
    assert(tasks[0].time_slice == 0 && tasks[0].need_resched);
    assert_empty(s);
    cprintf("[B RR boundaries/order] PASS\n");

    reset(s);
    for (int i = 0; i < 3; i++)
        s->enqueue(&queue, &tasks[i]);
    int order[12] = {0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2};
    int selected = 0;
    for (int n = 0; n < 12; n++) {
        struct proc_struct *p = s->pick_next(&queue);
        assert(p == &tasks[order[n]]);
        s->dequeue(&queue, p);
        s->proc_tick(&queue, p);
        s->enqueue(&queue, p);
        if (++selected == 3)
            selected = 0;
    }
    for (int i = 0; i < 3; i++)
        s->dequeue(&queue, &tasks[i]);
    assert_empty(s);
    cprintf("[B RR round-robin sequence] PASS\n");
}

static void
test_fifo(void)
{
    struct sched_class *s = &fifo_sched_class;
    assert_interface(s, "fifo_scheduler");
    reset(s);
    assert_empty(s);
    tasks[4].lab6_priority = 100;
    tasks[3].lab6_priority = 1;
    s->enqueue(&queue, &tasks[4]);
    s->enqueue(&queue, &tasks[3]);
    assert(s->pick_next(&queue) == &tasks[4]);
    tasks[4].need_resched = 0;
    tasks[4].time_slice = 0;
    for (int i = 0; i < MAX_TIME_SLICE * 2; i++)
        s->proc_tick(&queue, &tasks[4]);
    assert(tasks[4].need_resched == 0);
    s->dequeue(&queue, &tasks[4]);
    s->enqueue(&queue, &tasks[4]);
    assert(s->pick_next(&queue) == &tasks[3]);
    s->dequeue(&queue, &tasks[3]);
    s->dequeue(&queue, &tasks[4]);
    assert_empty(s);
    cprintf("[B FIFO non-preemptive order] PASS\n");
}

static void
test_sjf(void)
{
    struct sched_class *s = &sjf_sched_class;
    assert_interface(s, "sjf_scheduler");
    reset(s);
    assert_empty(s);

    challenge1_sjf_set_estimate(&tasks[0], 7);
    challenge1_sjf_set_estimate(&tasks[1], 2);
    challenge1_sjf_set_estimate(&tasks[2], 4);
    challenge1_sjf_set_estimate(&tasks[3], 2);
    for (int i = 0; i < 4; i++)
        s->enqueue(&queue, &tasks[i]);
    assert(s->pick_next(&queue) == &tasks[1]);
    s->dequeue(&queue, &tasks[1]);
    tasks[1].need_resched = 0;
    s->proc_tick(&queue, &tasks[1]);
    assert(tasks[1].lab6_stride == 1 && tasks[1].need_resched == 0);
    assert(s->pick_next(&queue) == &tasks[3]);
    s->dequeue(&queue, &tasks[3]);
    s->dequeue(&queue, &tasks[2]);
    s->dequeue(&queue, &tasks[0]);

    /* A later arrival with a shorter estimate overtakes a longer queued job. */
    challenge1_sjf_set_estimate(&tasks[0], 9);
    challenge1_sjf_set_estimate(&tasks[1], 1);
    s->enqueue(&queue, &tasks[0]);
    s->enqueue(&queue, &tasks[1]);
    assert(s->pick_next(&queue) == &tasks[1]);
    s->dequeue(&queue, &tasks[1]);
    s->dequeue(&queue, &tasks[0]);
    assert_empty(s);
    cprintf("[B SJF estimate/order/non-preemption] PASS\n");
}

static void
test_prr(void)
{
    struct sched_class *s = &prr_sched_class;
    assert_interface(s, "prr_scheduler");
    reset(s);
    assert_empty(s);

    tasks[0].lab6_priority = 0;
    s->enqueue(&queue, &tasks[0]);
    assert(tasks[0].lab6_stride == 1);
    s->dequeue(&queue, &tasks[0]);

    reset(s);
    unsigned int weights[4] = {1, 2, 3, 4};
    unsigned int counts[4] = {0};
    for (int i = 0; i < 4; i++) {
        tasks[i].lab6_priority = weights[i];
        s->enqueue(&queue, &tasks[i]);
    }

    struct proc_struct *running = NULL;
    for (int tick = 0; tick < 40000; tick++) {
        if (running == NULL) {
            running = s->pick_next(&queue);
            assert(running != NULL);
            s->dequeue(&queue, running);
            running->need_resched = 0;
            counts[running->pid - 300]++;
        }
        s->proc_tick(&queue, running);
        if (running->need_resched) {
            s->enqueue(&queue, running);
            running = NULL;
        }
    }
    if (running != NULL)
        s->enqueue(&queue, running);

    for (int i = 0; i < 4; i++) {
        /* 40000 ticks / MAX_TIME_SLICE = 8000 dispatches, weights sum to 10. */
        unsigned int target = 800U * weights[i];
        assert(counts[i] + 1U >= target && counts[i] <= target + 1U);
        cprintf("[B PRR] weight=%u dispatches=%u target=%u\n",
                weights[i], counts[i], target);
        s->dequeue(&queue, &tasks[i]);
    }
    assert_empty(s);
    cprintf("[B Priority RR weighted proportionality] PASS\n");
}

void
challenge1_b_selftest(void)
{
    test_round_robin();
    test_fifo();
    test_sjf();
    test_prr();
    cprintf("[B scheduler interface suite] PASS\n");
}
