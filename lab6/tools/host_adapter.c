/* Host-only output adapter. Compiled separately with system headers.
 * The schedulers, PCB, list and skew heap use the unmodified kernel headers. */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

void stride_c_selftest(void);
void challenge2_cfs_selftest(void);

int cprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int result = vprintf(fmt, ap);
    va_end(ap);
    return result;
}

void __attribute__((noreturn)) __panic(const char *file, int line, const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "PANIC %s:%d: ", file, line);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}

int main(void)
{
    stride_c_selftest();
    challenge2_cfs_selftest();
    puts("[C scheduler interface suite] PASS (host callbacks; QEMU still required)");
    return 0;
}
