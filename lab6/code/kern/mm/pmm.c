#include <default_pmm.h>
#include <defs.h>
#include <error.h>
#include <kmalloc.h>
#include <memlayout.h>
#include <mmu.h>
#include <pmm.h>
#include <sbi.h>
#include <sync.h>
#include <dtb.h>
#include <stdio.h>
#include <string.h>
#include <sync.h>
#include <vmm.h>
#include <riscv.h>

// virtual address of physical page array
struct Page *pages;
// amount of physical memory (in pages)
size_t npage = 0;
// The kernel image is mapped at VA=KERNBASE and PA=info.base
uint_t va_pa_offset;
// memory starts at 0x80000000 in RISC-V
const size_t nbase = DRAM_BASE / PGSIZE;

// virtual address of boot-time page directory
pde_t *boot_pgdir_va = NULL;
// physical address of boot-time page directory
uintptr_t boot_pgdir_pa;

// physical memory management
const struct pmm_manager *pmm_manager;

static void check_alloc_page(void);
static void check_pgdir(void);
static void check_boot_pgdir(void);

// init_pmm_manager - initialize a pmm_manager instance
static void init_pmm_manager(void)
{
    pmm_manager = &default_pmm_manager;
    cprintf("memory management: %s\n", pmm_manager->name);
    pmm_manager->init();
}

// init_memmap - call pmm->init_memmap to build Page struct for free memory
static void init_memmap(struct Page *base, size_t n)
{
    pmm_manager->init_memmap(base, n);
}

// alloc_pages - call pmm->alloc_pages to allocate a continuous n*PAGESIZE
// memory
struct Page *alloc_pages(size_t n)
{
    struct Page *page = NULL;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        page = pmm_manager->alloc_pages(n);
    }
    local_intr_restore(intr_flag);
    return page;
}

// free_pages - call pmm->free_pages to free a continuous n*PAGESIZE memory
void free_pages(struct Page *base, size_t n)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        pmm_manager->free_pages(base, n);
    }
    local_intr_restore(intr_flag);
}

// nr_free_pages - call pmm->nr_free_pages to get the size (nr*PAGESIZE)
// of current free memory
size_t nr_free_pages(void)
{
    size_t ret;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        ret = pmm_manager->nr_free_pages();
    }
    local_intr_restore(intr_flag);
    return ret;
}

//lab2 请补充你在lab2中的代码
// Lab5 adaptation: 2513582; based on the group's Lab4 page_init (2513613).
static void page_init(void) {
    extern char end[];
    uint64_t base = get_memory_base(), size = get_memory_size();
    va_pa_offset = PHYSICAL_MEMORY_OFFSET;
    if (base != DRAM_BASE || size == 0 || size > (uint64_t)-1 - base)
        panic("page_init: invalid DTB memory range");
    uintptr_t maxpa = ROUNDDOWN(base + size, PGSIZE);
    /* Keep managed pages inside the skeleton's documented direct-map range. */
    if (maxpa > PADDR(KERNTOP)) maxpa = PADDR(KERNTOP);
    uintptr_t descriptors = ROUNDUP(PADDR(end), PGSIZE);
    npage = PPN(maxpa);
    if (maxpa <= descriptors || npage <= nbase ||
        npage - nbase > (maxpa - descriptors) / sizeof(struct Page))
        panic("page_init: insufficient RAM for page descriptors");
    pages = KADDR(descriptors);
    for (size_t i = 0; i < npage - nbase; i++) {
        memset(&pages[i], 0, sizeof(struct Page));
        list_init(&pages[i].page_link);
        SetPageReserved(&pages[i]);
    }
    uintptr_t freemem = ROUNDUP(descriptors +
                                (npage - nbase) * sizeof(struct Page), PGSIZE);
    if (freemem >= maxpa) panic("page_init: no free pages");
    init_memmap(pa2page(freemem), (maxpa - freemem) / PGSIZE);
    cprintf("Physical memory: [%016lx, %016lx), free pages: %lu\n",
            base, maxpa, nr_free_pages());
}

