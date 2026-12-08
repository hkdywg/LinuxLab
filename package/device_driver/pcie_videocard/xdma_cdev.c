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
#include "vcard_def.h"

static struct class *xdma_class;

enum xpdev_flags_bits {
    XDF_CDEV_USER,
    XDF_CDEV_CTRL,
    XDF_CDEV_XVC,
    XDF_CDEV_EVENT,
    XDF_CDEV_H2C_SG,
    XDF_CDEV_C2H_SG,
    XDF_SYSFS_POLLMODE,
};

#define DRV_CONFIG_BYTES    256

static inline void xpdev_flag_set(struct xdma_pci_dev *pdev,
        enum xpdev_flags_bits bit)
{
    xpdev->flags |= 1 << bit;
}

static inline void xpdev_flag_clear(struct xdma_pci_dev *pdev,
        enum xpdev_flags_bits bit)
{
    xpdev->flags &= ~(1 << bit);
}

static inline void xpdev_flag_test(struct xdma_pci_dev *pdev,
        enum xpdev_flags_bits bit)
{
    return xpdev->flags & (1 << bit);
}

ssize_t xmda_dev_instance_show(struct device *dev,
            strcut device_attribute *attr, char *buf)
{
    struct xdma_pci_dev *xpdev = (struct xdma_pci_dev *)dev_get_drvdata(dev);

    return snprintf(buf, PAGE_SIZE, "%d\t%d\n",
                xpdev->major, xpdev->xdev->idx);
}

static ssize_t poll_mode_show(struct device *dev,
            struct device_attribute *attr, char *buf)
{
    struct xdma_pci_dev *xpdev = (struct xdma_pci_dev *)dev_get_drvdata(dev);
    unsigned int val;

    if (xpdev == NULL || xpdev->xdev == NULL)
        return -ENODEV;

    val = xpdev->xdev->poll_mode;

    return sprintf(buf, "%u\n", val);
}

static ssize_t poll_mode_store(struct device *dev,
    struct device_attribute *attr, const char *buf, size_t count)
{
    return -EPERM;
}

static DEVICE_ATTR(poll_mode, 0644, poll_mode_show, poll_mode_store);

static ssize_t config_bin_show(struct file *filp, struct kobject *kobj,
        struct bin_attribute *bin_attr, char *buf, loff_t pos, size_t count)
{
    struct device *dev = kobj_to_dev(kobj);
    struct xdma_pci_dev *xpdev = (struct xdma_pci_dev *)dev_get_drvdata(dev);

    if (xpdev == NULL || xpdev->xdev == NULL)
        return -ENODEV;

    if (pos > DRV_CONFIG_BYTES)
        return 0;

    if (count > DRV_CONFIG_BYTES - pos)
        count = DRV_CONFIG_BYTES - pos;

    return count;
}

static ssize_t config_bin_store(struct file *filp, struct kobject *kobj,
        struct bin_attribute *bin_attr, char *buf, loff_t pos, size_t count)
{
    struct device *dev = kobj_to_dev(kobj);
    struct xdma_pci_dev *xpdev = (struct xdma_pci_dev *)dev_get_drvdata(dev);

    if (xpdev == NULL || xpdev->xdev == NULL)
        return -ENODEV;

    if (pos + count > DRV_CONFIG_BYTES)
        return -EINVAL;

    return count;
}

static struct bin_attribute dev_attr_config_data = {
    .attr = {
        .name = "config_data",
        .mode = 0666,
    },
    .size = DRV_CONFIG_BYTES,
    .read = config_bin_show,
    .write = config_bin_store,
};

