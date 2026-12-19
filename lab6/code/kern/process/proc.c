#include <proc.h>
#include <kmalloc.h>
#include <string.h>
#include <sync.h>
#include <pmm.h>
#include <error.h>
#include <sched.h>
#include <elf.h>
#include <vmm.h>
#include <trap.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>
#include <challenge2_cfs.h>
#include <sbi.h>

/* ------------- process/thread mechanism design&implementation -------------
(an simplified Linux process/thread mechanism )
introduction:
  ucore implements a simple process/thread mechanism. process contains the independent memory sapce, at least one threads
for execution, the kernel data(for management), processor state (for context switch), files(in lab6), etc. ucore needs to
manage all these details efficiently. In ucore, a thread is just a special kind of process(share process's memory).
------------------------------
process state       :     meaning               -- reason
    PROC_UNINIT     :   uninitialized           -- alloc_proc
    PROC_SLEEPING   :   sleeping                -- try_free_pages, do_wait, do_sleep
    PROC_RUNNABLE   :   runnable(maybe running) -- proc_init, wakeup_proc,
    PROC_ZOMBIE     :   almost dead             -- do_exit

-----------------------------
process state changing:

  alloc_proc                                 RUNNING
      +                                   +--<----<--+
      +                                   + proc_run +
      V                                   +-->---->--+
PROC_UNINIT -- proc_init/wakeup_proc --> PROC_RUNNABLE -- try_free_pages/do_wait/do_sleep --> PROC_SLEEPING --
                                           A      +                                                           +
                                           |      +--- do_exit --> PROC_ZOMBIE                                +
                                           +                                                                  +
                                           -----------------------wakeup_proc----------------------------------
-----------------------------
process relations
parent:           proc->parent  (proc is children)
children:         proc->cptr    (proc is parent)
older sibling:    proc->optr    (proc is younger sibling)
younger sibling:  proc->yptr    (proc is older sibling)
-----------------------------
related syscall for process:
SYS_exit        : process exit,                           -->do_exit
SYS_fork        : create child process, dup mm            -->do_fork-->wakeup_proc
SYS_wait        : wait process                            -->do_wait
SYS_exec        : after fork, process execute a program   -->load a program and refresh the mm
SYS_clone       : create child thread                     -->do_fork-->wakeup_proc
SYS_yield       : process flag itself need resecheduling, -- proc->need_sched=1, then scheduler will rescheule this process
SYS_sleep       : process sleep                           -->do_sleep
SYS_kill        : kill process                            -->do_kill-->proc->flags |= PF_EXITING
                                                                 -->wakeup_proc-->do_wait-->do_exit
SYS_getpid      : get the process's pid

*/

// the process set's list
list_entry_t proc_list;

#define HASH_SHIFT 10
#define HASH_LIST_SIZE (1 << HASH_SHIFT)
#define pid_hashfn(x) (hash32(x, HASH_SHIFT))

// has list for process set based on pid
static list_entry_t hash_list[HASH_LIST_SIZE];

// idle proc
struct proc_struct *idleproc = NULL;
// init proc
struct proc_struct *initproc = NULL;
// current proc
struct proc_struct *current = NULL;

static int nr_process = 0;

void kernel_thread_entry(void);
void forkrets(struct trapframe *tf);
void switch_to(struct context *from, struct context *to);

static struct proc_struct *alloc_proc(void);
static void copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf);
static int init_main(void *arg);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);

//lab6 function1-1 2513613 update alloc_proc 
//lab5 function2 2512558 update alloc_proc
static struct proc_struct *
alloc_proc(void)
{
    struct proc_struct *proc = kmalloc(sizeof(struct proc_struct));
    if (proc != NULL)
    {
        proc->state = PROC_UNINIT;
        proc->pid = -1;
        proc->runs = 0;
        proc->kstack = 0;
        proc->need_resched = 0;
        proc->parent = NULL;
        proc->mm = NULL;
        memset(&(proc->context), 0, sizeof(struct context));
        proc->tf = NULL;
        proc->pgdir = boot_pgdir_pa;
        proc->flags = 0;
        memset(proc->name, 0, sizeof(proc->name));
        proc->exit_code = 0;
        proc->wait_state = 0;
        proc->cptr = proc->yptr = proc->optr = NULL;
        // 初始化节点，首次入队由 wakeup_proc 负责。
        proc->rq = NULL;
        list_init(&proc->run_link);
        proc->time_slice = 0;
        skew_heap_init(&proc->lab6_run_pool);
        proc->lab6_stride = 0;
        proc->lab6_priority = 1;
    }
    return proc;
}

