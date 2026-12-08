/*
* vcard_def.h
*  video card definition
*
*  (C) 2026.12.07 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#ifndef __VCARD_DEF_H
#define __VCARD_DEF_H

#include <linux/types.h>
#include <linux/ioctl.h>

#define VCARD_DEFAULT_VENDOR_ID             0x0326
#define VCARD_DEFAULT_DEVICE_ID             0x1424
#define VCARD_X1_DEVICE_ID                  0x1217

#define VCARD_DRV_MODULE_NAME               "vcard"     // 内核模块名
#define VCARD_DEV_NODE_NAME                 "vcard"     // 设备节点名前缀

#ifndef XDMA_CHANNEL_NUM_MAX
#define XDMA_CHANNEL_NUM_MAX                (4)
#endif

#define XDMA_IOC_MAGIC                      'X'         // 用于XDMA控制命令
#define DMA_IOC_MAGIC                       'D'         // 用于DMA控制命令

/* 字符设备类型枚举: 对应不同的设备节点与file_operations */
enum cdev_type {
    CHAR_USER = 0,              // 用户BAR映射节点(/dev/vcardN_user)
    CHAR_CTRL,                  // 控制节点(/dev/vcardN_control),处理IOCTL
    CHAR_EVENTS,                // 事件通知节点(/dev/vcardN_events_*)
    CHAR_XDMA_H2C,              // H2C SG-DMA写节点(/dev/vcardN_h2c_*)
    CHAR_XDMA_C2H,              // C2H SG-DMA写节点(/dev/vcardN_c2h_*)
};

/* 设备节点名称格式表 */
static const char *const DEVNODE_NAMES[] = {
    VCARD_DEV_NODE_NAME "%d_user",
    VCARD_DEV_NODE_NAME "%d_control",
    VCARD_DEV_NODE_NAME "%d_xvc",
    VCARD_DEV_NODE_NAME "%d_events_%d",
    VCARD_DEV_NODE_NAME "%d_h2c_%d",
    VCARD_DEV_NODE_NAME "%d_c2h_%d",
};

/* 设备节点完整路径格式表(带/dev/前缀，供用户空间拼接) */
static const char *const DEVNODE_PATH_FMT[] = {
    "/dev/" VCARD_DEV_NODE_NAME "%d_user",
    "/dev/" VCARD_DEV_NODE_NAME "%d_control",
    "/dev/" VCARD_DEV_NODE_NAME "%d_xvc",
    "/dev/" VCARD_DEV_NODE_NAME "%d_events_%d",
    "/dev/" VCARD_DEV_NODE_NAME "%d_h2c_%d",
    "/dev/" VCARD_DEV_NODE_NAME "%d_c2h_%d",
};

/* ioctl基础结构 */
struct xdma_ioc_base {
    unsigned int magic;
    unsigned int command;
};

/* xdma_iocinfo命令返回信息结构 */
struct xdma_ioc_info {
    struct xdma_ioc_base base;          // magic + command
    unsigned short vendor;              // 厂商ID
    unsigned short device;              // 设备ID
    unsigned short sub_vendor;          // 子系统厂商ID
    unsigned short sub_device;          // 子系统设备ID
    unsigned int dma_engine_version;    // DMA引擎硬件版本
    unsigned int driver_version;        // 驱动版本号
    unsigned long long feature_id;      // 特性标识
    unsigned short domain;              // PCI域号
    unsigned char bus;                  // PCI总线号
    unsigned char dev;                  // PCI设备号
    unsigned char func;                 // PCI功能号
};

/* IOCTL_VCARD_BARINFO 命令参数结构 */
struct vcard_barinfo {
    int map_len;                        // BAR映射长度
    unsigned long long phys;            // BAR物理地址
};

/* IOCTL_VCARD_SETREG/GETREG 命令参数结构 */
struct vcard_reg_data {
    unsigned int offset;                // 寄存器偏移(相对于BAR基地址)
    unsigned int value;                 // 32位寄存器值(写入或者读出)
}

/* IOCTL_VCARD_CLEARSET_REG 命令参数结构 */
struct vcard_clearset_reg {
    unsigned int offset;                // 寄存器偏移
    unsigned int clear_mask;            // 清除掩码: reg = (reg & ~clear_mask) | set_value
    unsigned int set_value;             // 置位值
};

struct channel_notify {
    unsigned int ch_idx;                // 通道索引
    int event_notify;                   // eventfd文件描述符
};


/* --- IOCTL命令 ---
 * IOCTL命令编码规则 由_IOWR/W/R 宏生成 */

 /* 查询设备和驱动信息 */
 #define XDMA_IOCINFO               _IOWR(XDMA_IO_MAGIC, 1, struct xdma_ioc_info)
 /* 查询指定BAR的物理地址和大小 */
 #define XDMA_VCARD_BARINFO         _IOR(XDMA_IO_MAGIC, 4, struct vcard_barinfo)
 /* 写32bit寄存器 */
 #define XDMA_VCARD_SETREG          _IOW(XDMA_IO_MAGIC, 5, struct vcard_reg_data)
 /* 读32bit寄存器 */
 #define XDMA_VCARD_GETREG          _IOR(XDMA_IO_MAGIC, 6, struct vcard_reg_data)
 /* 原子读-修改-写寄存器 */
 #define XDMA_VCARD_CLEARSET_REG    _IOWR(XDMA_IO_MAGIC, 7, struct vcard_clearset_reg)
 /* 注册视频信号变化事件 */
 #define XDMA_INPUT_SIGNAL_CHANGE   _IOW(XDMA_IO_MAGIC, 10, struct channel_notify)
 /* 注册视频输入中断 */
 #define XDMA_VIDEOIN_INTERRUPT     _IOW(XDMA_IO_MAGIC, 11, struct channel_notify)
 /* 注册音频数据输入中断 */
 #define XDMA_AUDIOIN_INTERRUPT     _IOW(XDMA_IO_MAGIC, 12, struct channel_notify)
 /* 注册音频采样频率变化事件 */
 #define XDMA_AUDIOIN_FREQ_CHANGE   _IOW(XDMA_IO_MAGIC, 13, struct channel_notify)

 /* --- DMA ioctl --- */

 struct dma_data_notify {
    int event_notify;           // eventfd文件描述符(数据到达时通知用户空间)
 };

struct dma_ring_get_info {
    unsigned int block_count;           // 环形缓冲块数量
    unsigned int block_alloc_bytes;     // 每块分配字节数
    int writting_pos;                   // FPGA当前写入位置

    int read_pos;                       // 读取位置(-1表示无操作者)
    int result_bytes;                   // 结果字节数(<0表示DMA未工作)
    uint64_t block_timestamp;           // 块完成时间戳
};

/* 注册流模式DMA数据通知 */
#define IOCTL_STDMA_DATA_NOTIFY     _IOW(DMA_MAGIC, 2, struct dma_data_notify)
/* 查询环形缓冲状态信息 */
#define IOCTL_STDMA_RING_GET_INFO   _IOWR(DMA_MAGIC, 3, struct dma_ring_get_info)

#endif

