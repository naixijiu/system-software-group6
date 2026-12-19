/* Host output/panic adapter for B's production scheduler callbacks. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

void challenge1_b_selftest(void);

int
cprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int result = vprintf(fmt, ap);
    va_end(ap);
    return result;
}

void __attribute__((noreturn))
__panic(const char *file, int line, const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "PANIC %s:%d: ", file, line);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}

int
main(void)
{
    challenge1_b_selftest();
    puts("[B host suite] PASS (production callbacks; QEMU still required)");
    return 0;
}