// proc_init - create idleproc and the first kernel thread, initproc
void
proc_init(void)
{
    int i;

    list_init(&proc_list);
    for (i = 0; i < HASH_LIST_SIZE; i++)
    {
        list_init(hash_list + i);
    }

    if ((idleproc = alloc_proc()) == NULL)
    {
        panic("cannot alloc idleproc.\n");
    }
    idleproc->pid = 0;
    idleproc->state = PROC_RUNNABLE;
    idleproc->kstack = (uintptr_t)bootstack;
    idleproc->need_resched = 1;
    set_proc_name(idleproc, "idle");
    nr_process++;

    current = idleproc;
    int pid = kernel_thread(init_main, NULL, 0);
    if (pid <= 0)
    {
        panic("create initproc failed.\n");
    }

    initproc = find_proc(pid);
    set_proc_name(initproc, "init");
}


// set_proc_name - set the name of proc
char *
set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, PROC_NAME_LEN);
}

// get_proc_name - get the name of proc
char *
get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// set_links - set the relation links of process
static void
set_links(struct proc_struct *proc)
{
    list_add(&proc_list, &(proc->list_link));
    proc->yptr = NULL;
    if ((proc->optr = proc->parent->cptr) != NULL)
    {
        proc->optr->yptr = proc;
    }
    proc->parent->cptr = proc;
    nr_process++;
}

// remove_links - clean the relation links of process
static void
remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
    if (proc->yptr != NULL)
    {
        proc->yptr->optr = proc->optr;
    }
    else
    {
        proc->parent->cptr = proc->optr;
    }
    nr_process--;
}

// get_pid - alloc a unique pid for process
static int
get_pid(void)
{
    static_assert(MAX_PID > MAX_PROCESS);
    struct proc_struct *proc;
    list_entry_t *list = &proc_list, *le;
    static int next_safe = MAX_PID, last_pid = MAX_PID;
    if (++last_pid >= MAX_PID)
    {
        last_pid = 1;
        goto inside;
    }
    if (last_pid >= next_safe)
    {
    inside:
        next_safe = MAX_PID;
    repeat:
        le = list;
        while ((le = list_next(le)) != list)
        {
            proc = le2proc(le, list_link);
            if (proc->pid == last_pid)
            {
                if (++last_pid >= next_safe)
                {
                    if (last_pid >= MAX_PID)
                    {
                        last_pid = 1;
                    }
                    next_safe = MAX_PID;
                    goto repeat;
                }
            }
            else if (proc->pid > last_pid && next_safe > proc->pid)
            {
                next_safe = proc->pid;
            }
        }
    }
    return last_pid;
}



// forkret -- the first kernel entry point of a new thread/process
// NOTE: the addr of forkret is setted in copy_thread function
//       after switch_to, the current proc will execute here.
static void
forkret(void)
{
    forkrets(current->tf);
}

// hash_proc - add proc into proc hash_list
static void
hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// unhash_proc - delete proc from proc hash_list
static void
unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// find_proc - find proc frome proc hash_list according to pid
struct proc_struct *
find_proc(int pid)
{
    if (0 < pid && pid < MAX_PID)
    {
        list_entry_t *list = hash_list + pid_hashfn(pid), *le = list;
        while ((le = list_next(le)) != list)
        {
            struct proc_struct *proc = le2proc(le, hash_link);
            if (proc->pid == pid)
            {
                return proc;
            }
        }
    }
    return NULL;
}

//lab5 function2 2512558 update kernel_thread
int
kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)
{
    struct trapframe tf;
    memset(&tf, 0, sizeof(struct trapframe));
    tf.gpr.s0 = (uintptr_t)fn;
    tf.gpr.s1 = (uintptr_t)arg;
    tf.status = (read_csr(sstatus) | SSTATUS_SPP | SSTATUS_SPIE) & ~SSTATUS_SIE;
    tf.epc = (uintptr_t)kernel_thread_entry;
    return do_fork(clone_flags | CLONE_VM, 0, &tf);
}