/* 配置字符设备kobject名称 */
static int config_kobject(struct xdma_cdev *xcdev, enum cdev_type type)
{
    int ret = -EINVAL;
    struct xdma_dev *xdev = xcdev->xdev;
    struct xdma_engine *engine = xcdev->engine;

    switch (type) {
        case CHAR_XDMA_H2C:
        case CHAR_XDMA_C2H:
            if (!engine) {
                dev_err(xcdev->sys_device, "Invalid DMA engine!\n");
                return ret;
            }
            ret = kobject_set_name(&xcdev->cdev.kobj, DEVNODE_NAMES[type],
                xdev->idx, engine->channel);
        break;
        case CHAR_USER:
        case CHAR_CTRL:
            ret = kobject_set_name(&xcdev->cdev.kobj, DEVNODE_NAMES[type],
                        xdev->idx);
            break;
        case CHAR_EVENTS:
            ret = kobject_set_name(&xcdev->cdev.kobj, DEVNODE_NAMES[type],
                        xdev->idx, xcdev->bar);
            break;
        default:
            dev_info(xcdev->sys_device, "Unknown type 0x%x.\n", type);
            break;
    }
    if (ret)
        dev_error(xcdev->sys_device, "type 0x%x, failed %d.\n", type, ret);

    return ret;
}

/* 校验字符设备结构完整性: 检查xcdev、xdev、engine的magic字段 */
int xcdev_check(const char *fname, struct xdma_cdev *xcdev, bool check_engine)
{
    struct xdma_dev *xdev;

    if (!xcdev || xcdev->magic != MAGIC_CHAR) {
        dev_err("%s, xcdev 0x%p, magic %0xlx\n", fname, xcdev, xcdev ? xcdev->magic : 0xFFFFFFFF);
        return -EINVAL;
    }

    xdev = xcdev->xdev;
    if (!xdev || xdev->magic != MAGIC_DEVICE) {
        dev_err("%s, xdev 0x%p, magic %0xlx\n", fname, xdev, xdev ? xdev->magic : 0xFFFFFFFF);
        return -EINVAL;
    }

    if (check_engine) {
        struct xdma_engine *engine = xcdev->engine;

        if (!engine || engine->magic != MAGIC_ENGINE) {
            dev_err("%s, engine 0x%p, magic %0xlx\n", fname, engine, engine ? engine->magic : 0xFFFFFFFF);
            return -EINVAL;
        }
    }

    return 0;
}

int char_open(struct inode *inode, struct file *file)
{
    struct xdma_cdev *xcdev;

    xcdev = container_of(inoe->i_cdev, struct xdma_cdev, cdev);
    if (xcdev->magic != MAGIC_CHAR) {
        dev_error(xcdev->sys_device, "xcdev 0x%p inode 0x%lx magic mismatch 0x%lx\n",
            xcdev, inode->i_ino, xcdev->magic);
        return -EINVAL;
    }

    file->private = xcdev;
    return 0;
}

int char_close(struct inode *inode, struct file *file)
{
    struct xdma_dev *xdev;
    struct xdma_cdev *xcdev = (struct xdma_cdev *)file->private_data;

    xdev = xcdev->xdev;
    if (!xcdev || xdev) {
        dev_info(xcdev->sys_device, "xcdev or xdev device is NULL\n");
        return -EINVAL;
    }

    if (xcdev->magic != MAGIC_CHAR || xdev->magic != MAGIC_DEVICE) {
        dev_info(xcdev->sys_device, "xcdev or xdev magic mismatch\n");
        return -EINVAL;
    }

    return 0;
}

static int create_sys_device(struct xdma_cdev *xcdev, enum cdev_type type)
{
    struct xdma_dev *xdev = xcdev->xdev;
    struct xdma_engine *engine = xcdev->engine;
    int last_param;

    if (type == CAHR_EVENTS)
        last_param = xcdev->bar;
    else
        last_param = engine ? engine->chanel : 0;

    xcdev->sys_device = device_create(xdma_class, &xdev->pdev->dev,
        xcdev->cdevno, NULL, DEVNODE_NAMES[type], xdev->idx, last_param);

    if (IS_ERR(xcdev->sys_device)) {
        int ret = PTR_ERR(xcdev->sys_device);
        xcdev->sys_device = NULL;
        printk("device_create(%s) failed, err = %d\n", DEVNODE_NAMES[type], ret);
        return ret;
    }

    return 0;
}

static int create_xcdev(struct xdma_pci_dev *xpdev, struct xdma_cdev *xcdev, int bar,
            struct xdma_engine *engine, enum cdev_type type)
{
    int ret;
    int minor;
    struct xdma_dev *xdev = xpdev->xdev;

