/* A integration boundary tests, 2513613. */
#include <stdio.h>
#include <ulib.h>
#include <error.h>
#include <unistd.h>

static int raw_call(uint64_t number, uint64_t p1, uint64_t p2,
                    uint64_t p3, uint64_t p4)
{
    register uint64_t a0 asm("a0") = number;
    register uint64_t a1 asm("a1") = p1;
    register uint64_t a2 asm("a2") = p2;
    register uint64_t a3 asm("a3") = p3;
    register uint64_t a4 asm("a4") = p4;
    register uint64_t a5 asm("a5") = 0;
    asm volatile("ecall" : "+r"(a0)
                 : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5)
                 : "memory");
    return (int)a0;
}

int main(void)
{
    assert(raw_call((uint64_t)-1, 0, 0, 0, 0) == -E_INVAL);
    assert(raw_call(0, 0, 0, 0, 0) == -E_INVAL);
    assert(raw_call(SYS_clone, 0, 0, 0, 0) == -E_INVAL);
    assert(kill(0) == -E_INVAL && kill(1) == -E_INVAL);
    assert(kill(-1) == -E_INVAL);
    assert(raw_call(SYS_exec, 0, 8, 0, 4096) == -E_INVAL);
    int pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        static unsigned char invalid_elf[5000];
        static const char name[] = "badelf";
        raw_call(SYS_exec, (uintptr_t)name, sizeof(name) - 1,
                 (uintptr_t)invalid_elf, sizeof(invalid_elf));
        panic("malformed exec must exit");
    }
    int status = 0;
    assert(waitpid(pid, &status) == 0 && status == -E_INVAL_ELF);
    cprintf("a_syscall_test: invalid numbers/pointers/protected PIDs/exec cleanup pass.\n");
    return 0;
}
