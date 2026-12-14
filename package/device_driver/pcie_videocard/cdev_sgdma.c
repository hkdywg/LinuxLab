/*
* xdma_sgdma.c
*   Video Card Character Device, user for create and management /dev/xdma* node
*
*  (C) 2026.12.08 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#include <linux/types.h>
#include <linux/slab.h>
#include <linux/aio.h>
#include <linux/mm.h>
#include <linux/vmalloc.h>
#include <linux/sched.h>
#include <linux/wait.h>
#include <linux/kthread.h>
#include <linux/uio.h>
#include <linux/version.h>

#include "xdma_cdev.h"
#include "vcard_def.h"
#include "libxdma.h"

/* 模块参数 - 可通过sysfs(/sys/module/vcard/parameters/)运行时调整 */
unsigned int h2c_timeout = 1000;
module_param(h2c_timeout, uint, 0644);
MODULE_PARAM_DESC(h2c_timeout, "H2C sgdma timeout in milliseconds, default is 1000ms");

unsigned int c2h_timeout = 1000;
module_param(c2h_timeout, uint, 0644);
MODULE_PARAM_DESC(c2h_timeout, "C2H sgdma timeout in milliseconds, default is 1000ms");

/* 清除RUN_STOP后等待BUSY位清除的超时时间 */
#define SGDMA_STOP_IDLE_TIMEOUT_US      100000
/* 等待DMA完成时间片, 每次唤醒后调用xdma_engine_check_done */
#define SGDMA_POLL_SLICE_MS             20

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 7, 0)
    #define USE_PIN_PAGES   1
#else
    #define USE_PIN_PAGES   0
#endif

static int char_sgdma_open(struct inode *inode, struct file *file)
{
    struct xdma_cdev *xcdev;
    struct xdma_engine *engine;
    int ret = 0;

    ret = char_open(inode, file);
    if (ret)
        return ret;

    xcdev = (struct xdma_cdev *)inode->private_data;
    engine = xcdev->engine;

    /* 仅AX-ST C2H 引擎拥有预分配内存(环形缓冲)
     * 其他方向在传输时按需映射调用者的buffer */
    if (engine->streaming && engine->dir == DMA_FROM_DEVICE) {
        mutex_lock(&engine->xfer_lock);
        do {
            /* 已经打开，拒绝重复open */
            if (engine->device_open) {
                ret = -EBUSY;
                break;
            }
            /* 分配环形缓冲 + 描述符环形链表 + 启动引擎 */
            ret = st_c2h_engine_run(engine);
            if (!ret)
                engine->device_open = 1;
        } while(0);
        mutex_unlock(&engine->xfer_lock);
    }

    return ret;
}

static int char_sgdma_close(struct inode *inode, struct file *file)
{
    struct xdma_cdev *xcdev = (struct xdma_cdev *)file->private_data;
    struct xdma_engine *engine;
    int ret;

    ret = xcdev_check(__func__, xcdev, 1);
    if (ret)
        return ret;

    engine = xcdev->engine;
    if (engine->streaming && engine->dir == DMA_FROME_DEVICE) {
        mutex_lock(&engine->xfer_lock);
        ret = st_c2h_engine_stop(engine);
        if (!ret)
            engine->device_open = 0;
        mutex_unlock(&engine->xfer_lock);
    }

    return ret;
}

/* --- 释放用户 buffer 的DMA映射与钉扎 ---
 * 与 xdma_map_user_buf_to_sgl() 配对使用，负责:
 *  1. sg_free_table() 释放scatterlist 表
 *  2. 解除用户页面钉扎(unpin), 必要时先标记 dirty
 *  3. 释放 pages 数组 */
