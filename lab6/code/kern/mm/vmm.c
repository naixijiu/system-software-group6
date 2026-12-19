#include <vmm.h>
#include <sync.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#include <error.h>
#include <pmm.h>
#include <riscv.h>
#include <kmalloc.h>
#include <riscv.h>

/*
  vmm design include two parts: mm_struct (mm) & vma_struct (vma)
  mm is the memory manager for the set of continuous virtual memory
  area which have the same PDT. vma is a continuous virtual memory area.
  There a linear link list for vma & a redblack link list for vma in mm.
---------------
  mm related functions:
   golbal functions
     struct mm_struct * mm_create(void)
     void mm_destroy(struct mm_struct *mm)
     int do_pgfault(struct mm_struct *mm, uint32_t error_code, uintptr_t addr)
--------------
  vma related functions:
   global functions
     struct vma_struct * vma_create (uintptr_t vm_start, uintptr_t vm_end,...)
     void insert_vma_struct(struct mm_struct *mm, struct vma_struct *vma)
     struct vma_struct * find_vma(struct mm_struct *mm, uintptr_t addr)
   local functions
     inline void check_vma_overlap(struct vma_struct *prev, struct vma_struct *next)
---------------
   check correctness functions
     void check_vmm(void);
     void check_vma_struct(void);
     void check_pgfault(void);
*/

static void check_vmm(void);
static void check_vma_struct(void);

// mm_create -  alloc a mm_struct & initialize it.
struct mm_struct *
mm_create(void)
{
    struct mm_struct *mm = kmalloc(sizeof(struct mm_struct));

    if (mm != NULL)
    {
        list_init(&(mm->mmap_list));
        mm->mmap_cache = NULL;
        mm->pgdir = NULL;
        mm->map_count = 0;

        mm->sm_priv = NULL;

        set_mm_count(mm, 0);
        lock_init(&(mm->mm_lock));
    }
    return mm;
}

// vma_create - alloc a vma_struct & initialize it. (addr range: vm_start~vm_end)
struct vma_struct *
vma_create(uintptr_t vm_start, uintptr_t vm_end, uint32_t vm_flags)
{
    struct vma_struct *vma = kmalloc(sizeof(struct vma_struct));

    if (vma != NULL)
    {
        vma->vm_start = vm_start;
        vma->vm_end = vm_end;
        vma->vm_flags = vm_flags;
    }
    return vma;
}

// find_vma - find a vma  (vma->vm_start <= addr <= vma_vm_end)
struct vma_struct *
find_vma(struct mm_struct *mm, uintptr_t addr)
{
    struct vma_struct *vma = NULL;
    if (mm != NULL)
    {
        vma = mm->mmap_cache;
        if (!(vma != NULL && vma->vm_start <= addr && vma->vm_end > addr))
        {
            bool found = 0;
            list_entry_t *list = &(mm->mmap_list), *le = list;
            while ((le = list_next(le)) != list)
            {
                vma = le2vma(le, list_link);
                if (vma->vm_start <= addr && addr < vma->vm_end)
                {
                    found = 1;
                    break;
                }
            }
            if (!found)
            {
                vma = NULL;
            }
        }
        if (vma != NULL)
        {
            mm->mmap_cache = vma;
        }
    }
    return vma;
}

// check_vma_overlap - check if vma1 overlaps vma2 ?
static inline void
check_vma_overlap(struct vma_struct *prev, struct vma_struct *next)
{
    assert(prev->vm_start < prev->vm_end);
    assert(prev->vm_end <= next->vm_start);
    assert(next->vm_start < next->vm_end);
}

// insert_vma_struct -insert vma in mm's list link
void insert_vma_struct(struct mm_struct *mm, struct vma_struct *vma)
{
    assert(vma->vm_start < vma->vm_end);
    list_entry_t *list = &(mm->mmap_list);
    list_entry_t *le_prev = list, *le_next;

    list_entry_t *le = list;
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *mmap_prev = le2vma(le, list_link);
        if (mmap_prev->vm_start > vma->vm_start)
        {
            break;
        }
        le_prev = le;
    }

    le_next = list_next(le_prev);

    /* check overlap */
    if (le_prev != list)
    {
        check_vma_overlap(le2vma(le_prev, list_link), vma);
    }
    if (le_next != list)
    {
        check_vma_overlap(vma, le2vma(le_next, list_link));
    }

    vma->vm_mm = mm;
    list_add_after(le_prev, &(vma->list_link));

    mm->map_count++;
}

