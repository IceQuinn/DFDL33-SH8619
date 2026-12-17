/*
 * Copyright (c) 2006-2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2026-12-01     mutou        蓝牙监听功能第一版
 * 2026-12-02     mutou        改为收发文直接调用蓝牙发送接口，去掉缓冲队列
 */
#ifndef APPLICATIONS_BLE_LINK_BLE_LINK_H_
#define APPLICATIONS_BLE_LINK_BLE_LINK_H_

#include <rtthread.h>
#include <stdint.h>

/* 蓝牙监听功能的运行态开关，通过645数据标识04000E00读写，掉电不保存，重新上电后默认关闭。 */
typedef enum Ble_Monitor_State
{
    BLE_MONITOR_OFF = 0,        /* 未开启监听，串口收发一律不转发给蓝牙。 */
    BLE_MONITOR_ON  = 1,        /* 监听中，7个串口收发的报文都转发给蓝牙。 */
} Ble_Monitor_State_t;

/* 开启监听后在没有停止命令的情况下自动关闭的时长，单位毫秒。 */
#define BLE_MONITOR_TIMEOUT_MS          (60U * 1000U)

/* 监听计时线程参数：优先级25，与LED线程同级，低于全部通信线程，只在监听中进行秒级推进。 */
#define BLE_LINK_THREAD_STACK           512U
#define BLE_LINK_THREAD_PRIORITY        25U
#define BLE_LINK_THREAD_TICK            10U

/* 转发帧尾部附加的信息长度：1字节收发方向加1字节串口号。 */
#define BLE_LINK_HDR_LEN                2U

/* 尾部方向的取值：01表示装置从串口收到的报文，02表示装置从串口发出的报文。 */
#define BLE_LINK_DIR_RX                 0x01U
#define BLE_LINK_DIR_TX                 0x02U

/* 转发帧整帧上限：串口缓冲512字节加尾部2字节，超出部分不转发。 */
#define BLE_LINK_FRAME_MAX              (512U + BLE_LINK_HDR_LEN)


/* 模块初始化：装载监听状态、停止计时并创建计时线程。 */
void ble_link_init(void);

/* 读取当前是否处于监听状态，供645数据标识04000E00的读命令和转发判据使用。 */
Ble_Monitor_State_t ble_link_monitor_get(void);

/* 开启或关闭监听；开启时重置自动关闭计时，关闭时停止计时。 */
void ble_link_monitor_set(Ble_Monitor_State_t state);

/* 剩余自动关闭时间，单位秒（向上取整）；未监听时返回0。 */
uint16_t ble_link_monitor_remain_seconds(void);

/* 周期调用的计时推进函数，超时后将监听状态自动置为关闭并返回本次是否发生了超时关闭。 */
rt_bool_t ble_link_monitor_tick(void);

/* 串口收帧钩子：由串口管理线程在业务分发之前调用，监听中把原始报文追加方向01和串口号后发给蓝牙。 */
void ble_link_capture_rx(uint16_t uart_no, const uint8_t *frame, uint16_t frame_len);

/* 串口发包钩子：由串口管理线程在写入设备成功后调用，监听中把原始报文追加方向02和串口号后发给蓝牙。 */
void ble_link_capture_tx(uint16_t uart_no, const uint8_t *frame, uint16_t frame_len);

#endif /* APPLICATIONS_BLE_LINK_BLE_LINK_H_ */