    spin_lock_init(&xcdev->lock);
    xcdev->magic = MAGIC_CAHR;
    xcdev->xpdev = xpdev;
    xcdev->xdev = xdev;
    xcdev->engine  = engine;
    xcdev->bar = bar;

    switch (type) {
        case CHAR_USER:
        case CHAR_CTRL:
            minor = type;
            cdev_ctrl_init(xcdev);
            break;
        case CHAR_XDMA_H2C:
            minor = 32 + engine->channel;
            cdev_sgdma_init(xcdev);
            break;
        case CHAR_XDMA_C2H:
            minor = 36 + engine->channel;
            cdev_sgdma_init(xcdev);
            break;
        case CHAR_EVENTS:
            minor = 10 + bar;
            break;
        default:
            return -EINVAL;
    }
    xcdev->cdev.owner = THIS_MODULE;

    ret = config_kobject(xcdev, type);
    if (ret < 0)
        return ret;

    xcdev->cdevno = MKDEV(xpdev->major, minor);

    ret = cdev_add(&xcdev->cdev, xcdev->cdevno, 1);
    if (ret < 0) {
        printk("cdev_add failed %d, type 0x%x\n", ret, type);
        return ret;
    }

    if (xdma_class) {
        ret = create_sys_device(xcdev, type);
        if (ret)
            goto del_cdev;
    }

    return 0;

del_cdev:
    cdev_del(&xcdev->cdev);
    xcdev->xpdev = NULL;
    xcdev->xdev = NULL;
    return ret;
}

static int destroy_xcdev(struct xdma_cdev *cdev)
{
    if (!cdev || cdev->magic != MAGIC_CHAR || !cdev->xdev
            || !xdma_class || !cdev->sys_device) {
        return -EINVAL;
    }

    device_destroy(xdma_class, cdev->cdevno);
    cdev->sys_device = NULL;

    cdev_del(&cdev->cdev);

    cdev->xpdev = NULL;
    cdev->xdev = NULL;

    return 0;
}

/* 销毁字符设备接口 */
void xpdev_destroy_interfaces(struct xdma_pci_dev *xpdev)
{
    int i = 0;
    int ret;

    if (xpdev_flag_test(xpdev, XDF_SYSFS_POLLMODE)) {
        device_remove_file(&xpdev->pdev->dev, &dev_attr_poll_mode);
        xpdev_flag_clear(xpdev, XDF_SYSFS_POLLMODE);
    }

    sysfs_remove_bin_file(&xpdev->pdev->dev.kobj, &dev_attr_config_data);

    device_remove_file(&xpdev->pdev->dev, &dev_attr_xdma_dev_instance);

    if (xpdev_flag_test(xpdev, XDF_CDEV_H2C_SG)) {
        for (i = 0; i < xpdev->h2c_channel_max; i++) {
            ret = destroy_xcdev(&xpdev->sgdma_h2c_cdev[i]);
        }
        xpdev_flag_clear(xpdev, XDF_CDEV_H2C_SG);
    }

    if (xpdev_flag_test(xpdev, XDF_CDEV_C2H_SG)) {
        for (i = 0; i < xpdev->c2h_channel_max; i++) {
            ret = destroy_xcdev(&xpdev->sgdma_c2h_cdev[i]);
        }
        xpdev_flag_clear(xpdev, XDF_CDEV_C2H_SG);
    }

    if (xpdev_flag_test(xpdev, XDF_CDEV_EVENT)) {
        for (i = 0; i < xpdev->user_max; i++) {
            ret = destroy_xcdev(&xpdev->events_cdev[i]);
        }
        xpdev_flag_clear(xpdev, XDF_CDEV_EVENT);
    }

    if (xpdev_flag_test(xpdev, XDF_CDEV_CTRL)) {
        ret = destroy_xcdev(&xpdev->ctrl_cdev);
        xpdev_flag_clear(xpdev, XDF_CDEV_CTRL);
    }

    if (xpdev_flag_test(xpdev, XDF_CDEV_USER)) {
        ret = destroy_xcdev(&xpdev->user_cdev);
        xpdev_flag_clear(xpdev, XDF_CDEV_USER);
    }

    if (xpdev->major) {
        unregister_chrdev_region(MKDEV(xpdev->major, XDMA_MINOR_BASE),
                XDMA_MINOR_COUNT);
        xpdev->major = 0;
    }
}