// boot_map_segment - setup&enable the paging mechanism
// parameters
//  la:   linear address of this memory need to map (after x86 segment map)
//  size: memory size
//  pa:   physical address of this memory
//  perm: permission of this memory
static void boot_map_segment(pde_t *pgdir, uintptr_t la, size_t size,
                             uintptr_t pa, uint32_t perm)
{
    assert(PGOFF(la) == PGOFF(pa));
    size_t n = ROUNDUP(size + PGOFF(la), PGSIZE) / PGSIZE;
    la = ROUNDDOWN(la, PGSIZE);
    pa = ROUNDDOWN(pa, PGSIZE);
    for (; n > 0; n--, la += PGSIZE, pa += PGSIZE)
    {
        pte_t *ptep = get_pte(pgdir, la, 1);
        assert(ptep != NULL);
        *ptep = pte_create(pa >> PGSHIFT, PTE_V | perm);
    }
}

// boot_alloc_page - allocate one page using pmm->alloc_pages(1)
// return value: the kernel virtual address of this allocated page
// note: this function is used to get the memory for PDT(Page Directory
// Table)&PT(Page Table)
static void *boot_alloc_page(void)
{
    struct Page *p = alloc_page();
    if (p == NULL)
    {
        panic("boot_alloc_page failed.\n");
    }
    return page2kva(p);
}

// pmm_init - setup a pmm to manage physical memory, build PDT&PT to setup
// paging mechanism
//         - check the correctness of pmm & paging mechanism, print PDT&PT
void pmm_init(void)
{
    // We need to alloc/free the physical memory (granularity is 4KB or other
    // size).
    // So a framework of physical memory manager (struct pmm_manager)is defined
    // in pmm.h
    // First we should init a physical memory manager(pmm) based on the
    // framework.
    // Then pmm can alloc/free the physical memory.
    // Now the first_fit/best_fit/worst_fit/buddy_system pmm are available.
    init_pmm_manager();

    // detect physical memory space, reserve already used memory,
    // then use pmm->init_memmap to create free page list
    page_init();

    // use pmm->check to verify the correctness of the alloc/free function in a
    // pmm
    check_alloc_page();

    // create boot_pgdir, an initial page directory(Page Directory Table, PDT)
    extern char boot_page_table_sv39[];
    boot_pgdir_va = (pte_t *)boot_page_table_sv39;
    boot_pgdir_pa = PADDR(boot_pgdir_va);

    check_pgdir();

    static_assert(KERNBASE % PTSIZE == 0 && KERNTOP % PTSIZE == 0);

    // now the basic virtual memory map(see memalyout.h) is established.
    // check the correctness of the basic virtual memory map.
    check_boot_pgdir();

    kmalloc_init();
}

// get_pte - get pte and return the kernel virtual address of this pte for la
//        - if the PT contians this pte didn't exist, alloc a page for PT
// parameter:
//  pgdir:  the kernel virtual base address of PDT
//  la:     the linear address need to map
//  create: a logical value to decide if alloc a page for PT
// return vaule: the kernel virtual address of this pte
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create)
{
    pde_t *pdep1 = &pgdir[PDX1(la)];
    if (!(*pdep1 & PTE_V))
    {
        struct Page *page;
        if (!create || (page = alloc_page()) == NULL)
        {
            return NULL;
        }
        set_page_ref(page, 1);
        uintptr_t pa = page2pa(page);
        memset(KADDR(pa), 0, PGSIZE);
        *pdep1 = ptd_create(page2ppn(page));
    }

    pde_t *pdep0 = &((pde_t *)KADDR(PDE_ADDR(*pdep1)))[PDX0(la)];
    if (!(*pdep0 & PTE_V))
    {
        struct Page *page;
        if (!create || (page = alloc_page()) == NULL)
        {
            return NULL;
        }
        set_page_ref(page, 1);
        uintptr_t pa = page2pa(page);
        memset(KADDR(pa), 0, PGSIZE);
        *pdep0 = ptd_create(page2ppn(page));
    }
    return &((pte_t *)KADDR(PDE_ADDR(*pdep0)))[PTX(la)];
}

