/*
* xdma_def.h
*   dma relation definition
*
*  (C) 2026.12.07 <hkdywg@163.com>
*
*  This program is free software; you can redistribute it and/r modify
*  it under the terms of the GNU General Public License version 2 as
*  published by the Free Software Foundation.
*/
#ifndef _VCARD_DEF_H_
#define _VCARD_DEF_H_

#include <linux/types.h>

/* ============================================================================
 * 预处理宏 / 常量定义
 * ==========================================================================*/

 #define VCARD_BAR_NUM                  (6)             // BAR数量上限(PCI标准最多6个BAR)
 #define VCARD_BAR_SIZE                 (0x8000UL)      // 单个BAR映射寄存器空间的最大值(32K)
 #define VCARD_POLLS_PER_SCHED          (100)           // 两次schedule()之间轮询的次数
 #define VCARD_CHANNEL_NUM_MAX          (4)             // 最大通道数(H2C/C2H各最多4个引擎)
 #define VCARD_ENG_IRQ_NUM              (1)             // 每个引擎的中断数

 #define VCARD_MAX_ADJ_BLOCK_SIZE       (0x40)          // 描述符预取大小(32字节描述符，一个4k页可放0x40个)
 #define VCARD_PAGE_SIZE                (0x1000)
 #define RX_STATUS_EOP                  (1)

 // 单个DMA传输描述符的最大长度: 28bit, 即 (1<<28)-1 = 256Mib -1
 #define VCARD_DESC_BLEN_BITS           (28)
 #define VCARD_DESC_BLEN_MAX            ((1 << (VCARD_DESC_BLEN_BITS)) - 1)

 /* --- SG DMA 控制寄存器的位定义
  * bit0: RUN-STOP: 启动/停止引擎
  * bit1~4: 各类中断使能: 描述符停止/完成、对齐不匹配/magic 停止
  * bit9~13: 读错误中断使能
  * bit19~23: 描述符错误中断使能
  * bit25: 非递增地址模式
  * bit26: 轮询模式写回
  * bit27: ST模式写回
  */
 #define VCARD_CTRL_RUN_STOP                (1UL << 0)
 #define VCARD_CTRL_IE_DESC_STOPPED         (1UL << 1)
 #define VCARD_CTRL_IE_DESC_COMPLETED       (1UL << 2)
 #define VCARD_CTRL_IE_DESC_ALIGN_MISMATCH  (1UL << 3)
 #define VCARD_CTRL_IE_DESC_MAGIC_STOPPED   (1UL << 4)
 #define VCARD_CTRL_IE_READ_ERROR           (0x1FUL << 9)
 #define VCARD_CTRL_IE_DESC_ERROR           (0x1FUL << 19)
 #define VCARD_CTRL_NON_INCR_ADDR           (1UL << 25)
 #define VCARD_CTRL_POLL_MODE_WB            (1UL << 26)
 #define VCARD_CTRL_STM_MODE_WB             (1UL << 27)

/* --- SG DMA 状态寄存器的位定义 ---
 * bit0: BUSY (引擎忙)
 * bit1: 描述符停止
 * bit2: 描述符完成
 * bit3: 对齐不匹配
 * bit4: magic停止
 * bit5: 非法长度
 * bit6: 空闲停止
*/
#define VCARD_STAT_BUSY                     (1UL << 0)
#define VCARD_STAT_DESC_STOPPED             (1UL << 1)
#define VCARD_STAT_DESC_COMPLETED           (1UL << 2)
#define VCARD_STAT_DESC_ALIGN_MISMATCH      (1UL << 3)
#define VCARD_STAT_DESC_MAGIC_STOPPED       (1UL << 4)
#define VCARD_STAT_INVALID_LENGTH           (1UL << 5)
#define VCARD_STAT_IDLE_STOPPED             (1UL << 6)

/* 通用掩码错误 (H2C/C2H 共有): 对齐不匹配 + magic 停止 + 非法长度 */
#define VCARD_STAT_COMMON_ERR_MASK          (VCARD_STAT_DESC_ALIGN_MISMATCH | \
                                             VCARD_STAT_DESC_MAGIC_STOPPED | \
                                             VCARD_STAT_INVALID_LENGTH)

/* 描述符错误位 （H2C/C2H共有): bit19~23 */
#define VCARD_STAT_DESC_UNSUPP_REQ          (1UL << 19)
#define VCARD_STAT_DESC_COMPL_ABORT         (1UL << 20)
#define VCARD_STAT_DESC_PARITY_ERR          (1UL << 21)
#define VCARD_STAT_DESC_HEADER_EP           (1UL << 22)
#define VCARD_STAT_DESC_UNEXP_COMPL         (1UL << 23)

#define VCARD_STAT_DESC_ERR_MASK            (VCARD_STAT_DESC_UNSUPP_REQ | \
                                             VCARD_STAT_DESC_COMPL_ABORT | \
                                             VCARD_STAT_DESC_PARITY_ERR | \
                                             VCARD_STAT_DESC_HEADER_EP | \
                                             VCARD_STAT_DESC_UNEXP_COMPL)

