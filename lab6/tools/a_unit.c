#include <proc.h>
#include <string.h>
#include <riscv.h>
#include <error.h>
static int enabled = 1, switches, events, ticks;
#define local_intr_save(flag) do { (flag)=enabled; enabled=0; } while(0)
#define local_intr_restore(flag) do { enabled=(flag); } while(0)
struct proc_struct *current, *idleproc;
#include "sched.c"
void __warn(const char *file, int line, const char *fmt, ...) { panic("unexpected warning"); }
void proc_run(struct proc_struct *p) {
    assert(!enabled && p != current && !p->rq);
    switches++;
    current=p;
}
static struct proc_struct pool[3];
static int used;
static void *kmalloc(size_t n) {
    assert(n==sizeof(pool[0]));
    return used<3 ? &pool[used++] : NULL;
}
static uintptr_t boot_pgdir_pa=4096;
#include "alloc.inc"
#define clock_set_next_event() (++events)
#undef clear_csr
#define clear_csr(a,b) ((void)0)
void print_trapframe(struct trapframe *tf) { (void)tf; }
#include "irq.inc"
static int syscalls_seen, faults, exit_status, fault_result;
static void syscall(void) { syscalls_seen++; }
static int cow_resolve(struct mm_struct *mm, uintptr_t va) { assert(mm==current->mm && va==123); faults++; return fault_result; }
#include "exception.inc"
bool trap_in_kernel(struct trapframe *tf) { return !!(tf->status & SSTATUS_SPP); }
static void trap_dispatch(struct trapframe *tf) { interrupt_handler(tf); }
int do_exit(int code) { exit_status=code; return 0; }
#include "trap.inc"
int main(void) {
    memset(pool,0xa5,sizeof(pool));
    sched_init();
    struct trapframe timer={.cause=((uintptr_t)1<<63)|IRQ_S_TIMER};
    trap(&timer);
    assert(ticks==1 && events==1);
    idleproc=current=alloc_proc();
    struct proc_struct *a=alloc_proc(), *b=alloc_proc();
    assert(!alloc_proc());
    assert(a && b && !a->rq && list_empty(&a->run_link) && !a->time_slice);
    assert(!a->lab6_run_pool.left && !a->lab6_run_pool.right && !a->lab6_run_pool.parent);
    assert(a->lab6_priority==1 && !a->lab6_stride && !rq->proc_num);
    idleproc->state=PROC_RUNNABLE;
    timer.status=SSTATUS_SPP;
    trap(&timer);
    assert(current->need_resched && ticks==2 && events==2);
    schedule();
    assert(current==idleproc && !switches && !rq->proc_num && enabled);
    a->pid=1; b->pid=2;
    struct trapframe exc={.cause=CAUSE_USER_ECALL, .epc=64};
    exception_handler(&exc);
    assert(syscalls_seen==1 && exc.epc==68);
    current->mm=(struct mm_struct *)pool;
    exc.cause=CAUSE_STORE_PAGE_FAULT; exc.tval=123;
    exception_handler(&exc);
    assert(faults==1 && !exit_status && exc.epc==68);
    fault_result=-E_INVAL; exception_handler(&exc);
    assert(faults==2 && exit_status==-E_KILLED);
    current->mm=NULL; exit_status=0;
    cprintf("PASS host: ecall and COW exception routing (mock callbacks)\n");
    wakeup_proc(a); schedule();
    assert(current==a && !a->rq && switches==1);
    for(int i=0;i<MAX_TIME_SLICE;i++) trap(&timer);
    assert(a->need_resched && !a->time_slice && a->runs==1);
    schedule();
    assert(!a->need_resched && a->runs==2 && switches==1);
    wakeup_proc(b);
    timer.status=0;
    // A late arrival may need a second slice across uint32 wrap.
    int delay=0;
    while(current==a && delay<2*MAX_TIME_SLICE) { trap(&timer); delay++; }
    cprintf("late arrival wait=%d ticks, previous runs=%d\n",delay,a->runs);
    assert(current==b && switches==2 && a->rq==rq && rq->proc_num==1);
    b->state=PROC_SLEEPING;
    enabled=0;
    schedule();
    assert(!enabled && current==a && !b->rq && !rq->proc_num);
    a->state=PROC_SLEEPING;
    schedule();
    assert(current==idleproc && !rq->proc_num && events==ticks);
    cprintf("PASS host: PCB, timer (%d ticks), trap return, wakeup, reschedule, block, idle, IRQ restore\n",ticks);
}