// get_page - get related Page struct for linear address la using PDT pgdir
struct Page *get_page(pde_t *pgdir, uintptr_t la, pte_t **ptep_store)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep_store != NULL)
    {
        *ptep_store = ptep;
    }
    if (ptep != NULL && *ptep & PTE_V)
    {
        return pte2page(*ptep);
    }
    return NULL;
}

// page_remove_pte - free an Page sturct which is related linear address la
//                - and clean(invalidate) pte which is related linear address la
// note: PT is changed, so the TLB need to be invalidate
static inline void page_remove_pte(pde_t *pgdir, uintptr_t la, pte_t *ptep)
{
    if (*ptep & PTE_V)
    { //(1) check if this page table entry is
        struct Page *page =
            pte2page(*ptep); //(2) find corresponding page to pte
        page_ref_dec(page);  //(3) decrease page reference
        if (page_ref(page) ==
            0)
        { //(4) and free this page when page reference reachs 0
            free_page(page);
        }
        *ptep = 0;                 //(5) clear second page table entry
        tlb_invalidate(pgdir, la); //(6) flush tlb
    }
}

void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));

    do
    {
        pte_t *ptep = get_pte(pgdir, start, 0);
        if (ptep == NULL)
        {
            start = ROUNDDOWN(start + PTSIZE, PTSIZE);
            continue;
        }
        if (*ptep != 0)
        {
            page_remove_pte(pgdir, start, ptep);
        }
        start += PGSIZE;
    } while (start != 0 && start < end);
}

// Lab5 C page-table reclamation: 2513582
void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end) {
    assert(start < end && USER_ACCESS(start, end));
    assert(PGOFF(start) == 0 && PGOFF(end) == 0);
    for (uintptr_t d1 = ROUNDDOWN(start, PDSIZE); d1 < end; d1 += PDSIZE) {
        pde_t *entry = &pgdir[PDX1(d1)];
        if (!(*entry & PTE_V)) continue;
        assert((*entry & (PTE_R | PTE_W | PTE_X)) == 0);
        pde_t *pd0 = KADDR(PDE_ADDR(*entry));
        uintptr_t lo = start > d1 ? start : d1;
        uintptr_t hi = end < d1 + PDSIZE ? end : d1 + PDSIZE;
        for (uintptr_t va = ROUNDDOWN(lo, PTSIZE); va < hi; va += PTSIZE) {
            pde_t *pde = &pd0[PDX0(va)];
            if (!(*pde & PTE_V)) continue;
            assert((*pde & (PTE_R | PTE_W | PTE_X)) == 0);
            pte_t *pt = KADDR(PDE_ADDR(*pde));
            size_t i;
            for (i = 0; i < NPTEENTRY && pt[i] == 0; i++);
            if (i == NPTEENTRY) {
                free_page(pde2page(*pde));
                *pde = 0;
            }
        }
        size_t i;
        for (i = 0; i < NPDEENTRY && pd0[i] == 0; i++);
        if (i == NPDEENTRY) {
            free_page(pde2page(*entry));
            *entry = 0;
        }
    }
    flush_tlb();
}

//lab4 请补充你在lab4中的代码
// C restoration: 2513582
void page_remove(pde_t *pgdir, uintptr_t la) {
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep != NULL) page_remove_pte(pgdir, la, ptep);
}

int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm) {
    pte_t *ptep = get_pte(pgdir, la, 1);
    if (ptep == NULL) return -E_NO_MEM;
    /* RISC-V disallows W=1,R=0. The existing check also maps perm=0. */
    if ((perm & (PTE_R | PTE_W | PTE_X)) == 0 || (perm & PTE_W)) perm |= PTE_R;
    page_ref_inc(page);
    if (*ptep & PTE_V) {
        if (pte2page(*ptep) == page) page_ref_dec(page);
        else page_remove_pte(pgdir, la, ptep);
    }
    *ptep = pte_create(page2ppn(page), perm);
    tlb_invalidate(pgdir, la);
    return 0;
}