// mm_destroy - free mm and mm internal fields
void mm_destroy(struct mm_struct *mm)
{
    assert(mm_count(mm) == 0);

    list_entry_t *list = &(mm->mmap_list), *le;
    while ((le = list_next(list)) != list)
    {
        list_del(le);
        kfree(le2vma(le, list_link)); // kfree vma
    }
    kfree(mm); // kfree mm
    mm = NULL;
}

int mm_map(struct mm_struct *mm, uintptr_t addr, size_t len, uint32_t vm_flags,
           struct vma_struct **vma_store)
{
    uintptr_t start = ROUNDDOWN(addr, PGSIZE), end = ROUNDUP(addr + len, PGSIZE);
    if (!USER_ACCESS(start, end))
    {
        return -E_INVAL;
    }

    assert(mm != NULL);

    int ret = -E_INVAL;

    struct vma_struct *vma;
    if ((vma = find_vma(mm, start)) != NULL && end > vma->vm_start)
    {
        goto out;
    }
    ret = -E_NO_MEM;

    if ((vma = vma_create(start, end, vm_flags)) == NULL)
    {
        goto out;
    }
    insert_vma_struct(mm, vma);
    if (vma_store != NULL)
    {
        *vma_store = vma;
    }
    ret = 0;

out:
    return ret;
}

//lab5 function3 2513582
int dup_mmap(struct mm_struct *to, struct mm_struct *from) {//to指向子进程的新地址空间，from指向父进程的原地址空间。函数负责复制父进程的各个虚拟内存区域，并调用copy_range处理区域内的页映射。
    assert(to != from && to->pgdir != NULL && from->pgdir != NULL);//检查父子地址空间必须是两个不同的对象，而且双方根页表都已建立。assert是断言，条件不成立就停止执行，说明调用前的准备有问题。
    assert(list_empty(&to->mmap_list));//检查子进程的VMA链表为空。因为这里要向新地址空间复制区域，子进程不应该已经有自己的区域。
    list_entry_t *le;//声明链表节点指针le，接下来用它依次访问父进程的各个VMA。
    for (le = list_next(&from->mmap_list); le != &from->mmap_list; le = list_next(le)) {//从父进程VMA链表的第一个节点开始，每次移动到下一个节点。mmap_list是循环链表的表头，走回表头说明所有区域都遍历完了。
        struct vma_struct *src = le2vma(le, list_link);//le只指向VMA内部的链表节点，le2vma根据这个节点找到它所属的完整VMA结构，保存到src。src就是当前要复制的父进程内存区域。
        struct vma_struct *dst = vma_create(src->vm_start, src->vm_end, src->vm_flags);//为子进程创建一个新VMA，保存到dst。三个参数分别是父区域的起始地址、结束地址和权限标志，因此新区域与父区域具有相同的范围和权限。这一步建立区域描述，实际页面由后面的copy_range处理。
        if (dst == NULL) return -E_NO_MEM;//如果新VMA申请失败，就返回内存不足，让上层copy_mm执行清理。
        /* Register first so the caller can clean partial page-table creation. */
        insert_vma_struct(to, dst);//把新VMA登记到子进程的区域链表中。先登记再复制页面，是为了后面复制失败时，清理函数能通过这个区域找到已经创建的映射和页表。
        int ret = copy_range(to->pgdir, from->pgdir,
                             src->vm_start, src->vm_end, LAB5_USE_COW);//调用copy_range，处理当前区域的页映射。前两个参数分别是子、父根页表，中间两个参数限定本次处理的地址范围，最后的LAB5_USE_COW决定采用COW共享还是立即复制数据页。处理结果保存到ret。
        if (ret != 0) return ret;//如果当前区域处理失败，立即把错误返回给copy_mm，由它统一清理子地址空间。成功则进入下一轮循环，继续处理父进程的下一个区域。
    }
    return 0;
}

