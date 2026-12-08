/*
* xdma_mode.h
*   Video Card Character Device, user for create and management /dev/xdma* node
*
*  (C) 2026.12.04 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#ifndef _xdma_MODE_H_
#define _xdma_MODE_H_

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/uaccess.h>
#include <linux/errno.h>
#include <linux/types.h>

// ====================== 结构体magic校验常量========================
#define MAGIC_ENGINE    0x11112222UL
#define MAGIC_DEVICE    0x33334444UL
#define MAGIC_CHAR      0x55556666UL
#define MAGIC_BITSTREAM 0x77778888UL

// 字符设备结构: 每个 /dev/xdma* 节点对应一个实例
struct xdma_cdev {
    unsigned long magic;            // 结构体magic校验
    struct xdma_pci_dev *vpdev;    // PCI设备结构体指针
    struct xdma_dev *vdev;         // xdma设备结构体指针
    dev_t cdevno;                   // 字符设备号
    struct cdev cdev;               // 内核字符设备嵌入结构
    int bar;                        // 硬件访问所需的BAR索引
    unsigned long base;             // BAR访问偏移
    struct vdma_engine *engine;     // 关联的DMA引擎
    struct xdma_user_irq *user_irq; // 关联的用户中断 (events 节点)
    struct device *sys_device;      // sysfs节点
    spinlock_t lock;
};

struct xdma_pci_dev {
    unsigned long magic;                                            // 魔数校验
    struct pci_dev *pdev;                                           // pci设备结构
    struct xdma_dev *vdev;                                         // 底层xdma设备实例
    int major;                                                      // 主设备号
    int instance;                                                   // 设备实例号(第几张卡)
    int user_max;                                                   // 用户逻辑通道最大数
    int c2h_channel_max;                                            // C2H (Card -> Host) DMA通道最大数
    int h2c_channal_max;                                            // H2C (Host -> Card) DMA通道最大数

    unsigned int flags;                                             // 设备状态标志
    // 各类字符设备结构
    struct xdma_cdev ctrl_cdev;                                    // 控制节点
    struct xdma_cdev sgdma_c2h_cdev[xdma_CHANNEL_NUM_MAX];        // C2H SG-DMA节点数组
    struct xdma_cdev sgdma_h2c_cdev[xdma_CHANNEL_NUM_MAX];        // H2C SG-DMA节点数组
    struct xdma_cdev events_cdev[16];                              // 事件节点数组

    struct xdma_cdev user_cdev;                                    // 用户BAR节点
    struct xdma_cdev xvc_cdev;                                     // XVC节点

    void *private_data;                                             // 私有数据指针
};

struct cdev_async_io {
    struct kiocb *iocb;             // 内核异步I/O控制块
    struct xdma_io_cb *cb;         // DMA I/O回调结构
    bool write;                     // 方向: true=写(H2C), false=读(C2H)
    bool cancel;                    // 取消标志
    int cmpl_cnt;                   // 已完成描述符计数
    int req_cnt;                    // 请求描述符计数
    spinlock_t lock;                // 并发保护自旋锁
    struct work_struct wrk_itm;     // 异步I/O工作队列项
    struct cdev_async_io *next;     // 下一个异步I/O请求
    ssize_t res;                    // 主结果 (传输字节数)
    ssize_t res2;                   // 辅助结果
    int err_cnt;                    // 错误计数
};

#endif