//lab5 请补充你在lab5中的代码
// C restoration: 2513582
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share) {//to是子进程的根页表，from是父进程的根页表；start和end指定处理范围，包含start、不包含end；share决定处理方式，为真时建立COW共享映射，为假时立即复制数据页
    if (to == from || start >= end || !USER_ACCESS(start, end) ||
        PGOFF(start) || PGOFF(end)) return -E_INVAL;//检查参数是否合法：父子页表不能相同，起始地址必须小于结束地址，范围必须在用户空间内，而且两端都要按页对齐。PGOFF取得地址在页内的偏移，偏移非0说明没有对齐。任一条件不满足，就返回参数错误。
    bool intr_flag;
    local_intr_save(intr_flag);
    int ret = 0;//保存原中断状态并关闭本地中断，保护后面的页表修改。ret用于保存处理结果，先设为0，表示目前没有错误。
    for (uintptr_t addr = start; addr < end; addr += PGSIZE) {//从start开始逐页处理，每次把addr增加一个页大小。本实验一页是4096字节，直到到达end结束。
        pte_t *src = get_pte(from, addr, 0);//在父进程页表中查找addr对应的页表项，src指向这个页表项。最后的0表示只查找，不为缺失的中间页表申请内存。
        if (src == NULL || !(*src & PTE_V)) continue;//如果找不到页表项，或者有效位PTE_V没有设置，说明父进程在这里没有有效映射，跳过这一页。src是页表项的地址，*src才是页表项中保存的内容。
        if (!(*src & PTE_U) || !(*src & (PTE_R | PTE_X))) {
            ret = -E_INVAL;
            break;//检查源映射是否属于用户页，并且至少可读或可执行。条件不满足就记录错误，退出循环，避免把非法映射复制给子进程。
        }
        pte_t *dst = get_pte(to, addr, 0);//查询子进程同一虚拟地址的页表项。
        if (dst != NULL && *dst != 0) { ret = -E_INVAL; break; }//如果该项已经存在且内容非0，说明目标位置已被占用，就报错退出，避免覆盖已有内容。
        uint32_t perm = *src & (PTE_USER | PTE_A | PTE_D | PTE_SOFT);//从父页表项中提取需要保留的权限和状态位，存入perm。页表项同时包含物理页号和标志，这里通过按位与只取标志，后面建立子映射时使用。
        struct Page *page = pte2page(*src);//根据父页表项找到对应物理页的Page描述结构，存入page。通过它可以取得该物理页的地址和引用计数。
        if (share) {//接下来分成COW共享和立即复制两条路径。share为真时进入COW路径，让子进程先共享父进程的物理页。
            if (perm & (PTE_W | PTE_COW)) {
                perm = (perm & ~PTE_W) | PTE_COW;
            }//如果父页原本可写，或者已经是COW页，就把准备给子进程的权限改成“不可直接写，但带COW标记”。& ~PTE_W清除写权限，| PTE_COW设置COW标记。真正只读的代码或常量页不进入这里，防止它们以后通过COW获得写权限。
            /* Publish the child first: a failed insertion leaves this source
             * PTE unchanged. Earlier source pages may safely remain COW/ref=1. */
            ret = page_insert(to, page, addr, perm);
            if (ret != 0) break;//在子页表中建立映射，让子进程的addr也指向同一个物理页page，使用刚准备好的权限perm。page_insert会增加这个物理页的引用计数。插入失败就退出循环。
            if ((*src & PTE_W) != 0) {
                *src = (*src & ~PTE_W) | PTE_COW;
                tlb_invalidate(from, addr);//如果父页原来可写，也要清除父页表项的写权限并设置COW标记，再使该地址的旧TLB翻译失效。这样父子双方都不能直接修改共享页，任何一方写入都会触发页故障。先成功建立子映射，再修改父权限，可以保证当前子映射插入失败时，父页表项仍保持原状。
            }
        } else {//share为假的路径：
            struct Page *copy = alloc_page();//申请一个新的物理页，copy指向它的Page描述结构，准备把父页内容复制过来。
            if (copy == NULL) { ret = -E_NO_MEM; break; }//如果申请失败，记录内存不足错误并退出循环。
            memcpy(page2kva(copy), page2kva(page), PGSIZE);//把父物理页page的整页内容复制到新物理页copy。page2kva把物理页描述转换成内核可以访问的地址；memcpy的第一个参数是目标，第二个是来源，第三个是复制字节数。
            if (perm & PTE_COW) perm = (perm & ~PTE_COW) | PTE_W;//如果源页带COW标记，就给新页清除COW并恢复写权限。因为新页已经独立，不再与父页共享，可以直接写入。
            ret = page_insert(to, copy, addr, perm);//把子进程的addr映射到新物理页copy。至此，父子虽然使用相同的虚拟地址，但对应不同的物理页。
            if (ret != 0) { free_page(copy); break; }//如果新页映射失败，就释放刚申请的copy，避免内存泄漏，然后退出循环。之前已经成功建立的子映射，由上层错误清理流程回收。
        }
    }
    local_intr_restore(intr_flag);
    return ret;//循环结束后恢复原中断状态，返回处理结果。全部成功则ret为0，中途失败则返回对应错误码
}