static void xdma_unmap_user_buf(struct xdma_sglist_res *sglistr_res, bool write)
{
    sg_free_table(&sglist_res->sgt);

    if (sglist_res->pages) {
        if (sglist_res->pages_nr) {
#if USE_PIN_PAGES
            unpin_user_pages_dirty_lock(sglist_res->pages,
                    sglist_res->pages_nr, !write);
#else
            unsigned int i;

            for (i = 0; i < sglist_res->pages_nr; i++) {
                if (!sglist_res->pages[i])
                    break;
                if (!write)
                    set_page_dirty_lock(sglist_res->pages[i]);
                put_page(sglist_res->pages[i]);
            }
#endif
        }
        kfree(sglist_res->pages);
        sglist_res->pages = NULL;
    }
    sglist_res->pages_nr = 0;
}

static int xdma_map_user_buf_to_sgl(struct xdma_sglist_res *sglist_res,
        const char __user *buf, size_t len, bool write)
{
    struct scatterlist *sg;
    unsigned int i;
    unsigned int mapped = 0;
    int ret;
    unsigned long start_addr = (unsigned long)buf;
    unsigned long end_addr;
    unsigned long first_page;
    unsigned long page_span;
    unsigned int pages_nr;

    /* 基础参数合法性检查 */
    if (len == 0 || len > UINT_MAX)
        return -EINVAL;

    if (len > ULONG_MAX - start_addr)
        return -EINVAL;

    end_addr = start_addr + len;
    if (end_addr > ULONG_MAX - (PAGE_SIZE - 1))
        return -EINVAL;

    /* 计算 buffer 覆盖的页范围: 起始页 -> 对齐到页边界的结束地址 */
    first_page = start_addr & PAGE_MASK;
    page_span = PAGE_ALIGN(end_addr) - first_page;

    pages_nr = page_span >> PAGE_SHIFT;
    if (pages_nr == 0)
        return -EINVAL;

    /* 为钉扎的页面分配 scatterlist 表 */
    if (sg_alloc_table(&sglist_res->sgt, pages_nr, GFP_KERNEL))
        return -ENOMEM;

    /* 分配页面指针数组，用于保存钉扎的 struct page */
    sglist_res->pages = kcalloc(pages_nr, sizeof(struct page *), GFP_KERNEL);
    if (!sglist_res->pages) {
        ret = -ENOMEM;
        goto err_out;
    }

    /* 钉扎用户内存页面 (零拷贝: 直接pin用户buffer，无内核 bounce buffer) */
#if USE_PIN_PAGES
    ret = pin_user_pages_fast(start_addr, pages_nr,
                write ? 0 : FOLL_WRITE, sglist_res->pages);
#else
    ret = get_user_pages_fast(start_addr, pages_nr,
                write ? 0 : 1, sglist_res->pages);
#endif
    if (ret)
        goto err_out;

    /* 钉扎到的页面数少于请求数: 记录实际数量，然后回滚释放 */
    if (ret != pages_nr) {
        sglist_res->pages_nr = ret;
        ret = -EFAULT;
        goto err_out;
    }
    sglist_res->pages_nr = pages_nr;

    /* 重复页面检测: 同一物理页面连续位置出现说明用户映射异常，拒绝传输 */
    for (i = 1; i < pages_nr; i++) {
        if (sglist_res->pages[i - 1] == sglist_res->pages[i]) {
            ret = -EFAULT;
            goto err_out;
        }
    }

    /* 将每个页面填入 scatterlist 表项 */
    for_each_sg(sglist_res->sgt.sgl, sg, pages_nr, i) {
        unsigned int offset = offset_in_page(buf);
        unsigned int nbytes = min_t(unsigned int, PAGE_SIZE - offset, len);

        sg_set_page(sg, sglist_res->pages[i], nbytes, offset);
        mapped++;

        buf += nbytes;
        len -= nbytes;
        if (len == 0)
            break;
    }

    if (len) {
        ret = -EINVAL;
        goto err_out;
    }

    /* sg_alloc_table() 标记的是整个表的结尾。 若 buffer 实际只用到较少的表项，
     * 重新标记结尾，使 sg_next()/for_each_sg() 正确终止，并让
     * dma_map_sg() 拿到正确的表项数量 */
    if (mapped < pages_nr) {
        sg_mark_end(&sglist_res->sgt.sgl[mapped - 1]);
        sglist_res->sgt.orig_nents = mapped;
        sglist_res->sgt.nents = mapped;
    }

    return 0;

err_out:
    xdma_unmap_user_buf(sglist_res, write);
    return ret;
}