/* H2C 读错误位 (bit9~13): 不支持请求/完成中止/奇偶校验/头部毒包/意外完成 */
#define VCARD_STAT_H2C_R_UNSUPP_REQ         (1UL << 9)
#define VCARD_STAT_H2C_R_COMPL_ABORT        (1UL << 10)
#define VCARD_STAT_H2C_R_PARITY_ERR         (1UL << 11)
#define VCARD_STAT_H2C_R_HEADER_EP          (1UL << 12)
#define VCARD_STAT_H2C_R_UNEXP_COMPL        (1UL << 13)

#define VCARD_STAT_H2C_R_ERR_MASK           (VCARD_STAT_H2C_R_UNSUPP_REQ | \
                                             VCARD_STAT_H2C_R_COMPL_ABORT | \
                                             VCARD_STAT_H2C_R_PARITY_ERR | \
                                             VCARD_STAT_H2C_R_HEADER_EP | \
                                             VCARD_STAT_H2C_R_UNEXP_COMPL)

/* H2C 写错误位 (H2C独有，bit14~15) 解码错误/从端错误 */
#define VCARD_STAT_H2C_W_DECODE_ERR         (1UL << 14)
#define VCARD_STAT_H2C_W_SLAVE_ERR          (1UL << 15)

#define VCARD_STAT_H2C_W_ERR_MASK           (VCARD_STAT_H2C_W_DECODE_ERR | \
                                             VCARD_STAT_H2C_W_SLAVE_ERR)

/* C2H 读错误位 (bit9~10) 解码错误/从端错误 */
#define VCARD_STAT_C2H_R_DECODE_ERR         (1UL << 9)
#define VCARD_STAT_C2H_R_SLAVE_ERR          (1UL << 10)

#define VCARD_STAT_C2H_R_ERR_MASK           (VCARD_BAR_NUM_C2H_R_DECODE_ERR | \
                                             VCARD_STAT_C2H_R_SLAVE_ERR)

/* 各方向组合错误掩码 (用于传输完成时一次性检测所有错误类型) */
#define VCARD_STAT_H2C_ERR_MASK             (VCARD_STAT_COMMON_ERR_MASK | \
                                             VCARD_STAT_DESC_ERR_MASK | \
                                             VCARD_STAT_H2C_R_ERR_MASK | \
                                             VCARD_STAT_H2C_W_ERR_MASK)

#define VCARD_STAT_C2H_ERR_MASK             (VCARD_STAT_COMMON_ERR_MASK | \
                                             VCARD_STAT_DESC_ERR_MASK | \
                                             VCARD_STAT_C2H_R_ERR_MASK)


/* --- SGDMA描述符控制字段位定义
 * bit0: STOPPED
 * bit1: COMPLETED
 * bit2: EOP (End-of-Packet, 流模式包结束标志)
*/
#define VCARD_DESC_STOPPED                  (1UL << 0)
#define VCARD_DESC_COMPLETED                (1UL << 1)
#define VCARD_DESC_EOP                      (1UL << 2)

/* 性能计数器控制位 */
#define VCARD_PERF_RUN                      (1UL << 0)
#define VCARD_PERF_CLEAR                    (1UL << 1)
#define VCARD_PERF_AUTO                     (1UL << 2)

/* 引擎和设备魔数 (用于数据结构校验，防止野指针/已释放内存重用) */
#define MAGIC_ENGINE                        (0xEEEEEEEEUL)
#define MAGIC_DEVICE                        (0xDDDDDDDDUL)

/* 引擎寄存器高16bit: H2C = 0X1Fc0, C2H = 0x1FC1 */
#define VCARD_ID_H2C                        (0x1FC0U)
#define VCARD_ID_C2H                        (0x1FC1U)

/* C2H AXI-ST 模式环形缓冲区最大页数 */
#define CYCLE_RX_PAGES_MAX                  (256)

#define LS_BYTE_MASK                        (0x000000FFUL)

/* 块识别位掩码: ID寄存器高12位标识块类型 */
#define BLOCK_ID_MASK                       (0xFFF00000UL)
#define BLOCK_ID_HEAD                       (0x1FC00000UL)
#define IRQ_BLOCK_ID                        (0x1FC20000UL)
#define CONFIG_BLOCK_ID                     (0x1FC30000UL)

/* bit15区分流模式(ST)还是内存映射模式 */
#define VCARD_ID_ST_BIT                     (0x8000U)

#define WB_COUNT_MASK                       (0x00FFFFFFUL)
#define WB_ERR_MASK                         (1UL << 31)
#define POLL_TIMEOUT_SECONDS                (10)

#define MAX_USER_IRQ                        (16)

#define MAX_DESC_BUS_ADDR                   (0xFFFFFFFFULL)

/* 描述符控制字段魔数(高16位), 用于硬件校验描述符有效性 */
#define DESC_MAGIC                          (0xAD4B0000UL)

