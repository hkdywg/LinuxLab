/*
* libxdma.h
*   Video Card Character Device, user for create and management /dev/xdma* node
*
*  (C) 2026.12.07 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#ifndef XDMA_LIB_H
#define XDMA_LIB_H

#include <linux/version.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/module.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0)
#include <linux/dma-map-ops.h>
#else
#include <linux/dma-mapping.h>
#endif
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/pci.h>
#include <linux/workqueue.h>
#include <linux/eventfd.h>
#include <linux/mutex.h>
#include <linux/delay.h>

#include "xdma_def.h"

/* DMA一致性内存块描述: CPU虚拟地址 + 总线地址 + 长度 + 页数
 * 有意不存cpu_physical_addr: virt_to_phys()对dma_alloc_coherent()内存无效
 * 用户空间映射必须用 dma_mmap_coherent()而非手动计算PFN */
struct kp_dmamem {
    size_t dma_len;
    dma_addr_t dma_bus_addr;
    uint8_t* cpu_virtual_addr;
    uint32_t page_count;
};

/* SG-DMA传输资源: 用户buffer的scatter-gather映射与sw描述符数组
 * pages/sgt用于pin用户页面并做dma_map_sg
 * p_sdesc是展平后的软件描述符数组
 * dma_desc是分配给硬件描述符表的coherent内存 */
struct xdma_sglist_res {
    unsigned int pages_nr;
    struct sg_table sgt;
    struct page **pages;

    unsigned int alloc_sw_desc_cnt;
    unsigned int sw_desc_cnt;
    struct sw_desc *p_sdesc;
    unsigned int total_len;

    struct kp_dmamem dma_des;
};

/* DMA引擎结构: 一个H2C或者C2H通道的完整状态
 * 包含硬件寄存器指针、引擎配置/状态标识(位域)、中断信息、传输串行化锁
 * 以及DMA完成队列 */
struct xdma_engine {
    unsigned long magic;                // 结构体魔数，用于合法性校验
    struct xdma_dev *xdev;              // 所属设备
    char name[16];                      // 引擎名称
    int version;

    /* 硬件寄存器地址偏移 */
    struct engine_regs *regs;           // 控制寄存器BAR偏移
    struct engine_sgdma_regs *sgdma_regs;   // SG-DMA寄存器BAR偏移

    /* 引擎状态、配置和标志 */
    enum dma_data_direction dir;        // 传输方向: H2C(DMA_TO_DEVICE)/C2H(DMA_FROM_DEVIEC)
    u8 addr_align;                      // 源/目的地址对齐要求(字节)
    u8 len_granularity;                 // 传输长度粒度(必须是它的整数倍)
    u8 addr_bits;                       // 硬件数据通路地址位宽
    u8 channel:2;                       // 通道号0~3
    u8 streaming:1;                     // 1=AXI-ST流模式，0=AXI-MM内存映射模式
    u8 noon_incr_addr:1;                // 是否使用非递增寻址
    u8 device_open:1;                   // 引擎节点是否已经打开(仅ST模式)
    u8 running:1;                       // 驱动是否已启动引擎
    u8 st_stopping:1;                   // ST C2H引擎是否正在停止
    u8 filler:1;

    int max_extra_adj;                  // 描述符预取能力
    u32 status;                         // 设备状态
    u32 interrupt_enable_mask_value;    // 仅MSI-X模式使用: 存储每个引擎的中断使能掩码值

    spinlock_t lock;                    // 并发保护
    int prev_cpu;                       // 记录最后一次加锁的CPU
    int msix_irq_line;                  // 本引擎的MSI-X向量号
    u32 irq_bitmask;                    // 本引擎的中断掩码
    struct work_struct work;            // 中断处理的工作队列

    atomic_t dma_finish;                // DMA完成标志
    u32 xfer_desc_cnt;                  // 正在运行的SG传输的描述符数
    u32 dma_status;                     // engine_service()累积的错误状态
    bool hw_hang;                       // 引擎始终未空闲、资源已泄露(需复位)
    struct mutex xfer_lock;             // 串行化本引擎上的SG传输
    struct swait_queue_head wq_dma_done;// DMA完成等待队列

    struct xdma_sglist_res sglist_res;  // MM和ST-H2C: pin用户界面 + dma_map_sg
    struct engine_ring_data *p_ring;    // 用于ST C2H引擎的环形缓冲
};

/* 用户中断管理结构 (0~15共16个用户中断) */
struct xdma_user_irq {
    struct xdma_dev *dev;               // 所属设备
    u8 user_idx;                        // 0 ~ 15
    u8 events_irq;                      // 累积的IRQ次数
    spinlock_t events_lock;             // 保护event_irq的锁
    wait_queue_head_t events_wq;        // 等待线程同步队列
    irq_handler_t handler;              // 自定义中断处理函数

    void *dev;                          // 传给handler的设备指针
};

#define VCARD_LOGIC_CHANNEL_MAX         (8)

/* XDMA PCIe设备核心结构: 包含BAR映射、引擎数组、中断信息、eventfd上下文 */
#define XDEV_FLAG_OFFLINE               0x01 // 设备离线标志
struct xdma_dev {
    struct list_head list_head;         // 设备全局链表节点
    struct list_head rcu_node;          // RCU链表节点

    unsigned long magic;                // 结构体魔数，用于合法性校验
    struct pci_dev *pdev;               // PCI设备结构
    int idx;                            // 设备序号
    char display_name[32];              // 显示名称

    unsigned int poll_mode;             // 1=轮询，0=中断(默认)
    const char *mod_name;               // 模块名称

    spinlock_t lock;                    // 保护并发访问
    unsigned int flags;                 // XDEV_FLAG_*标志