// setup_kstack - alloc pages with size KSTACKPAGE as process kernel stack
static int
setup_kstack(struct proc_struct *proc)
{
    struct Page *page = alloc_pages(KSTACKPAGE);
    if (page != NULL)
    {
        proc->kstack = (uintptr_t)page2kva(page);
        return 0;
    }
    return -E_NO_MEM;
}

// put_kstack - free the memory space of process kernel stack
static void
put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// setup_pgdir - alloc one page as PDT
static int
setup_pgdir(struct mm_struct *mm)
{
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);

    mm->pgdir = pgdir;
    return 0;
}

// put_pgdir - free the memory space of PDT
static void
put_pgdir(struct mm_struct *mm)
{
    free_page(kva2page(mm->pgdir));
}

//lab5 function3 2513582 update copy_mm
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc) {//clone_flags是创建选项，用来判断是否共享地址空间；proc指向正在创建的子进程。函数返回0表示成功，返回负数表示失败。
    struct mm_struct *old = current->mm, *mm = old;//old指向父进程的地址空间，mm表示准备交给子进程的地址空间。先让mm也指向父地址空间，后面如果需要独立复制，再把它改为新建的地址空间。
    if (old == NULL) {//父进程没有用户地址空间，说明这里走的是内核线程创建路径。子进程也不需要用户地址空间，使用启动时的内核页表，然后返回成功。
        proc->mm = NULL;
        proc->pgdir = boot_pgdir_pa;//boot_pgdir_pa保存启动页表的物理地址。
        return 0;
    }
    if (!(clone_flags & CLONE_VM)) {//检查创建选项里有没有CLONE_VM。CLONE_VM表示共享整个地址空间；这里前面加了取反符号，所以没有这个标志时，进入下面的代码，为子进程建立独立地址空间。
        mm = mm_create();//创建一个新的地址空间管理结构，并让mm指向它。
        if (mm == NULL) return -E_NO_MEM;//申请失败就返回内存不足。此时只是建立管理结构，还没有复制父进程的数据页
        int ret = setup_pgdir(mm);//为新地址空间建立根页表，把结果保存到ret。
        if (ret != 0) { mm_destroy(mm); return ret; }//如果失败，就销毁刚创建的mm并返回错误，避免留下没有用的管理结构
        lock_mm(old);//先锁住父地址空间
        ret = dup_mmap(mm, old);//再调用dup_mmap，把父地址空间old中的虚拟内存区域和页映射复制到子地址空间mm
        unlock_mm(old);//完成后解锁。具体的数据页是立即复制还是采用COW共享，要到dup_mmap调用的copy_range中决定。
        if (ret != 0) {//如果复制中途失败，就清理已经创建的子地址空间。
            exit_mmap(mm);//exit_mmap撤销用户映射并回收相关页面和中间页表
            put_pgdir(mm);//put_pgdir释放根页表
            mm_destroy(mm);//mm_destroy释放虚拟内存区域描述和mm本身，最后返回错误。
            return ret;
        }
    }
    mm_count_inc(mm);//增加这个地址空间的使用计数，表示现在有一个子进程要使用它。如果前面没有CLONE_VM，这里增加的是新mm的计数；如果有CLONE_VM，就跳过整个复制过程，增加父子共享的旧mm的计数。
    proc->mm = mm;//把准备好的地址空间记录到子进程PCB中，之后内核就知道这个子进程使用哪个地址空间。
    proc->pgdir = PADDR(mm->pgdir);//mm->pgdir是内核访问根页表时使用的虚拟地址。PADDR把它转换成物理地址，保存到子进程的pgdir字段，供后续切换页表使用。
    return 0;
}

//lab5 function2 2512558
static void
copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf)
{
    proc->tf = (struct trapframe *)(proc->kstack + KSTACKSIZE) - 1;
    *(proc->tf) = *tf;
    proc->tf->gpr.a0 = 0;
    proc->tf->gpr.sp = (esp == 0) ? (uintptr_t)(proc->tf) : esp;
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)(proc->tf);
}