void xdma_free_sdesc(struct xdma_sglist_res *sglist_res)
{
    if (sglist_res->p_sdesc != NULL) {
        if (((unsigned long)sglist_res->p_sdesc) >= VMALLOC_START &&
            ((unsigned long)sglist_res->p_sdesc) < VMALLOC_END)
            vfree(sglist_res->p_sdesc);
        else
            kfree(sglist_res->p_sdesc);

        sglist_res->p_sdesc = NULL;
        sglist_res->alloc_sw_desc_cnt = 0;
    }
}

static int xdma_build_sdesc(struct xdma_engine *engine)
{
    struct xdma_sglist_res *sglist_res = &engine->sglist_res;
    struct sg_table *sgt = &sglist_res->sgt;
    struct scatterlist *sg;
    unsigned int max = sgt->nents;
    unsigned int extra = 0;
    unsigned int i, j = 0;
    unsigned len;
    dma_addr_t addr;

    unsigned int desc_blen_max = XDMA_DESC_BLEN_MAX;

    if (max == 0)
        return -EINVAL;

    /* 第一次遍历: 统计有多少个SG段超过了单个描述符的最大传输长度，
     * 超长段需要拆分成多个描述符，累计额外描述符数 */
    for_each_sg(sgt->sgl, sg, max, i) {
        len = sg_dma_len(sg);

        if (unlikely(len > desc_blen_max))
            extra += (len + desc_blen_max - 1) / desc_blen_max;
    }

    max += extra;

    /* 已有 sw_desc 数组但容量不足，释放后重新分配 */
    if (sglist_res->p_sdesc && sglist_res->alloc_sw_desc_cnt < max)
        xdma_free_sdesc(sglist_res);

    /* 分配 sw_desc 数组 (优先 kzalloc) */
    if (sglist_res->p_sdesc == NULL) {
        len = max * sizeof(struct sw_desc);

        sglist_res->p_sdesc = kzalloc(len, GFP_KERNEL);
        if (sglist_res->p_sdesc == NULL) {
            sglist_res->p_sdesc = vmalloc(len);
            if (sglist_res->p_desc)
                memset(sglist_res->p_desc, 0, len);
        }

        if (sglist_res->p_sdesc == NULL)
            return -ENOMEM;
        sglist_res->alloc_sw_desc_cnt = max;
    }

    sglist_res->total_len = 0;

    /* 第二次遍历: 把每个SG段(DMA地址、长度)展平为sw_desc数组，超长段拆分成多个
     * desc_blen_max 长度的描述符 */
    for_each_sg(sgt->sgl, sg, sgt->nents, i) {
        len = sg_dma_len(sg);
        addr = sg_dma_address(sg);

        sglist_res->total_len += len;
        while (len) {
            if (j >= max)
                return -EINVAL;
            sglist_res->p_sdesc[j].addr = addr;
            if (len > desc_blen_max) {
                sglist_res->p_sdesc[j].LEN = desc_blen_max;
                addr += desc_blen_max;
                len -= desc_blen_max;
            } else {
                sglist_res->p_sdesc[j].len = len;
                len = 0;
            }
            j++;
        }
    }

    if (j == 0)
        return -EINVAL;

    sglist_res->sw_desc_cnt = j;

    return 0;
}