#define C2H_WB                              (0x52B4UL)

/* 最大引擎数量: H2C + C2H */
#define MAX_NUM_ENGINES                     (VCARD_CHANNEL_NUM_MAX * 2)

/* --- VCARD配置BAR内部组件偏移 ---
 * 读通道(H2C)起始地址0x0000, 写通道(C2H) 起始地址0x1000, 通道间隔0x100 */
#define BLOCK_SPACING                       (0x1000UL)
#define CHANNEL_SPACING                     (0x100)
#define H2C_CHANNEL_OFFSET                  (0x1000UL)

/* 各功能块的BAR内偏移 */
#define IRQ_BLOCK_OFFSET                    (0x2000UL)
#define CONFIG_BLOCK_OFFSET                 (0x3000UL)
#define SGDMA_BLOCK_OFFSET                  (0x4000UL)
#define SGDMA_COMMON_BLOCK_OFFSET           (0x6000UL)

/* 从64位地址提取高/低32bit */
#define PCI_DMA_H(addr)                     ((addr >> 16) >> 16)
#define PCI_DMA_L(addr)                     (addr & 0xFFFFFFFFUL)

/* 配置块寄存器: ID + MSI使能位 */
struct config_regs {
    u32 identifier;
    u32 reserved[4];
    u32 msi_enable;
};

/* --- SG DMA控制器状态和控制寄存器 ---
 * 这些寄存器构成DMA传输的控制接口
*/
struct engine_regs {
    u32 identifier;
    u32 control;
    u32 control_w1s;
    u32 control_w1c;
    u32 reserved_1[12];   // padding

    u32 status;
    u32 status_rc;
    u32 completed_desc_count;
    u32 alignments;
    u32 reserved_2[14];     // padding

    u32 poll_mode_wb_lo;
    u32 poll_mode_wb_hi;
    u32 interrput_enable_mask;
    u32 interrupt_enable_mask_w1s;
    u32 interrupt_enable_mask_w1c;
    u32 reserved_3[9];

    u32 perf_ctrl;
    u32 perf_cyc_lo;
    u32 perf_cyc_hi;
    u32 perf_dat_lo;
    u32 perf_dat_hi;
    u32 perf_pnd_lo;
    u32 perf_pnd_hi;
} __packed;

/* SGDMA 引擎专用寄存器: 首个描述符总线地址 + 相邻描述符数 + credit */
struct engine_sgdma_regs {
    u32 identifier;
    u32 reserved[31];

    /* 根复合体内存中首个描述符的总线地址 (低/高 32位) */
    u32 first_desc_lo;
    u32 first_desc_hi;
    /* 首描述符处相邻描述符的数量 */
    u32 first_desc_adjacent;
    u32 credits;
};

/* MSI-X向量表项: 消息地址 + 消息数据 */
struct msix_vec_table_entry {
    u32 msi_vec_addr_lo;
    u32 msi_vec_addr_hi;
    u32 msi_vec_data_lo;
    u32 msi_vec_data_hi;
};

/* MSI-X 向量表 */
struct msi_vec_table {
    struct msix_vec_table_entry entry_list[32];
} __packed;

/* 中断块寄存器: 用户/通道中断的使能、请求、挂起状态及MSI向量 */
struct interrupt_regs {
    u32 identifier;
    u32 user_int_enable;
    u32 user_int_enable_w1s;
    u32 user_int_enable_w1c;
    u32 channel_int_enable;
    u32 channel_int_enable_w1s;
    u32 channel_int_enable_w1c;
    u32 reserved_1[9];

    u32 user_int_request;
    u32 channel_int_request;
    u32 user_int_pending;
    u32 channel_int_pending;
    u32 rserved_2[12];

    u32 user_msi_vector[8];
    u32 channel_msi_vector[8];
} __packed;

/* SGDMA 公共寄存器: credit 模式使能 */
struct sgdma_common_regs {
    u32 padding[8];
    u32 credit_mode_enable;
    u32 credit_mode_enable_w1s;
    u32 credit_mode_enable_w1c;
} __packed;

/* 轮询模式描述符写回结构 */
struct xdma_poll_wb {
    u32 completed_desc_count;
    u32 reserved[7];
} __packed;

/* 单个连续内存块传输的描述符(32字节) */
struct xdma_desc {
    u32 control;
    /* 传输长度，源地址，目的地址 */
    u32 bytes;
    u32 src_addr_lo;
    u32 src_addr_hi;
    u32 dst_addr_lo;
    u32 dst_addr_hi;
    /* 描述符单链表中指向下一个描述符的指针 */
    u32 next_lo;
    u32 next_hi;
} __packed;

/* 传输结果(32字节): status状态字 + length传输长度 */
struct xdma_result {
    u32 status;
    u32 length;
    u32 reserved[6];
} __packed;

/* 软件描述符: DMA总线地址 + 长度 */
struct sw_desc {
    dma_addr_t addr;
    unsigned int len;
};

#endif
