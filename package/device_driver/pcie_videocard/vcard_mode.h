/*
* vcard_mode.h
*   Video Card Character Device, user for create and management /dev/vcard* node
*
*  (C) 2026.12.04 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#ifndef _VCARD_MODE_H_
#define _VCARD_MODE_H_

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

// 字符设备结构: 每个 /dev/vcard* 节点对应一个实例
struct vcard_cdev {
    unsigned long magic;            // 结构体magic校验
    struct vcard_pci_dev *vpdev;    // PCI设备结构体指针
    struct vcard_dev *vdev;         // vcard设备结构体指针
    dev_t cdevno;                   // 字符设备号
    struct cdev cdev;               // 内核字符设备嵌入结构
    int bar;                        // 硬件访问所需的BAR索引
    unsigned long base;             // BAR访问偏移
    struct vdma_engine *engine;     // 关联的DMA引擎
    struct xdma_user_irq *user_irq; // 关联的用户中断 (events 节点)
    struct device *sys_device;      // sysfs节点
    spinlock_t lock;
};

#endif