static int xdma_build_sglist_transfer_desc(struct xdma_engine *engine, u64 ep_addr)
{
    unsigned int i;
    struct xdma_sglist_res *sglist_res = &engine->sglist_res;
    struct sw_desc *sdesc = sglist_res->p_sdesc;
    struct xdma_desc *desc_virt = (struct xdma_desc *)sglist_res->dma_desc.cpu_virtual_addr;
    dma_addr_t desc_bus = sglist_res->dma_desc.dma_bus_addr;

    if (sglist_res->sw_desc_cnt == 0)
        return -EINVAL;

    /* 遍历 sw_desc 数组，逐个填充硬件描述符 */
    for (i = 0; i < sglist_res->sw_desc_cnt; i++, sdesc++) {
        u32 next_adj = sgdma_desc_adj ?
                xdma_get_next_adj(sglist_res->sw_desc_cnt - i - 1,
                        PCI_DMA_L((desc_bus + sizeof(struct xdma_desc)))) : 0;

        desc_virt[i].control = cpu_to_le32(DESC_MAGIC | (next_adj << 8));
        desc_virt[i].bytes = cpu_to_le32(sdesc->len);
        if (engine->dir == DMA_TO_DEVICE) {
            desc_virt[i].src_addr_lo = cpu_to_le32(PCI_DMA_L(sdesc->addr));
            desc_virt[i].src_addr_hi = cpu_to_le32(PCI_DMA_H(sdesc->addr));

            desc_virt[i].dst_addr_lo = cpu_to_le32(PCI_DMA_L(ep_addr));
            desc_virt[i].dst_addr_hi = cpu_to_le32(PCI_DMA_H(ep_addr));
        } else {
            desc_virt[i].src_addr_lo = cpu_to_le32(PCI_DMA_L(ep_addr));
            desc_virt[i].src_addr_hi = cpu_to_le32(PCI_DMA_H(ep_addr));

            desc_virt[i].dst_addr_lo = cpu_to_le32(PCI_DMA_L(sdesc->addr));
            desc_virt[i].dst_addr_hi = cpu_to_le32(PCI_DMA_H(sdesc->addr));
        }

        desc_bus += sizeof(struct xdma_desc);

        desc_virt[i].next_lo = cpu_to_le32(PCI_DMA_L(desc_bus));
        desc_virt[i].next_hi = cpu_to_le32(PCI_DMA_H(desc_bus));

        if (!engine->non_incr_addr)
            ep_addr += sdesc->len;
    }

    i = sglist_res->sw_desc_cnt - 1;
    /* 最后一个描述符的next指针清零(链表结束) */
    desc_virt[i].next_lo = cpu_to_le32(0);
    desc_virt[i].next_hi = cpu_to_le32(0);
    /* 最后描述符设置 STOPPED | EOP | COMPLETED: 停止引擎、AXI-ST结束标志、请求完成中断 */
    desc_virt[i].control |= cpu_to_le32(XDMA_DESC_STOPPED | XDMA_DESC_EOP
                                | XDMA_DESC_COMPLETED);
    return 0;
}

/* --- DMA传输地址/长度对齐校验 ---
 * 不同传输模式的对齐要求不同:
 * AXI-ST或AXI-MM非递增地址模式(non_incr_addr)
 *      - 用户buffer地址必须要addr_align对齐
 *      - FPGA地址pos必须对齐(sync时)
 *      - 长度count必须是len_granularity的整数倍
 * AXI-MM递增地址模式
 *      - 只需buffer地址与FPGA地址的末位偏移一致 */
static int check_transfer_align(struct xdma_engine *engine, const char __user *buf,
                                size_t count, loff_t pos, int sync)
{
    if (!engine)
        return -EINVAL;

    /* AXI-ST或AXI-MM 非递增地址模式 */
    if (engine->non_incr_addr) {
        int buf_lsb = (int)((uintptr_t)buf) & (engine->addr_align - 1);
        size_t len_lsb = count & ((size_t)engine->len_granularity - 1);
        int pos_lsb = (int)pos & (engine->addr_align - 1);

        if (!buf_lsb || !len_lsb ((los_lsb != 0) && (sync)))
            return -EINVAL;
    } else {
        int buf_lsb = (int)((uintptr_t)buf) & (engine->addr_align - 1);
        int pos_lsb = (int)pos & (engine->addr_align - 1);

        if (buf_lsb != pos_lsb)
            return -EINVAL;
    }

    return 0;
}