// do_wait - wait for a zombie child and reclaim its final resources
int
do_wait(int pid, int *code_store)
{
    struct mm_struct *mm = current->mm;
    if (code_store != NULL &&
        !user_mem_check(mm, (uintptr_t)code_store, sizeof(int), 1))
    {
        return -E_INVAL;
    }

    struct proc_struct *proc;
    bool intr_flag, haskid;
repeat:
    haskid = 0;
    if (pid != 0)
    {
        proc = find_proc(pid);
        if (proc != NULL && proc->parent == current)
        {
            haskid = 1;
            if (proc->state == PROC_ZOMBIE)
            {
                goto found;
            }
        }
    }
    else
    {
        proc = current->cptr;
        for (; proc != NULL; proc = proc->optr)
        {
            haskid = 1;
            if (proc->state == PROC_ZOMBIE)
            {
                goto found;
            }
        }
    }

    if (haskid)
    {
        current->state = PROC_SLEEPING;
        current->wait_state = WT_CHILD;
        schedule();
        if (current->flags & PF_EXITING)
        {
            do_exit(-E_KILLED);
        }
        goto repeat;
    }
    return -E_BAD_PROC;

found:
    if (proc == idleproc || proc == initproc)
    {
        panic("wait idleproc or initproc.\n");
    }
    if (code_store != NULL &&
        !copy_to_user(mm, code_store, &(proc->exit_code), sizeof(int)))
    {
        return -E_INVAL;
    }

    local_intr_save(intr_flag);
    {
        unhash_proc(proc);
        remove_links(proc);
    }
    local_intr_restore(intr_flag);
    put_kstack(proc);
    kfree(proc);
    return 0;
}

// B provides copy_thread; keep its forward declaration for C do_fork.
static void copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf);
// A provides alloc_proc.
static struct proc_struct *alloc_proc(void);

//lab5 function3 2513582
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf) {//clone_flags表示创建选项，后面用它判断父子是否共享整个地址空间；stack 表示给子进程设置的栈指针值，普通用户fork传入父进程的用户栈指针；tf指向父进程保存的寄存器现场，用来构造子进程的现场。
    if (nr_process >= MAX_PROCESS) return -E_NO_FREE_PROC;//nr_process 是当前进程数量，MAX_PROCESS是数量上限。这句表示，进程已经达到上限，就停止创建，返回“没有可用进程名额”的错误。
    int ret = -E_NO_MEM;//ret保存处理结果。这里先把ret设成“内存不足”。下一步申请PCB失败的话，就可以直接返回这个错误。
    struct proc_struct *proc = alloc_proc();//调用 alloc_proc()，申请并初始化一个子进程的PCB，也就是进程控制块。PCB记录PID、状态、父进程、内核栈和地址空间等信息。proc保存这个PCB的地址。
    if (proc == NULL) return ret;//NULL表示申请失败，直接返回前面准备的内存不足。
    proc->parent = current;//把子进程的parent成员设为当前父进程，父子关系之后会用于等待、唤醒和退出回收。
    if ((ret = setup_kstack(proc)) != 0) goto bad_proc;//setup_kstack(proc)为子进程分配内核栈。非0表示分配失败，跳到bad_proc，释放已经申请的PCB。
    if ((ret = copy_mm(clone_flags, proc)) != 0) goto bad_stack;//先调用copy_mm，为子进程准备地址空间，再把返回值保存到ret。参数clone_flags决定共享还是复制地址空间，跳到bad_stack释放前面申请的内核栈，再释放PCB。copy_mm内部会清理自己创建失败的地址空间资源。
    copy_thread(proc, stack, tf);//调用copy_thread，为子进程proc准备执行现场。tf提供父进程的寄存器状态，stack提供子进程要使用的栈指针值。
    bool intr_flag;
    local_intr_save(intr_flag);//把当前中断是否开启记录在intr_flag中，然后关闭本地中断。因为下面要把新进程登记到几张管理表中，需要避免登记到一半被中断打断。
    proc->pid = get_pid();
    challenge2_cfs_fork_init(proc);//get_pid找一个没有被占用的进程编号，把它保存到子进程的pid字段中。
    hash_proc(proc);//把子进程登记到PID哈希表里。以后内核拿到一个PID，就可以通过这张表找到对应的进程。
    set_links(proc);//把子进程接入进程链表，并连接到父进程的子进程关系中。这样调度器能遍历到它，父进程也能找到并等待它。
    local_intr_restore(intr_flag);//登记完成，按照intr_flag恢复原来的中断状态。原来开着就重新开启，原来关着就继续关闭。
    wakeup_proc(proc);//把子进程状态改为PROC_RUNNABLE，表示资源已经准备好，可以被调度运行。它什么时候真正执行，由调度器决定。
    return proc->pid;//把新建子进程的编号返回给父进程，表示创建成功。
bad_stack:
    put_kstack(proc);
bad_proc:
    kfree(proc);
    return ret;//这是创建失败后的清理。如果地址空间处理失败，就跳到bad_stack，先释放内核栈，再释放PCB；如果内核栈都没申请成功，就直接跳到bad_proc，只释放PCB。最后返回ret中保存的错误原因。
}


