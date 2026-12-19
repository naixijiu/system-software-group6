#include <defs.h>
#include <proc.h>
#include <sched.h>
#include <default_sched.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stride_c_tests.h>

/* C: 2513582. Tests invoke actual callbacks, not an algorithm reimplementation. */
static struct proc_struct tasks[5];
static struct run_queue queue;

static void reset(void)
{
    memset(&queue, 0, sizeof(queue));
    stride_sched_class.init(&queue);
    memset(tasks, 0, sizeof(tasks));
    for (int i = 0; i < 5; i++) {
        tasks[i].pid = 100 + i;
        tasks[i].lab6_priority = i + 1;
        list_init(&tasks[i].run_link);
        skew_heap_init(&tasks[i].lab6_run_pool);
    }
}

static unsigned int validate(skew_heap_entry_t *node, skew_heap_entry_t *parent)
{
    if (node == NULL) return 0;
    assert(node->parent == parent);
    struct proc_struct *p = le2proc(node, lab6_run_pool);
    assert(p->rq == &queue);
    if (parent != NULL) {
        struct proc_struct *q = le2proc(parent, lab6_run_pool);
        assert((int32_t)(p->lab6_stride - q->lab6_stride) >= 0);
    }
    return 1 + validate(node->left, node) + validate(node->right, node);
}

void stride_c_selftest(void)
{
    struct sched_class *s = &stride_sched_class;
    reset();
    assert(s->pick_next(&queue) == NULL);
    tasks[0].time_slice = -1;
    tasks[0].lab6_priority = 0;
    s->enqueue(&queue, &tasks[0]);
    assert(tasks[0].time_slice == MAX_TIME_SLICE);
    assert(s->pick_next(&queue) == &tasks[0]);
    assert(tasks[0].lab6_stride == 0x7fffffffU);
    s->dequeue(&queue, &tasks[0]);
    assert(tasks[0].rq == NULL && tasks[0].lab6_run_pool.parent == NULL);
    assert(tasks[0].lab6_run_pool.left == NULL && tasks[0].lab6_run_pool.right == NULL);
    tasks[0].lab6_priority = 0xffffffffU;
    tasks[0].lab6_stride = 0;
    tasks[0].time_slice = MAX_TIME_SLICE + 1;
    s->enqueue(&queue, &tasks[0]);
    assert(tasks[0].time_slice == MAX_TIME_SLICE);
    assert(s->pick_next(&queue) == &tasks[0] && tasks[0].lab6_stride == 1);
    s->dequeue(&queue, &tasks[0]);
    tasks[0].time_slice = 1;
    tasks[0].need_resched = 0;
    s->proc_tick(&queue, &tasks[0]);
    assert(tasks[0].time_slice == 0 && tasks[0].need_resched);
    tasks[0].time_slice = -3;
    tasks[0].need_resched = 0;
    s->proc_tick(&queue, &tasks[0]);
    assert(tasks[0].time_slice == 0 && tasks[0].need_resched);
    cprintf("[C Stride boundaries] PASS\n");

    reset();
    tasks[0].lab6_stride = 0xfffffff0U;
    tasks[1].lab6_stride = 0x10U;
    tasks[0].lab6_priority = 1;
    s->enqueue(&queue, &tasks[0]);
    s->enqueue(&queue, &tasks[1]);
    assert(s->pick_next(&queue) == &tasks[0]);
    s->dequeue(&queue, &tasks[0]);
    assert(tasks[0].lab6_stride == 0x7fffffefU);
    s->enqueue(&queue, &tasks[0]);
    assert(validate(queue.lab6_run_pool, NULL) == 2);
    assert(s->pick_next(&queue) == &tasks[1]);
    s->dequeue(&queue, &tasks[1]);
    s->dequeue(&queue, &tasks[0]);
    cprintf("[C Stride wrap] first=100 wrapped=0x7fffffef next=101 PASS\n");

    reset();
    for (int i = 0; i < 5; i++) {
        tasks[i].lab6_stride = i * 10;
        s->enqueue(&queue, &tasks[i]);
    }
    /* A non-root deletion must preserve sibling parent pointers and count. */
    assert(queue.lab6_run_pool != &tasks[3].lab6_run_pool);
    s->dequeue(&queue, &tasks[3]);
    assert(validate(queue.lab6_run_pool, NULL) == 4 && queue.proc_num == 4);
    s->enqueue(&queue, &tasks[3]);
    for (int i = 0; i < 5; i++) s->dequeue(&queue, &tasks[i]);
    assert(queue.proc_num == 0 && queue.lab6_run_pool == NULL);
    cprintf("[C Stride non-root removal] PASS\n");

    reset();
    unsigned int counts[5] = {0};
    for (int i = 0; i < 5; i++) s->enqueue(&queue, &tasks[i]);
    for (int n = 0; n < 15000; n++) {
        struct proc_struct *p = s->pick_next(&queue);
        s->dequeue(&queue, p);
        counts[p->pid - 100]++;
        assert(validate(queue.lab6_run_pool, NULL) == 4);
        s->enqueue(&queue, p);
        assert(validate(queue.lab6_run_pool, NULL) == 5);
    }
    for (int i = 0; i < 5; i++) {
        unsigned int target = 1000 * (i + 1);
        assert(counts[i] + 2 >= target && counts[i] <= target + 2);
        cprintf("[C Stride ratio] weight=%d picks=%u target=%u\n", i + 1, counts[i], target);
        s->dequeue(&queue, &tasks[i]);
    }
    cprintf("[C Stride ratio] PASS (equal full quanta assumed)\n");
}