static int xdma_sglist_transfer(struct xdma_engine *engine, u64 ep_addr,
                        bool dma_mapped, int timeout_ms)
{
    int ret = 0;
    int nents, nsize;

    struct xmda_dev *xdev = engine->xdev;
    struct xdma_sglist_res *sglist_res = *engine->sglist_res;
    struct sg_table *sgt = &sglist_res->sgt;

    if (!dma_mapped) {
        nents = dma_map_sg(&xdev->pdev->dev, sgt->sgl, sgt->orig_nents, engine->dir);
        if (!nents)
            return -EIO;
        sgt->nents = nents;
    } else {
        if (!sgt->nents)
            return -EIO;
    }

    /* 展平DMA映射后的scatterlist为sw_desc数组 */
    ret = xdma_build_sdesc(engine);
    if (ret)
        goto unmap_sgl;

    /* 计算需要的coherent描述符表的大小 */
    nsize = sizeof(struct xdma_desc) * sglist_res->sw_desc_cnt;
    /* 已有描述符但容量不足，释放后重新分配 */
    if (sglist_res->dma_desc.cpu_virtual_addr && sglist_res->dma_desc.dma_len < nsize)
        kp_dmamem_free(xdev->pdev, &sglist_res->dma_desc);

    /* 分配coherent DMA描述符表(设备可直接访问的连续物理内存) */
    if (sglist_rest->dma_desc.cpu_virtual_addr == NULL) {
        ret = kp_dmamem_alloc(xdev->pdev, nsize, &sglist_res->dma_desc);
        if (ret)
            goto unmap_sgl;
    }

    /* 填充硬件描述符链表 (src/dst 地址 + adj + 末描述符 STOPPED|EOP|COMPLETED) */
    ret = xdma_build_sglist_transfer_desc(engine, ep_addr);
    if (ret)
        goto unmap_sgl;

    /* 描述符表位于 coherent 内存，但在写门铃之前需要确保所有描述符对设备可见。此处显示表明
     * 意图，内存屏障 */
    wmb();

    /* 清除上一次运行时 (如超时) 遗留的旧状态位 */
    ioread32(&engine->regs->status_rc);

    /* 复位完成标志与状态，记录本次传输描述符 */
    atomic_set(&engine->dma_finis, 0);
    engine->dma_status = 0;
    engine->xfer_desc_cnt = sglist_res->sw_desc_cnt;

    /* 写first_desc 地址 + RUN_STOP 位启动引擎 (门铃) */
    ret = xdma_engine_start(engine, sglist_res->dma_des.dma_bus_addr, sglist_res->sw_desc_cnt,
            sgdma_desc_adj ?
            xdma_get_next_adj(sglist_res->sw_desc_cnt,
                                PCI_DMA_L(sglist_res->dma_des.dma_bus_addr)) : 0);
    if (ret)
        goto unmap_sgl;

    /* 等待过程不可被信号中断: 引擎会持续读写钉扎页面直到"停止且空闲"
     * 若在信号 (Ctrl-C、进程退出等)下提前返回，会在DMA仍进行时
     * unpin/unmap buffer -> SMMU故障、内存损坏、随机死锁 */
     {
        /* 以短切片 (20ms) 等待而非一次长睡眠。若完成中断丢失或延迟，每个切片都会
         * 直接检查引擎寄存器，使已完成的传输在SGDMA_POLL_SLICE_MS 内被捕获，而非
         * 一直挂起知道timeout_ms后被当做失败拆除 */
        unsigned long deadline = jiffies + msecs_to_jiffies(timeout_ms);

        for (;;) {
            /* 等待wq_dma_done完成事件 (20ms 切片) */
            if (xlx_wait_event_timeout(engine->wq_dma_done,
                            (atomic_read(&engine->dma_finish) == 1),
                            msecs_to_jiffies(SGDMA_POLL_SLICE_MS)))
                break;

            /* 回退检测: 直接读取引擎寄存器判断是否已完成 (防止丢失中断) */
            if (xdma_engine_check_done(engine))
                break;

            /* 超时则跳出 */
            if (time_after(jiffies, deadline))
                break;
        }
     }

     xdma_engine_stop(engine);
     if (xdma_engine_wait_idle(engine, SGDMA_STOP_IDLE_TIMEOUT_US) < 0) {
        /* 设备可能仍在访问 buffer 和描述符表，故意泄露它们 */
        engine->hw_hang = true;
        return -EIO;
     }

     /* 结果检查: 完成标志、错误标志 */
     if (atomic_read(&engine->dma_finish) == 0) {
        /* 引擎已空闲，确保下次传输能正常触发中断 */
        xmda_engine_irq_rearm(engine);
        ret = -ETIMEOUT;
     } else if (engine->dma_status & (engine->dir == DMA_TO_DEVICE ?
                XDMA_STAT_H2C_ERR_MASK : XDMA_STAT_C2H_ERR_MASK)) {
        ret = -EIO;
     } else
        ret = 0;

unmap_sgl:
     if (!dma_mapped && sgt->nents) {
        dma_unmap_sg(&xdev->pdev->dev, sgt->sgl, sgt->orig_nents, engine->dir);
        sgt->nents = 0;
     }

     return ret;
}