//lab5 function4 2513613
int do_exit(int error_code)
{
    if (current == idleproc || current == initproc)
        panic("idleproc/initproc cannot exit.\n");

    struct mm_struct *mm = current->mm;
    if (mm != NULL) {
        // Never free the active user page table while satp still refers to it.
        write_csr(satp, ((uintptr_t)SATP_MODE_SV39 << 60) |
                        (boot_pgdir_pa >> RISCV_PGSHIFT));
        flush_tlb();
        current->mm = NULL;
        current->pgdir = boot_pgdir_pa;
        if (mm_count_dec(mm) == 0) {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
        }
    }

    bool intr_flag;
    local_intr_save(intr_flag);
    current->state = PROC_ZOMBIE;
    current->exit_code = error_code;
    current->wait_state = 0;
    struct proc_struct *parent = current->parent;
    if (parent->wait_state == WT_CHILD)
        wakeup_proc(parent);

    // Transfer all children, including zombies, to initproc.
    struct proc_struct *child;
    while ((child = current->cptr) != NULL) {
        current->cptr = child->optr;
        if (current->cptr != NULL)
            current->cptr->yptr = NULL;
        child->parent = initproc;
        child->yptr = NULL;
        child->optr = initproc->cptr;
        if (initproc->cptr != NULL)
            initproc->cptr->yptr = child;
        initproc->cptr = child;
        if (child->state == PROC_ZOMBIE && initproc->wait_state == WT_CHILD)
            wakeup_proc(initproc);
    }
    local_intr_restore(intr_flag);
    // The PCB and current kernel stack remain alive until the parent's wait.
    schedule();
    panic("zombie process returned from schedule.\n");
}

int do_yield(void)
{
    current->need_resched = 1;
    return 0;
}

int do_kill(int pid)
{
    bool intr_flag;
    int ret = -E_INVAL;
    local_intr_save(intr_flag);
    struct proc_struct *proc = find_proc(pid);
    if (proc != NULL && proc != idleproc && proc != initproc &&
        proc->state != PROC_ZOMBIE) {
        if (proc->flags & PF_EXITING) {
            ret = -E_KILLED;
        } else {
            proc->flags |= PF_EXITING;
            if (proc->wait_state & WT_INTERRUPTED)
                wakeup_proc(proc);
            ret = 0;
        }
    }
    local_intr_restore(intr_flag);
    return ret;
}


#define __KERNEL_EXECVE(name, binary, size) ({           \
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", \
            current->pid, name);                         \
    kernel_execve(name, binary, (size_t)(size));         \
})

#define KERNEL_EXECVE(x) ({                                    \
    extern unsigned char _binary_obj___user_##x##_out_start[], \
        _binary_obj___user_##x##_out_size[];                   \
    __KERNEL_EXECVE(#x, _binary_obj___user_##x##_out_start,    \
                    _binary_obj___user_##x##_out_size);        \
})

#define __KERNEL_EXECVE2(x, xstart, xsize) ({   \
    extern unsigned char xstart[], xsize[];     \
    __KERNEL_EXECVE(#x, xstart, (size_t)xsize); \
})

#define KERNEL_EXECVE2(x, xstart, xsize) __KERNEL_EXECVE2(x, xstart, xsize)


//lab5 function2 2512558
static int
kernel_execve(const char *name, unsigned char *binary, size_t size)
{
    size_t len = strlen(name);
    int ret = do_execve(name, len, binary, size);
    if (ret == 0)
    {
        /* load_icode prepared current->tf; use the normal trap return path. */
        forkrets(current->tf);
    }
    return ret;
}

