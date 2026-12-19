#include <ulib.h>
#include <stdio.h>

/* C: 2513582. Identical work, absolute common deadline, linear weights 1..5.
 * acc is a throughput proxy, NOT an exact CPU-time measurement. */
#define CHILDREN 5
static int pids[CHILDREN];

int main(void)
{
    unsigned int start = gettime_msec() + 500;
    unsigned int end = start + 5000;
    lab6_setpriority(6);
    for (int i = 0; i < CHILDREN; i++) {
        pids[i] = fork();
        if (pids[i] == 0) {
            lab6_setpriority(i + 1);
            while ((int)(gettime_msec() - start) < 0) yield();
            unsigned int count = 0;
            volatile unsigned int value = 1;
            while ((int)(gettime_msec() - end) < 0) {
                for (int k = 0; k < 1000; k++) value = value * 1664525U + 1013904223U;
                count++;
            }
            // Exit code stores exact count only within signed-int capacity.
            if (count > 0x7fffffffU) panic("fair counter overflow");
            exit((int)count);
        }
        if (pids[i] < 0) {
            for (int j = 0; j < i; j++) kill(pids[j]);
            panic("fair fork failed at %d", i);
        }
    }
    for (int i = 0; i < CHILDREN; i++) {
        int count = -1;
        assert(waitpid(pids[i], &count) == 0 && count > 0);
        cprintf("[C FAIR] weight=%d count=%d start=%u end=%u\n", i + 1, count, start, end);
    }
    cprintf("[C FAIR] complete\n");
    return 0;
}