    /* PCIe BAR管理 */
    spinlock_t bar_lock[XDMA_BAR_NUM];
    void __iomem *bar[XDMA_BAR_NUM];            // 已映射BAR的虚拟地址
    resource_size_t map_bar_len[XDMA_BAR_NUM];  // 已映射BAR的实际长度

    int user_bar_idx;                   // 用户逻辑BAR索引
    int config_bar_idx;                 // XDMA配置BAR索引
    int regions_in_user;                // probe时设备是否已经被占用
    int got_regions;                    // probe是否成功获得资源区域

    /* 寄存器指针 (映射到配置BAR内) */
    struct interrupt_regs *interrupt_regs;  // 中断寄存器(偏移0x2000)
    struct sgdma_common_regs *sg_com_regs;  // SGDMA公共寄存器(偏移0x6000)

    int user_max;                       // 可用用户中断数
    int c2h_channel_max;                // 实际探测到的C2H通道数
    int h2c_channel_max;                // 实际探测到的H2C通道数

    /* 中断管理 */
    int irq_line;                       // 分配的中断线号(-1表示未分配)
    int msi_enable;                     // MSI是否已启用
    int msix_enable;                    // MSI-X是否已启用
    struct xdma_user_irq user_irq[16];  // 用户IRQ管理
    unsigned int mask_irq_user;         // 已启用的用户中断掩码

    /* XDMA引擎管理 */
    int engines_num;                    // 总引擎数
    u32 mask_irq_h2c;                   // 所有H2C引擎的中断位掩码
    u32 mask_irq_c2h;                   // 所有C2H引擎的中断位掩码
    struct xdma_engine engine_h2c[XDMA_CHANNEL_NUM_MAX];
    struct xdma_engine engine_c2h[XMDA_CHANNEL_NUM_MAX];

    /* eventfd上下文: 用于通知用户空间视频/音频事件 */
    struct eventfd_ctx *evt_ctx_signal_changed[VCARD_LOGIC_CHANNEL_MAX];    // 视频信号变化
    struct eventfd_ctx *evt_ctx_read[VCARD_LOGIC_CHANNEL_MAX];              // 视频输入
    struct eventfd_ctx *evt_ctx_read_audio;                                 // 音频输入
    struct eventfd_ctx *evt_ctx_write[VCARD_LOGIC_CHANNEL_MAX];             // 视频输出
    struct eventfd_ctx *evt_ctx_audio_changed;                              // 音频采样变化
};

/* 设备标志检查/设置/清除 helper */
static inline int xdma_device_flag_check(struct xdma_dev *xdev, unsigned int f)
{
    unsigned long flags;

    spin_lock_irqsave(&xdev->lock, flags);
    if (xdev->flags & f) {
        spin_unlock_irqrestore(&xdev->lock, flags);
        return 1;
    }
    spin_unlock_irqrestore(&xdev->lock, flags);

    return 0;
}

static inline int xdma_device_flag_test_n_set(struct xdma_dev *xdev,
                        unsigned int f)
{
    unsigned long flags;
    int rv = 0;

    spin_lock_irqsave(&xdev->lock, flags);
    if (xdev->flags & f)
        rv = 1;
    else
        xdev->flags |= f;

    spin_unlock_irqstore(&xdev->lock, flags);

    return rv;
}

static inline void xdma_device_flag_set(struct xdma_dev *xdev, unsigned int f)
{
    unsigned long flags;

    spin_lock_irqsave(&xdev->lock, flags);
    xdev->flags |= f;
    spin_unlock_irqstore(&xdev->lock, flags);
}

static inline void xdma_device_flag_clear(struct xdma_dev *xdev, unsigned int f)
{
    unsigned long flags;

    spin_lock_irqsave(&xdev->lock, flags);
    xdev->flags &= ~f;
    spin_unlock_irqstore(&xdev->lock, flags);
}

/* DMA一致性内存分配/释放 */
int kp_dmamem_alloc(struct xdma_dev *pdev, size_t dma_len, struct kp_dmamem *pmem);
int kp_dmamem_free(struct xdma_dev *pdev, struct kp_dmamem *pmem);

/* 根据pci_dev查找对应的xdma_dev实例 */
struct xdma_dev *xdev_find_by_pdev(struct pci_dev *pdev);

/* 模块初始化/释放主入口 */
void *xdma_module_init(const char *name, struct pci_dev *pdev, int *user_max,
            int *h2c_channel_max, int *c2h_channel_max);
void xdma_module_release(struct pci_dev *pdev, void *dev_handl);


/* 用户中断使能/禁用 */
int xdma_user_urq_enable(void *dev_handl, unsigned int mask);
int xdma_user_urq_disable(void *dev_handl, unsigned int mask);

/* 设备下线上线(AER错误恢复/热恢复) */
void xdma_device_offline(struct pci_dev *pdev, void *dev_handle);
void xdma_device_online(struct pci_dev *pdev, void *dev_handle);

/* DMA引擎控制 */
int xdma_engine_stop(struct xdma_engine *engine);
int xdma_engine_start(struct xdma_engine *engine, dma_addr_t desc_bus,
        int desc_count, u32 first_adj);
int xdma_engine_wait_idle(struct xdma_engine *engine, unsigned int timeout_us);
bool xdma_engine_check_done(struct xdma_engine *engine);
void xdma_engine_irq_rearm(struct xdma_engine *engine);
u32 xdma_get_next_adj(unsigned int remaining, u32 next_lo);

void xdma_free_sdesc(struct xdma_sglist_res *sglist_res);

/* 引擎中断禁用/重新使能 */
void engine_irq_disable(struct xdma_engine *engine);
void engine_irq_reenable(struct xdma_engine *engine);

#endif