// load_icode - load a statically linked ELF image into current's user space
static int
load_icode(unsigned char *binary, size_t size)
{
    if (current->mm != NULL)
    {
        panic("load_icode: current->mm must be empty.\n");
    }
    if (binary == NULL || size < sizeof(struct elfhdr))
    {
        return -E_INVAL_ELF;
    }

    struct elfhdr *elf = (struct elfhdr *)binary;
    if (elf->e_magic != ELF_MAGIC || elf->e_phentsize != sizeof(struct proghdr) ||
        elf->e_phnum == 0 || elf->e_phoff > size ||
        elf->e_phnum > (size - elf->e_phoff) / sizeof(struct proghdr))
    {
        return -E_INVAL_ELF;
    }

    int ret = -E_NO_MEM;
    struct mm_struct *mm = mm_create();
    if (mm == NULL)
    {
        return ret;
    }
    if ((ret = setup_pgdir(mm)) != 0)
    {
        mm_destroy(mm);
        return ret;
    }

    struct proghdr *ph = (struct proghdr *)(binary + elf->e_phoff);
    struct proghdr *ph_end = ph + elf->e_phnum;
    for (; ph < ph_end; ph++)
    {
        if (ph->p_type != ELF_PT_LOAD || ph->p_memsz == 0)
        {
            continue;
        }
        if (ph->p_filesz > ph->p_memsz || ph->p_filesz > size ||
            ph->p_offset > size - ph->p_filesz ||
            ph->p_va < USERBASE || ph->p_va >= USERTOP ||
            ph->p_memsz > USERTOP - ph->p_va)
        {
            ret = -E_INVAL_ELF;
            goto bad_cleanup_mmap;
        }

        uint32_t vm_flags = 0;
        uint32_t perm = PTE_U;
        if (ph->p_flags & ELF_PF_X)
        {
            vm_flags |= VM_EXEC;
            perm |= PTE_X;
        }
        if (ph->p_flags & ELF_PF_W)
        {
            vm_flags |= VM_WRITE;
            perm |= PTE_R | PTE_W;
        }
        if (ph->p_flags & ELF_PF_R)
        {
            vm_flags |= VM_READ;
            perm |= PTE_R;
        }
        if ((perm & (PTE_R | PTE_W | PTE_X)) == 0)
        {
            ret = -E_INVAL_ELF;
            goto bad_cleanup_mmap;
        }
        if ((ret = mm_map(mm, ph->p_va, ph->p_memsz, vm_flags, NULL)) != 0)
        {
            goto bad_cleanup_mmap;
        }

        uintptr_t start = ph->p_va;
        uintptr_t file_end = ph->p_va + ph->p_filesz;
        uintptr_t mem_end = ph->p_va + ph->p_memsz;
        unsigned char *from = binary + ph->p_offset;
        while (start < file_end)
        {
            uintptr_t la = ROUNDDOWN(start, PGSIZE);
            struct Page *page = pgdir_alloc_page(mm->pgdir, la, perm);
            if (page == NULL)
            {
                ret = -E_NO_MEM;
                goto bad_cleanup_mmap;
            }
            size_t off = PGOFF(start);
            size_t n = PGSIZE - off;
            if (n > file_end - start)
            {
                n = file_end - start;
            }
            memcpy(page2kva(page) + off, from, n);
            start += n;
            from += n;
        }

        while (start < mem_end)
        {
            uintptr_t la = ROUNDDOWN(start, PGSIZE);
            struct Page *page = get_page(mm->pgdir, la, NULL);
            if (page == NULL)
            {
                page = pgdir_alloc_page(mm->pgdir, la, perm);
            }
            if (page == NULL)
            {
                ret = -E_NO_MEM;
                goto bad_cleanup_mmap;
            }
            size_t off = PGOFF(start);
            size_t n = PGSIZE - off;
            if (n > mem_end - start)
            {
                n = mem_end - start;
            }
            memset(page2kva(page) + off, 0, n);
            start += n;
        }
    }

    uint32_t stack_flags = VM_READ | VM_WRITE | VM_STACK;
    if ((ret = mm_map(mm, USTACKTOP - USTACKSIZE, USTACKSIZE,
                      stack_flags, NULL)) != 0)
    {
        goto bad_cleanup_mmap;
    }
    for (int i = 1; i <= 4; i++)
    {
        if (pgdir_alloc_page(mm->pgdir, USTACKTOP - i * PGSIZE,
                             PTE_U | PTE_R | PTE_W) == NULL)
        {
            ret = -E_NO_MEM;
            goto bad_cleanup_mmap;
        }
    }

    mm_count_inc(mm);
    current->mm = mm;
    current->pgdir = PADDR(mm->pgdir);
    write_csr(satp, ((uintptr_t)SATP_MODE_SV39 << 60) |
                        (current->pgdir >> RISCV_PGSHIFT));
    flush_tlb();

    struct trapframe *tf = current->tf;
    assert(tf != NULL);
    memset(tf, 0, sizeof(struct trapframe));
    tf->status = (read_csr(sstatus) | SSTATUS_SPIE) &
                 ~(SSTATUS_SPP | SSTATUS_SIE);
    tf->epc = elf->e_entry;
    tf->gpr.sp = USTACKTOP;
    return 0;

bad_cleanup_mmap:
    exit_mmap(mm);
    put_pgdir(mm);
    mm_destroy(mm);
    return ret;
}

