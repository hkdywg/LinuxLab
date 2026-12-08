/*
* xdma_mod.c
*   Video Card Character Device, user for create and management /dev/xdma* node
*
*  (C) 2026.12.08 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#include <linux/ioctl.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/aer.h>

#include "libdma.h"
#include "xdma_mod.h"
#include "xdma_cdev.h"

extern unsigned int h2c_timeout;
extern unsigned int c2h_timeout;

/* 已探测到的设备实例计数 */
static int xpdev_cnt = 0;

static const struct pci_device_id pci_ids[] = {
    {VCARD_DEFAULT_VENDOR_ID, VCARD_DEFAULT_DEVICE_ID, PCI_ANY_ID, VCARD_X1_DEVICE_ID, 0, 0},
    {0,}
}
MODULE_DEVICE_TABLE(pci, pci_ids);

static struct xdma_pci_dev *xpdev_alloc(struct pci_dev *pdev)
{
    struct xdma_pci_dev *xpdev = kmalloc(sizeof(*pdev), GFP_KERNEL);
    if (!xpdev)
        return NULL;
    memset(xpdev, 0, sizeof(*xpdev));

    xpdev->magic = MAGIC_DEVICE;
    xpdev->pdev = pdev;
    xpdev->user_max = MAX_USER_IRQ;
    xpdev->h2c_channel_max = XDMA_CHANNEL_NUM_MAX;
    xpdev->c2h_channel_max = XDMA_CHANNEL_NUM_MAX;

    xpdev_cnt++;

    return xpdev;
}

static void xpdev_free(struct xdma_pci_dev *xpdev)
{
    struct xdma_dev *xdev = xpdev->xdev;

    xpdev_destroy_interfaces(xpdev);
    xpdev->xdev = NULL;

    xdma_module_release(xpdev->pdev, xdev);
    xpdev_cnt--;

    kfree(xpdev);
}

/* PCI设备探测入口 */
static int probe_one(struct pci_dev *pdev, const struct pci_device_id *id)
{
    int ret = 0;
    struct xdma_pci_dev *xpdev = NULL;
    struct xdma_dev *xdev;
    struct xdma_engine *engine = NULL;
    void *handle;

    xpdev = xpdev_alloc(pdev);
    if (!xpdev)
        return -ENOMEM;

    handle = xdma_module_init(VCARD_DRV_MODULE_NAME, pdev, &xpdev->user_max,
        &xpdev->h2c_channel_max, &xpdev->c2h_channel_max);
    if (!handle) {
        ret = -EINVAL;
        goto err_out;
    }

    if (xpdev->user_max) {
        u32 mask = (1 << xpdev->user_max) - 1;
        ret = xdma_uer_isr_enable(handle, mask);
        if (ret)
            goto err_out;
    }
    xdev = xdev_find_by_pdev(pdev);
    if (!xdev) {
        ret = -EINVAL;
        goto err_out;
    }

    if (handle != xdev) {
        ret = -EINVAL;
        goto err_out;
    }

    if (xdev->h2c_channel_max)
        engine = &xdev->engine_h2c[0];
    else if (xdev->c2h_channel_max)
        engine = &xdev->engine_c2h[0];
    else
        engine = NULL;

    xpdev->xdev = handle;

    ret = xpdev_create_interfaces(xpdev);
    if (ret)
        goto err_out;

    drv_set_drvdata(&pdev->dev, xpdev);
    return 0;

err_out:
    xpdev_free(xpdev);
    return ret;
}

static void remove_one(struct pci_dev *pdev)
{
    struct xdma_pci_dev *xpdev;
    if (!pdev)
        return;

    xpdev = dev_get_drvdata(&pdev->dev);
    if (!xpdev)
        return;

    xpdev_free(xpdev);
    dev_set_drvdata(&pdev->dev, NULL);
}

/* PCI AER错误回调表 */
staitc const struct pci_error_handlers xdma_err_handler = {
    .error_detected = xdma_error_detected,
    .slot_reset = xdma_slot_reset,
    .resume = xdma_error_resume,
    .reset_prepare = xdma_reset_prepare,
    .reset_done = xdma_reset_done,
};

/* PCI驱动结构: 绑定设备ID表、probe/remove回调、AER错误处理 */
static struct pci_driver pci_driver = {
    .name = VCARD_DRV_MODULE_NAME,
    .id_table = pci_ids,
    .probe = probe_one,
    .remove = remove_one,
    .err_handler = &xdma_err_handler,
};

/* 模块初始化入口 */
static int xdma_mod_init(void)
{
    int ret;

    ret = xdma_cdev_init();
    if (ret)
        return ret;

    ret = pci_register_driver(&pci_driver);
    if (ret)
        xdma_cdev_cleanup();

    return ret;
}

static void xdma_mod_exit(void)
{
    pci_unregister_driver(&pci_driver);
    xdma_cdev_cleanup();
}

module_init(xdma_mod_init);
module_exit(xdma_mod_exit);

MODULE_AUTHOR("ywg");
MODULE_DESCRIPTION("vcard driver");
MODULE_LICENSE("GPLV2");