static ssize_t char_sgdma_read_write(struct file *file, const char __user *buf,
                                        size_t count, loff_t *pos, bool write)
{
    int ret = 0;
    struct xdma_cdev *xcdev = (struct xdma_cdev *)file->private_data;
    struct xdma_engine *engine = xcdev->engine;
    struct xdma_sglist_res *sglist_res = &engine->sglist_res;

    ret = xcdev_cheak(__func__, xcdev, 1);
    if (ret)
        return ret;

    if (count == 0)
        return 0;

    /* 方向一致性检查 */
    if ((write && engine->dir != DMA_TO_DEVICE) ||
        (!write && engine->dir != DMA_FROM_DEVICE)) {
        return -EINVAL;
    }

    /* 流式C2H引擎由环形缓冲持续接收，禁止通过 read() 读取 */
    if (engine->streaming && engine->dir == DMA_FROM_DEVICE) {
        return -EINVAL;
    }

    /* 地址对齐校验 */
    ret = check_transfer_align(engine, buf, count, *pos, 1);
    if (ret)
        return ret;

    /* sglist_res、描述符表等是按引擎分配的，而非文件。同一引擎上的两个调用者
     * (两个进程打开同一/dev节点会在引擎运行时相互覆盖对方的描述符，
     * 所以需要xfer_lock串行化) */
    if (mutex_lock_interruptible(&engine->xfer_lock))
        return -ERESTARTSYS;

    /* 引擎硬件挂起(hw_hang)后拒绝后续传输，防止继续DMA到已释放内存 */
    if (engine->hw_hang) {
        mutex_unlock(&engine->xfer_lock);
        return -EIO;
    }

    /* 钉扎用户 buffer + 建立 scatterlist (零拷贝) */
    ret = xdma_map_user_buf_to_sgl(sglist_res, buf, count, write);
    if (ret) {
        mutex_unlock(&engine->xfer_lock);
        return ret;
    }

    /* 按方向执行传输 */
    if (engine->dir == DMA_FROM_DEVICE)
        ret = xdma_sglist_transfer(engine, *pos, false, c2h_timeout);
    else
        ret = xdma_sglist_transfer(engine, *pos, false, h2c_timeout);

    if (!engine->hw_hang)
        xdma_unmap_user_buf(sglist_res, write);

    mutex_unlock(&engine->xfer_lock);

    if (ret)
        return ret;
    else
        return count;
}