// do_execve - replace current's address space with a new ELF image
int
do_execve(const char *name, size_t len, unsigned char *binary, size_t size)
{
    struct mm_struct *mm = current->mm;
    if (name == NULL || !user_mem_check(mm, (uintptr_t)name, len, 0))
    {
        return -E_INVAL;
    }
    if (len > PROC_NAME_LEN)
    {
        len = PROC_NAME_LEN;
    }

    char local_name[PROC_NAME_LEN + 1];
    memset(local_name, 0, sizeof(local_name));
    memcpy(local_name, name, len);

    // A/B exec interface fix 2513613: user ELF bytes must outlive old mm.
    // sys_exec checks VMA and present/readable PTEs before entering this path.
    unsigned char *staged_binary = NULL;
    if (mm != NULL) {
        if (size == 0 || (staged_binary = kmalloc(size)) == NULL)
            return -E_NO_MEM;
        memcpy(staged_binary, binary, size);
        binary = staged_binary;
    }

    if (mm != NULL)
    {
        write_csr(satp, ((uintptr_t)SATP_MODE_SV39 << 60) |
                            (boot_pgdir_pa >> RISCV_PGSHIFT));
        flush_tlb();
        if (mm_count_dec(mm) == 0)
        {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
        }
        current->mm = NULL;
        current->pgdir = boot_pgdir_pa;
    }

    int ret = load_icode(binary, size);
    if (staged_binary != NULL)
        kfree(staged_binary);
    if (ret != 0)
    {
        do_exit(ret);
        return ret;
    }
    set_proc_name(current, local_name);
    return 0;
}

// user_main - transition the first user process into user mode
static int
user_main(void *arg)
{
#ifdef TEST
    KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#else
    KERNEL_EXECVE(priority);
#endif
    panic("user_main execve failed.\n");
}

// init_main - create user_main and wait for the user process tree to finish
static int
init_main(void *arg)
{
    size_t nr_free_pages_store = nr_free_pages();
    size_t kernel_allocated_store = kallocated();

    int pid = kernel_thread(user_main, NULL, 0);
    if (pid <= 0)
    {
        panic("create user_main failed.\n");
    }

    while (do_wait(0, NULL) == 0)
    {
        schedule();
    }

    cprintf("all user-mode processes have quit.\n");
    assert(initproc->cptr == NULL && initproc->yptr == NULL &&
           initproc->optr == NULL);
    assert(nr_process == 2);
    assert(list_next(&proc_list) == &(initproc->list_link));
    assert(list_prev(&proc_list) == &(initproc->list_link));
    assert(nr_free_pages() == nr_free_pages_store);
    assert(kallocated() == kernel_allocated_store);
    cprintf("init check memory pass.\n");
    // All children have been reaped and the memory checks passed.
    sbi_shutdown();
    panic("SBI shutdown returned");
}

// cpu_idle - idle process asks the scheduler for work when necessary
void
cpu_idle(void)
{
    while (1)
    {
        if (current->need_resched)
        {
            schedule();
        }
    }
}

// proc_run - switch current, page table and saved execution context
void
proc_run(struct proc_struct *proc)
{
    if (proc != current)
    {
        bool intr_flag;
        struct proc_struct *prev = current, *next = proc;
        local_intr_save(intr_flag);
        {
            current = proc;
            write_csr(satp, ((uintptr_t)SATP_MODE_SV39 << 60) |
                                (proc->pgdir >> RISCV_PGSHIFT));
            flush_tlb();
            switch_to(&(prev->context), &(next->context));
        }
        local_intr_restore(intr_flag);
    }
}


// For lab6, set the process's priority (bigger value will get more CPU time)
void lab6_set_priority(uint32_t priority)
{
    cprintf("set priority to %d\n", priority);
    if (priority == 0)
        current->lab6_priority = 1;
    else
        current->lab6_priority = priority;
}
