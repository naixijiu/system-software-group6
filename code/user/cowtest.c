/* Challenge 1 user integration test, 2513582.
 * Requires actual A/B implementations and cow_resolve trap integration.
 * Physical sharing/refcount evidence must be collected after team integration. */
#include <stdio.h>
#include <ulib.h>
#include <error.h>

static volatile int value = 11;
static volatile unsigned char cross[3 * 4096] __attribute__((aligned(4096)));
static const unsigned char readonly_probe[4096]
    __attribute__((aligned(4096))) = {'R'};

int main(void) {
    cross[4095] = 7;
    cross[4096] = 9;
    int pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        assert(value == 11 && cross[4095] == 7 && cross[4096] == 9);
        value = 33;
        cross[4095] = 17;
        cross[4096] = 19;
        int grand = fork();
        assert(grand >= 0);
        if (grand == 0) {
            assert(value == 33 && cross[4095] == 17 && cross[4096] == 19);
            value = 55;
            cross[4096] = 29;
            exit(21);
        }
        value = 44;
        int status = -1;
        assert(waitpid(grand, &status) == 0 && status == 21);
        assert(value == 44 && cross[4095] == 17 && cross[4096] == 19);
        exit(31);
    }
    value = 22;
    int status = -1;
    assert(waitpid(pid, &status) == 0 && status == 31);
    assert(value == 22 && cross[4095] == 7 && cross[4096] == 9);
    cprintf("cowtest: parent/child/nested-fork/page-boundary isolation pass.\n");
    // Repeated fork/wait also exercises last-owner write recovery and cleanup.
    for (int n = 0; n < 32; n++) {
        value = 100 + n;
        pid = fork();
        assert(pid >= 0);
        if (pid == 0) {
            assert(value == 100 + n);
            value = -n;
            exit(n);
        }
        assert(waitpid(pid, &status) == 0 && status == n);
        assert(value == 100 + n);
    }
    assert(wait() != 0);
    cprintf("cowtest: repeated fork/wait/content isolation pass.\n");
    // Deliberate hardware store to a genuinely read-only ELF segment.
    // Assembly prevents optimization of an intentional invalid C memory write.
    pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        cprintf("cowtest: attempting read-only write at %p.\n", readonly_probe);
        asm volatile("sb %1, 0(%0)" : : "r"(readonly_probe), "r"('X') : "memory");
        exit(0); // Reaching this means the write was incorrectly accepted.
    }
    assert(waitpid(pid, &status) == 0);
    assert(status == -E_KILLED);
    assert(*(volatile const unsigned char *)readonly_probe == 'R');
    cprintf("cowtest: true read-only write rejected, child status=%d, parent byte=R.\n", status);
    cprintf("cowtest pass.\n");
    return 0;
}