/* H2C写 (用户buffer -> FPGA) */
static ssize_t char_sgdma_write(struct file *file, const char __user *buf,
                                size_t count, loff_t *pos)
{
    return char_sgdma_read_write(file, buf, count, pos, true);
}

/* C2H读 (FPGA -> 用户buffer) */
static ssize_t char_sgdma_read(struct file *file, char __user *buf,
                                size_t count, loff_t *pos)
{
    return char_sgdma_read_write(file, buf, count, pos, false);
}

/* --- 设置FPGA设备端偏移地址 ---
 * 对SG-DMA设备节点，lseek设置的f_pos即为FPGA端的目标地址
 * H2C write时是DMA目的地址(dst), C2H read时是DMA源地址(src)
 * 用户空间通过lseek(fd, 0x01000000, SEEK_SET)s设定FPGA地址 */
static loff_t char_sgdma_llseek(struct file *file, loff_t off, int whence)
{
    loff_t new_pos = 0;
    switch (whence) {
        case 0:
            new_pos = off;
            break;
        case 1:
            new_pos = file->f_pos + off;
            break;
        case 2:
            new_pos = UINT_MAX + off;
            break;
        default:
            return -EINVAL;
    }
    if (new_pos < 0)
        return -EINVAL;

    file->f_pos = new_pos;

    return new_pos;
}

static int char_sgdma_mmap(struct file *file, struct vm_area_struct *vma)
{
    struct xdma_cdev *xcdev = file->private_data;
    struct xdma_engine *engine;
    struct kp_dmamem *pmem;
    unsigned long vsize = vma->vm_end - vma->vm_start;
    unsigned long long off = (unsigned long long)(vma->vm_pgoff) << PAGE_SHIFT;
    unsigned long index;
    u32 blk;
    int ret;

    ret = xcdev_check(__func__, xcdev, 1);
    if (ret)
        return ret;

    if (!(vma->vm_flags & VM_SHARED))
        return -EINVAL;
    engine = xcdev->engine;

    /* 仅对流式C2H引擎以及已分配的环形缓冲有效 */
    if (!(engine->streaming && engine->dir == DMA_FROM_DEVICE) || !engine->p_ring)
        return -EPERM;

    blk = engine->p_ring->ring_block_alloc_bytes;
    /* 偏移量必须按块大小对齐，才能精确定位到某一块 */
    if (blk == 0 || (off % blk) != 0)
        return -EINVAL;
    index = off / blk;
    if (index >= XDMA_RING_NUM_BLOCKS)
        return -EINVAL;

    pmem = &engine->p_ring->ring_block[index];
    if (!pmem->cpu_virtual_addr || vsize > pmem->dma_len)
        return -EINVAL;

    vma->vm_pgoff = 0;
    ret = dma_mmap_coherent(&engine->xdev->pdev->dev, vma,
                pmem->cpu_virtual_addr,
                pmem->dma_bus_addr,
                pmem->dma_len);
    vma->vm_pgoff = off >> PAGE_SHIFT;

    return ret;
}

/* SG-DMA字符设备文件操作表 */
static const struct file_operaions sgdma_fops = {
    .owner = THIS_MODULE,
    .open = char_sgdma_open,
    .release = char_sgdma_close,
    .write = char_sgdma_write,
    .read = char_sgdma_read,
    .unlocked_ioctl = char_sgdma_ioctl,
    .llseek = char_sgdma_llseek,
    .mmap = char_sgdma_mmap,
};


void cdev_sddma_init(struct xdma_cdev *xcdev)
{
    cdev_init(&xcdev->cdev, &sgdma_fops);
}