int cow_resolve(struct mm_struct *mm, uintptr_t addr) {//mm指向需要处理的地址空间，addr是准备写入的用户虚拟地址。函数成功时返回0，失败时返回错误码。
    if (mm == NULL || !user_mem_check(mm, addr, 1, 1)) return -E_INVAL;//检查地址空间是否存在，以及addr所在区域是否允许用户写入。user_mem_check的两个1分别表示检查1个字节、要求具有写权限。这里检查的是区域的逻辑权限，COW页虽然暂时没有硬件写权限，但所属区域仍然可以是可写的。
    bool intr_flag;
    local_intr_save(intr_flag);//保存原中断状态并关闭本地中断，保护接下来的页表和引用计数操作。
    uintptr_t va = ROUNDDOWN(addr, PGSIZE);//把addr向下对齐到所在页面的起始地址，保存到va。例如addr是0x801123，对齐后va就是0x801000。因为后面要修改整页的映射。
    pte_t *pte = get_pte(mm->pgdir, va, 0);//在mm的页表中查找va对应的叶子页表项，pte指向该项。最后的0表示只查找，不创建缺失的页表。
    int ret = -E_INVAL;//先把返回值设为参数或映射无效。后面的检查不通过时，直接使用这个错误码；只有处理成功，才改成0。
    if (pte == NULL || (*pte & (PTE_V | PTE_U | PTE_COW)) !=
                              (PTE_V | PTE_U | PTE_COW) ||
        !(*pte & PTE_R) || (*pte & PTE_W)) goto out;//检查当前映射是否符合COW处理条件：页表项存在，V、U、COW三个位全部设置，允许读，并且当前不允许直接写。任何条件不满足，就跳到out恢复中断并返回错误。这样可以避免把普通非法访问当作COW处理。
    struct Page *old = pte2page(*pte);//根据页表项找到旧物理页的Page描述结构，保存到old，后面通过它获取页面内容和引用计数。
    assert(page_ref(old) > 0);//确认旧页的引用计数大于0。因为当前存在指向它的有效映射，引用数就不应该为0，否则说明内存管理状态有错误。
    uint32_t perm = ((*pte & (PTE_USER | PTE_A | PTE_D | PTE_SOFT)) |
                      PTE_W | PTE_A | PTE_D) & ~PTE_COW;//准备处理完成后的页权限：保留需要的原标志，设置W使页面可写，设置A和D表示已访问、已修改，最后清除COW标记。此时只是计算新权限，尚未修改页表。
    if (page_ref(old) == 1) {//如果引用计数等于1，说明旧页只剩当前映射持有，已经没有其他共享者，可以直接恢复写权限。
        *pte = pte_create(page2ppn(old), perm);//page2ppn取得旧物理页的页号，pte_create用这个页号和新权限生成页表项，再写回原位置。页面仍然指向原来的物理页，只更新权限。
        tlb_invalidate(mm->pgdir, va);
        ret = 0;//使va对应的旧TLB翻译失效，让CPU之后使用新的写权限，并把返回值设为0，表示处理成功。
    } else {
        struct Page *copy = alloc_page();//引用数大于1，说明旧页仍被其他映射共享。申请一个新物理页，让当前写入方使用独立页面。
        if (copy == NULL) { ret = -E_NO_MEM; goto out; }//申请失败就记录内存不足，跳到out返回。此时还没有修改原页表或旧页引用计数，所以原映射仍然有效。
        memcpy(page2kva(copy), page2kva(old), PGSIZE);//把旧页的整页内容复制到新页。page2kva把Page描述转换成内核可访问的地址，copy是目标页，old是来源页，PGSIZE是复制的字节数。
        ret = page_insert(mm->pgdir, copy, va, perm);//把当前地址空间中的va改为映射到新页copy，并使用可写的新权限。page_insert同时增加新页引用、减少旧页引用并刷新TLB，其他进程仍然映射旧页。
        if (ret != 0) free_page(copy);//如果新映射建立失败，就释放刚申请的新页，避免内存泄漏。
    }
out:
    local_intr_restore(intr_flag);
    return ret;//out是统一的结束位置。成功或失败都要恢复进入前的中断状态，再返回处理结果。
}