// invalidate a TLB entry, but only if the page tables being
// edited are the ones currently in use by the processor.
void tlb_invalidate(pde_t *pgdir, uintptr_t la)
{
    asm volatile("sfence.vma %0" : : "r"(la));
}

// pgdir_alloc_page - call alloc_page & page_insert functions to
//                  - allocate a page size memory & setup an addr map
//                  - pa<->la with linear address la and the PDT pgdir
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm)
{
    struct Page *page = alloc_page();
    if (page != NULL)
    {
        if (page_insert(pgdir, page, la, perm) != 0)
        {
            free_page(page);
            return NULL;
        }
        // swap_map_swappable(check_mm_struct, la, page, 0);
        page->pra_vaddr = la;
        assert(page_ref(page) == 1);
        // cprintf("get No. %d  page: pra_vaddr %x, pra_link.prev %x,
        // pra_link_next %x in pgdir_alloc_page\n", (page-pages),
        // page->pra_vaddr,page->pra_page_link.prev,
        // page->pra_page_link.next);
    }

    return page;
}

static void check_alloc_page(void)
{
    pmm_manager->check();
    cprintf("check_alloc_page() succeeded!\n");
}

static void check_pgdir(void)
{
    // assert(npage <= KMEMSIZE / PGSIZE);
    // The memory starts at 2GB in RISC-V
    // so npage is always larger than KMEMSIZE / PGSIZE
    size_t nr_free_store;

    nr_free_store = nr_free_pages();

    assert(npage <= KERNTOP / PGSIZE);
    assert(boot_pgdir_va != NULL && (uint32_t)PGOFF(boot_pgdir_va) == 0);
    assert(get_page(boot_pgdir_va, 0x0, NULL) == NULL);

    struct Page *p1, *p2;
    p1 = alloc_page();
    assert(page_insert(boot_pgdir_va, p1, 0x0, 0) == 0);

    pte_t *ptep;
    assert((ptep = get_pte(boot_pgdir_va, 0x0, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert(page_ref(p1) == 1);

    ptep = (pte_t *)KADDR(PDE_ADDR(boot_pgdir_va[0]));
    ptep = (pte_t *)KADDR(PDE_ADDR(ptep[0])) + 1;
    assert(get_pte(boot_pgdir_va, PGSIZE, 0) == ptep);

    p2 = alloc_page();
    assert(page_insert(boot_pgdir_va, p2, PGSIZE, PTE_U | PTE_W) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(*ptep & PTE_U);
    assert(*ptep & PTE_W);
    // Sv39: only the leaf grants user access.
    assert(!(boot_pgdir_va[0] & PTE_U) && (*ptep & PTE_U));
    assert(page_ref(p2) == 1);

    assert(page_insert(boot_pgdir_va, p1, PGSIZE, 0) == 0);
    assert(page_ref(p1) == 2);
    assert(page_ref(p2) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert((*ptep & PTE_U) == 0);

    page_remove(boot_pgdir_va, 0x0);
    assert(page_ref(p1) == 1);
    assert(page_ref(p2) == 0);

    page_remove(boot_pgdir_va, PGSIZE);
    assert(page_ref(p1) == 0);
    assert(page_ref(p2) == 0);

    assert(page_ref(pde2page(boot_pgdir_va[0])) == 1);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_pgdir() succeeded!\n");
}

static void check_boot_pgdir(void)
{
    size_t nr_free_store;
    pte_t *ptep;
    int i;

    nr_free_store = nr_free_pages();

    for (i = ROUNDDOWN(KERNBASE, PGSIZE); i < npage * PGSIZE; i += PGSIZE)
    {
        assert((ptep = get_pte(boot_pgdir_va, (uintptr_t)KADDR(i), 0)) != NULL);
        assert(PTE_ADDR(*ptep) == i);
    }

    assert(boot_pgdir_va[0] == 0);

    struct Page *p;
    p = alloc_page();
    assert(page_insert(boot_pgdir_va, p, 0x100, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 1);
    assert(page_insert(boot_pgdir_va, p, 0x100 + PGSIZE, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 2);

    const char *str = "ucore: Hello world!!";
    strcpy((void *)0x100, str);
    assert(strcmp((void *)0x100, (void *)(0x100 + PGSIZE)) == 0);

    *(char *)(page2kva(p) + 0x100) = '\0';
    assert(strlen((const char *)0x100) == 0);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(p);
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_boot_pgdir() succeeded!\n");
}

// perm2str - use string 'u,r,w,-' to present the permission
static const char *perm2str(int perm)
{
    static char str[4];
    str[0] = (perm & PTE_U) ? 'u' : '-';
    str[1] = 'r';
    str[2] = (perm & PTE_W) ? 'w' : '-';
    str[3] = '\0';
    return str;
}

// get_pgtable_items - In [left, right] range of PDT or PT, find a continuous
// linear addr space
//                  - (left_store*X_SIZE~right_store*X_SIZE) for PDT or PT
//                  - X_SIZE=PTSIZE=4M, if PDT; X_SIZE=PGSIZE=4K, if PT
// paramemters:
//  left:        no use ???
//  right:       the high side of table's range
//  start:       the low side of table's range
//  table:       the beginning addr of table
//  left_store:  the pointer of the high side of table's next range
//  right_store: the pointer of the low side of table's next range
//  return value: 0 - not a invalid item range, perm - a valid item range with
//  perm permission
static int get_pgtable_items(size_t left, size_t right, size_t start,
                             uintptr_t *table, size_t *left_store,
                             size_t *right_store)
{
    if (start >= right)
    {
        return 0;
    }
    while (start < right && !(table[start] & PTE_V))
    {
        start++;
    }
    if (start < right)
    {
        if (left_store != NULL)
        {
            *left_store = start;
        }
        int perm = (table[start++] & PTE_USER);
        while (start < right && (table[start] & PTE_USER) == perm)
        {
            start++;
        }
        if (right_store != NULL)
        {
            *right_store = start;
        }
        return perm;
    }
    return 0;
}

// Lab4 dependency restored during A integration, 2513613.
// Traverse only valid tables; leaf mappings may occur at any Sv39 level.
static void print_pgdir_level(pde_t *table, int level, uintptr_t base)
{
    for (size_t i = 0; i < NPTEENTRY; i++) {
        pte_t entry = table[i];
        if (!(entry & PTE_V)) continue;
        uintptr_t start = base | ((uintptr_t)i << (PGSHIFT + 9 * level));
        if (level == 2 && (start & ((uintptr_t)1 << 38)))
            start |= ~(((uintptr_t)1 << 39) - 1);
        if ((entry & (PTE_R | PTE_W | PTE_X)) || level == 0) {
            cprintf("L%d va=%p pa=%p flags=%03x\n", level, start,
                    PTE_ADDR(entry), (unsigned int)(entry & 0x3ff));
        } else {
            print_pgdir_level((pde_t *)KADDR(PTE_ADDR(entry)), level - 1, start);
        }
    }
}

void print_pgdir(void)
{
    uintptr_t ppn_mask = ((uintptr_t)1 << 44) - 1;
    uintptr_t pa = (read_csr(satp) & ppn_mask) << PGSHIFT;
    print_pgdir_level((pde_t *)KADDR(pa), 2, 0);
}
