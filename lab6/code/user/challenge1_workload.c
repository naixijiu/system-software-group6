#include <ulib.h>
#include <stdio.h>

/*
 * B (2512558): deterministic finite workload for RR/FIFO/SJF/Priority RR.
 *
 * Five children share an absolute start barrier, receive priorities 1..5,
 * and perform exactly the same amount of arithmetic.  A child exits with
 * response and completion milliseconds packed into its status:
 *   bits 31..16: completion time from the common start barrier
 *   bits 15..0 : first-dispatch response time from the barrier
 *
 * SJF has no user-space burst-estimate interface.  Its PCB estimates
 * therefore remain at zero and equal-estimate ties follow FIFO order.
 */
#define TASKS 5
#define WORK_UNITS 1000000
#define WORK_ROUND 50

static int pids[TASKS];

static unsigned int
do_work(void)
{
    volatile unsigned int value = 2463534242U;
    for (unsigned int unit = 0; unit < WORK_UNITS; unit++) {
        for (unsigned int round = 0; round < WORK_ROUND; round++)
            value = value * 1664525U + 1013904223U;
    }
    return value;
}

int
main(void)
{
    unsigned int start = gettime_msec() + 1200;

    cprintf("[B QEMU] start barrier=%u tasks=%d work_units=%d rounds=%d\n",
            start, TASKS, WORK_UNITS, WORK_ROUND);

    for (int i = 0; i < TASKS; i++) {
        pids[i] = fork();
        if (pids[i] == 0) {
            lab6_setpriority(i + 1);
            while ((int)(gettime_msec() - start) < 0)
                yield();

            unsigned int response = gettime_msec() - start;
            volatile unsigned int result = do_work();
            unsigned int completion = gettime_msec() - start;

            if (completion > 0xffffU)
                panic("challenge1_workload completion overflow");
            exit((int)((completion << 16) | response));
            (void)result;
        }
        if (pids[i] < 0) {
            for (int j = 0; j < i; j++)
                kill(pids[j]);
            panic("challenge1_workload fork failed at %d", i);
        }
    }

    unsigned int completion_sum = 0;
    unsigned int response_sum = 0;
    unsigned int makespan = 0;
    for (int i = 0; i < TASKS; i++) {
        int status = -1;
        if (waitpid(pids[i], &status) != 0)
            panic("challenge1_workload wait failed at %d", i);

        unsigned int packed = (unsigned int)status;
        unsigned int response = packed & 0xffffU;
        unsigned int completion = packed >> 16;
        if (completion < response)
            panic("challenge1_workload invalid timing at %d", i);

        cprintf("[B QEMU] task=%d priority=%d response_ms=%u completion_ms=%u\n",
                i, i + 1, response, completion);
        response_sum += response;
        completion_sum += completion;
        if (completion > makespan)
            makespan = completion;
    }

    unsigned int throughput =
        TASKS * 1000U * 1000U / (makespan == 0 ? 1 : makespan);
    cprintf("[B QEMU] SUMMARY tasks=%d makespan_ms=%u "
            "avg_response_x100=%u avg_completion_x100=%u "
            "jobs_per_1000ms_x1000=%u\n",
            TASKS, makespan, response_sum * 100U / TASKS,
            completion_sum * 100U / TASKS, throughput);
    return 0;
}