void exit_mmap(struct mm_struct *mm)
{
    assert(mm != NULL && mm_count(mm) == 0);
    pde_t *pgdir = mm->pgdir;
    list_entry_t *list = &(mm->mmap_list), *le = list;
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *vma = le2vma(le, list_link);
        unmap_range(pgdir, vma->vm_start, vma->vm_end);
    }
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *vma = le2vma(le, list_link);
        exit_range(pgdir, vma->vm_start, vma->vm_end);
    }
}

bool copy_from_user(struct mm_struct *mm, void *dst, const void *src, size_t len, bool writable)
{
    if (!user_mem_check(mm, (uintptr_t)src, len, writable))
    {
        return 0;
    }
    if (mm == NULL) { memcpy(dst, src, len); return 1; }
    bool intr_flag;
    local_intr_save(intr_flag);
    bool ok = 1;
    uintptr_t addr = (uintptr_t)src;
    char *out = dst;
    while (len != 0) {
        pte_t *pte = get_pte(mm->pgdir, addr, 0);
        if (pte == NULL || (*pte & (PTE_V | PTE_U | PTE_R)) !=
                                   (PTE_V | PTE_U | PTE_R)) { ok = 0; break; }
        size_t n = PGSIZE - PGOFF(addr);
        if (n > len) n = len;
        memcpy(out, (char *)page2kva(pte2page(*pte)) + PGOFF(addr), n);
        addr += n; out += n; len -= n;
    }
    local_intr_restore(intr_flag);
    return ok;
}

bool copy_to_user(struct mm_struct *mm, void *dst, const void *src, size_t len)//mm是目标地址所属的地址空间，dst是写入位置，src是数据来源，len是复制字节数。返回1表示成功，0表示失败。
{
    if (!user_mem_check(mm, (uintptr_t)dst, len, 1))//检查从dst开始的len个字节是否位于允许写入的区域。最后的1表示要求写权限，检查失败就返回0，避免写入非法地址。
    {
        return 0;
    }
    if (mm == NULL) { memcpy(dst, src, len); return 1; }//mm为空时按内核地址处理。前面的检查已验证地址范围，这里直接复制数据并返回成功。
    bool intr_flag;
    local_intr_save(intr_flag);//保存原中断状态并关闭本地中断，保护后面的页表检查、COW分离和实际写入。
    bool ok = 1;
    uintptr_t addr = (uintptr_t)dst;
    const char *in = src;//ok记录最终是否成功，先设为1。addr记录当前写到的目标地址，in记录当前读到的来源位置。in使用字符指针，方便按字节向后移动。
    while (len != 0) {//只要还有数据没复制，就继续循环。每轮处理当前页能容纳的部分，以便正确处理跨页缓冲区。
        pte_t *pte = get_pte(mm->pgdir, addr, 0);//在指定mm的页表中查找addr对应的页表项，最后的0表示只查找，不创建页表。
        if (pte == NULL || (*pte & (PTE_V | PTE_U)) != (PTE_V | PTE_U)) {
            ok = 0; break;
        }//要求目标页表项存在，而且同时具备有效位V和用户访问位U。不满足就把ok设为0，退出循环。
        if (!(*pte & PTE_W)) {//检查当前页面是否没有写权限。它可能是一个需要先分离的COW页，所以接下来调用cow_resolve判断和处理。
            if (cow_resolve(mm, addr) != 0) { ok = 0; break; }//尝试处理目标页的COW状态。成功后页面可以写入；如果是真正只读页或分配失败，就记录失败并停止复制。
            pte = get_pte(mm->pgdir, addr, 0);//COW处理可能把目标映射换成了新物理页，因此重新查询当前页表项，保证后面写到处理后的页面。
        }
        size_t n = PGSIZE - PGOFF(addr);//计算当前页还剩多少字节可写。PGOFF取得addr在页内的偏移，例如一页4096字节，偏移为100，就还可以写3996字节。
        if (n > len) n = len;//如果当前页的剩余空间大于待复制长度，就只复制len个字节。因此n始终是“本页剩余空间”和“剩余数据长度”中的较小值。
        /* Translate through the specified mm, not current's user VA. Keep
         * validation, COW resolution and the actual write indivisible locally. */
        memcpy((char *)page2kva(pte2page(*pte)) + PGOFF(addr), in, n);//把in开始的n个字节写入目标页。pte2page找到物理页，page2kva得到内核能访问该页的地址，再加上PGOFF(addr)找到页内的实际写入位置。
        addr += n; in += n; len -= n;//本轮复制了n字节，就把目标地址和来源指针都向后移动n字节，同时扣除已复制长度。下一轮继续处理剩下的数据。
    }
    local_intr_restore(intr_flag);//恢复进入前的中断状态，返回复制结果。如果跨页复制在后面的页面失败，前面已经写入的内容会保留。
    return ok; /* On late failure an earlier prefix may already be written. */
}

