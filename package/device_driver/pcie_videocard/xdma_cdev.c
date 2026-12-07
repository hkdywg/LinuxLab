/*
* xdma_cdev.c
*   Video Card Character Device, user for create and management /dev/xdma* node
*
*  (C) 2026.12.04 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#include "xdma_cdev.h"

static struct class *xdma_class;

int xdma_cdev_init(void)
{
    xdma_class = drv_class_create(THIS_MODULE, xdma_DEV_NODE_NAME);
}