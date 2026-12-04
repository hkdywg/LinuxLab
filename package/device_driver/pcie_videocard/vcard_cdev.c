/*
* vcard_cdev.c
*   Video Card Character Device, user for create and management /dev/vcard* node
*
*  (C) 2026.12.04 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#include "vcard_cdev.h"

static struct class *vcard_class;

int vcard_cdev_init(void)
{
    vcard_class = drv_class_create(THIS_MODULE, VCARD_DEV_NODE_NAME);
}