// vmm_init - initialize virtual memory management
//          - now just call check_vmm to check correctness of vmm
void vmm_init(void)
{
    check_vmm();
}

// check_vmm - check correctness of vmm
static void
check_vmm(void)
{
    // size_t nr_free_pages_store = nr_free_pages();

    check_vma_struct();
    // check_pgfault();

    cprintf("check_vmm() succeeded.\n");
}

static void
check_vma_struct(void)
{
    // size_t nr_free_pages_store = nr_free_pages();

    struct mm_struct *mm = mm_create();
    assert(mm != NULL);

    int step1 = 10, step2 = step1 * 10;

    int i;
    for (i = step1; i >= 1; i--)
    {
        struct vma_struct *vma = vma_create(i * 5, i * 5 + 2, 0);
        assert(vma != NULL);
        insert_vma_struct(mm, vma);
    }

    for (i = step1 + 1; i <= step2; i++)
    {
        struct vma_struct *vma = vma_create(i * 5, i * 5 + 2, 0);
        assert(vma != NULL);
        insert_vma_struct(mm, vma);
    }

    list_entry_t *le = list_next(&(mm->mmap_list));

    for (i = 1; i <= step2; i++)
    {
        assert(le != &(mm->mmap_list));
        struct vma_struct *mmap = le2vma(le, list_link);
        assert(mmap->vm_start == i * 5 && mmap->vm_end == i * 5 + 2);
        le = list_next(le);
    }

    for (i = 5; i <= 5 * step2; i += 5)
    {
        struct vma_struct *vma1 = find_vma(mm, i);
        assert(vma1 != NULL);
        struct vma_struct *vma2 = find_vma(mm, i + 1);
        assert(vma2 != NULL);
        struct vma_struct *vma3 = find_vma(mm, i + 2);
        assert(vma3 == NULL);
        struct vma_struct *vma4 = find_vma(mm, i + 3);
        assert(vma4 == NULL);
        struct vma_struct *vma5 = find_vma(mm, i + 4);
        assert(vma5 == NULL);

        assert(vma1->vm_start == i && vma1->vm_end == i + 2);
        assert(vma2->vm_start == i && vma2->vm_end == i + 2);
    }

    for (i = 4; i >= 0; i--)
    {
        struct vma_struct *vma_below_5 = find_vma(mm, i);
        if (vma_below_5 != NULL)
        {
            cprintf("vma_below_5: i %x, start %x, end %x\n", i, vma_below_5->vm_start, vma_below_5->vm_end);
        }
        assert(vma_below_5 == NULL);
    }

    mm_destroy(mm);

    cprintf("check_vma_struct() succeeded!\n");
}
bool user_mem_check(struct mm_struct *mm, uintptr_t addr, size_t len, bool write)
{
    if (mm != NULL)
    {
        if (!USER_ACCESS(addr, addr + len))
        {
            return 0;
        }
        struct vma_struct *vma;
        uintptr_t start = addr, end = addr + len;
        while (start < end)
        {
            if ((vma = find_vma(mm, start)) == NULL || start < vma->vm_start)
            {
                return 0;
            }
            if (!(vma->vm_flags & ((write) ? VM_WRITE : VM_READ)))
            {
                return 0;
            }
            if (write && (vma->vm_flags & VM_STACK))
            {
                if (start < vma->vm_start + PGSIZE)
                { // check stack start & size
                    return 0;
                }
            }
            start = vma->vm_end;
        }
        return 1;
    }
    return KERN_ACCESS(addr, addr + len);
}
