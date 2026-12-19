#include <defs.h>
#include <proc.h>
#include <sched.h>
#include <default_sched.h>
#include <challenge1_schedulers.h>
#include <assert.h>
#include <stdio.h>

/*
 * B (2512558) deterministic comparison harness.
 *
 * The simulator only advances time and supplies arrivals/completions.  Every
 * enqueue, pick, dequeue, and tick decision is made by the production callback
 * selected below, so the measurements do not reimplement a policy.
 */

#define MIXED_JOBS 5
#define PRIORITY_JOBS 4
#define PRIORITY_HORIZON 400

struct sim_job {
    struct proc_struct proc;
    int pid;
    int arrival;
    int burst;
    int remaining;
    int priority;
    int first_start;
    int completion;
    int service;
};

struct sim_run {
    struct sched_class *scheduler;
    struct run_queue queue;
    struct sim_job *jobs;
    int job_count;
    struct proc_struct *running;
    struct sim_job *running_job;
};

static void
zero_bytes(void *address, unsigned int size)
{
    unsigned char *bytes = address;
    for (unsigned int i = 0; i < size; i++)
        bytes[i] = 0;
}

static void
sim_init(struct sim_run *run, struct sched_class *scheduler,
         struct sim_job *jobs, int job_count)
{
    zero_bytes(run, sizeof(*run));
    run->scheduler = scheduler;
    run->jobs = jobs;
    run->job_count = job_count;
    run->queue.max_time_slice = MAX_TIME_SLICE;
    scheduler->init(&run->queue);

    zero_bytes(jobs, sizeof(*jobs) * (unsigned int)job_count);
    for (int i = 0; i < job_count; i++) {
        jobs[i].pid = 500 + i;
        jobs[i].proc.pid = jobs[i].pid;
        jobs[i].first_start = -1;
        jobs[i].completion = -1;
        list_init(&jobs[i].proc.run_link);
        skew_heap_init(&jobs[i].proc.lab6_run_pool);
    }
}

static struct sim_job *
job_from_proc(struct sim_run *run, struct proc_struct *proc)
{
    for (int i = 0; i < run->job_count; i++)
        if (&run->jobs[i].proc == proc)
            return &run->jobs[i];
    return 0;
}

static void
enqueue_job(struct sim_run *run, struct sim_job *job)
{
    run->scheduler->enqueue(&run->queue, &job->proc);
}

static void
dispatch(struct sim_run *run, int now)
{
    assert(run->running == 0);
    run->running = run->scheduler->pick_next(&run->queue);
    assert(run->running != 0);
    run->scheduler->dequeue(&run->queue, run->running);
    run->running->need_resched = 0;
    run->running_job = job_from_proc(run, run->running);
    assert(run->running_job != 0);
    if (run->running_job->first_start < 0)
        run->running_job->first_start = now;
}

static void
run_mixed(const char *label, struct sched_class *scheduler)
{
    static const int arrival[MIXED_JOBS] = {0, 0, 2, 6, 10};
    static const int burst[MIXED_JOBS] = {12, 4, 8, 2, 10};
    static const int priority[MIXED_JOBS] = {1, 2, 3, 1, 4};
    struct sim_job jobs[MIXED_JOBS];
    struct sim_run run;

    sim_init(&run, scheduler, jobs, MIXED_JOBS);
    for (int i = 0; i < MIXED_JOBS; i++) {
        jobs[i].arrival = arrival[i];
        jobs[i].burst = burst[i];
        jobs[i].remaining = burst[i];
        jobs[i].priority = priority[i];
        jobs[i].proc.lab6_priority = priority[i];
        if (scheduler == &sjf_sched_class)
            challenge1_sjf_set_estimate(&jobs[i].proc, (uint32_t)burst[i]);
    }

    int now = 0;
    int completed = 0;
    while (completed < MIXED_JOBS) {
        for (int i = 0; i < MIXED_JOBS; i++)
            if (jobs[i].arrival == now)
                enqueue_job(&run, &jobs[i]);
        if (run.running == 0)
            dispatch(&run, now);

        assert(run.running_job->remaining > 0);
        run.running_job->remaining--;
        run.running_job->service++;
        scheduler->proc_tick(&run.queue, run.running);

        if (run.running_job->remaining == 0) {
            run.running_job->completion = now + 1;
            run.running = 0;
            run.running_job = 0;
            completed++;
        } else if (run.running->need_resched) {
            enqueue_job(&run, run.running_job);
            run.running = 0;
            run.running_job = 0;
        }
        now++;
    }

    unsigned long completion_sum = 0;
    unsigned long response_sum = 0;
    unsigned long wait_sum = 0;
    unsigned int makespan = 0;
    for (int i = 0; i < MIXED_JOBS; i++) {
        completion_sum += (unsigned int)jobs[i].completion;
        response_sum += (unsigned int)(jobs[i].first_start - jobs[i].arrival);
        wait_sum += (unsigned int)(jobs[i].completion - jobs[i].arrival -
                                   jobs[i].burst);
        if ((unsigned int)jobs[i].completion > makespan)
            makespan = (unsigned int)jobs[i].completion;
    }
    unsigned long throughput = MIXED_JOBS * 1000UL * 1000UL / makespan;
    cprintf("mixed,%s,avg_completion_x100=%lu,avg_response_x100=%lu,"
            "avg_wait_x100=%lu,makespan=%u,jobs_per_1k_x1000=%lu\n",
            label, completion_sum * 100UL / MIXED_JOBS,
            response_sum * 100UL / MIXED_JOBS,
            wait_sum * 100UL / MIXED_JOBS,
            makespan, throughput);
}

static void
run_priority_horizon(const char *label, struct sched_class *scheduler)
{
    static const int priority[PRIORITY_JOBS] = {1, 2, 3, 4};
    struct sim_job jobs[PRIORITY_JOBS];
    struct sim_run run;

    sim_init(&run, scheduler, jobs, PRIORITY_JOBS);
    for (int i = 0; i < PRIORITY_JOBS; i++) {
        jobs[i].arrival = 0;
        jobs[i].burst = 1000;
        jobs[i].remaining = 1000;
        jobs[i].priority = priority[i];
        jobs[i].proc.lab6_priority = priority[i];
        if (scheduler == &sjf_sched_class)
            challenge1_sjf_set_estimate(&jobs[i].proc, 1000);
        enqueue_job(&run, &jobs[i]);
    }

    for (int now = 0; now < PRIORITY_HORIZON; now++) {
        if (run.running == 0)
            dispatch(&run, now);
        run.running_job->remaining--;
        run.running_job->service++;
        scheduler->proc_tick(&run.queue, run.running);
        if (run.running->need_resched) {
            enqueue_job(&run, run.running_job);
            run.running = 0;
            run.running_job = 0;
        }
    }
    cprintf("priority,%s,horizon=%d,p1=%d,p2=%d,p3=%d,p4=%d\n",
            label, PRIORITY_HORIZON, jobs[0].service, jobs[1].service,
            jobs[2].service, jobs[3].service);
}

void
b_sim_main(void)
{
    cprintf("workload,scheduler,metrics\n");
    run_mixed("rr", &default_sched_class);
    run_mixed("fifo", &fifo_sched_class);
    run_mixed("sjf", &sjf_sched_class);
    run_mixed("prr", &prr_sched_class);
    run_priority_horizon("rr", &default_sched_class);
    run_priority_horizon("fifo", &fifo_sched_class);
    run_priority_horizon("sjf", &sjf_sched_class);
    run_priority_horizon("prr", &prr_sched_class);
}