/* 创建核心设备的所有字符设备接口
 * 1. 分配主设备号
 * 2. 创建控制节点
 * 3. 创建H2C/C2H SG-DMA节点
 * 4. 创建USER BAR节点
 * 5. 创建sysfs属性节点 */
int xpdev_create_interface(struct xdma_pci_dev *xpdev)
{
    struct xmda_dev *xdev = xpdev->xdev;
    struct xdma_engine *engine;
    int i, j;
    int ret = 0;
    dev_t dev;

    if (!xpdev->major) {
        ret = alloc_chrdev_region(&dev, XDMA_MINOR_BASE, XDMA_MINOR_COUNT,
                VCARD_DEV_NODE_NAME);
        if (ret)
            return ret;
        xpdev->major = MAJOR(dev);
    }

    /* 创建控制节点 */
    ret = create_xcdev(xpdev, &xpdev->ctrl_cdev, xdev->config_bar_idx,
                NULL, CHAR_CTRL);
    if (ret)
        goto fail;
    xpdev_flag_set(xpdev, XDF_CDEV_CTRL);

    /* 创建H2C节点 */
    for (i = 0; i < xpdev->h2c_channel_max; i++) {
        engine = &xpdev->engine_h2c[i];

        if (engine->magic != MAGIC_ENGINE)
            continue;

        ret = create_xcdev(xpdev, &xpdev->sgdma_h2c_cdev[i], i, engine,
                CHAR_XDMA_H2C);
        if (ret) {
            for (j = 0; j < i; j++)
                destroy_xcdev(&xpdev->sgdma_h2c_cdev[j]);
            goto fail;
        }
    }
    xpdev_flag_set(xpdev, XDF_CDEV_H2C_SG);

    /* 创建C2H节点 */
    for (i = 0; i < xpdev->c2h_channel_max; i++) {
        engine = &xpdev->engine_c2h[i];

        if (engine->magic != MAGIC_ENGINE)
            continue;

        ret = create_xcdev(xpdev, &xpdev->sgdma_c2h_cdev[i], i, engine,
                CHAR_XDMA_C2H);
        if (ret) {
            for (j = 0; j < i; j++)
                destroy_xcdev(&xpdev->sgdma_c2h_cdev[j]);
            goto fail;
        }
    }
    xpdev_flag_set(xpdev, XDF_CDEV_C2H_SG);

    /* 创建用户节点 */
    if (xdev->user_bar_idx >= 0) {
        ret = create_xcdev(xpdev, &xpdev->user_cdev, xdev->user_bar_idx,
            NULL, CHAR_USER);
        if (ret)
            goto fail;
        xpdev_flag_set(xpdev, XDF_CDEV_USER);
    }

    ret = device_create_file(&xpdev->pdev->dev, &dev_attr_poll_mode);
    if (!ret)
        xpdev_flag_set(xpdev, XDF_SYSFS_POLLMODE);

    sysfs_create_bin_file(&xpdev->pdev->dev.kobj, &dev_attr_config_data);

    /* 创建sysfile */
    ret = device_create_file(&xpdev->pdev->dev, &dev_attr_xdma_dev_instance);
    if (ret)
        goto fail;
    return 0;

fail:
    xpdev_destroy_interfaces(xpdev);
}

/* 定义回调函数 */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 2, 00))
static char *xdma_devnode(const struct device *dev, umode_t *mode)
#else
static char *xdma_devnode(struct device *dev, umode_t *mode)
#endif
{
    if (mode)
        *mode = 0666;           //设置权限为666
    return NULL;
}

/* 字符设备子系统初始化，创建sysfs设备类xdma_class*/
int xdma_cdev_init(void)
{
    xdma_class = drv_class_create(THIS_MODULE, XDMA_DEV_NODE_NAME);
    if (IS_ERR(xdma_class)) {
        xdma_class = NULL;
        return -EINVAL;
    }

    xdma_class->devnode = xdma_devnode;

    return 0;
}

void xdma_cdev_cleanup(void)
{
    if (xdma_class) {
        class_destroy(xdma_class);
        xdma_class = NULL;
    }
}