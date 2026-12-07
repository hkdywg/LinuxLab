/*
* xdma_cdev.h
*   Video Card Character Device, user for create and management /dev/xdma* node
*
*  (C) 2026.12.04 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#ifndef _xdma_CDEV_H_
#define _xdma_CDEV_H_

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/uaccess.h>
#include <linux/errno.h>

// 字符设备次设备号起始值
#define xdma_MINOR_BASE    (0)
// 字符设备次设备号数量
#define xdma_MINOR_COUNT   (128)

// 字符设备初始化及清理操作
int xdma_cdev_init();
void xdma_cdev_cleanup(void);

// 字符设备file操作
int char_open(struct inode *inode, struct file *file);
int char_close(struct inode *inode, struct file *file);

int xdma_check(const char *fname, struct xdma_cdev *vcdev, bool check_engine);


#endif
