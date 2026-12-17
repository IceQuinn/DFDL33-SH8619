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
#include "ble_link.h"

#include <rtthread.h>
#include <stdlib.h>
#include "HJ02C.h"
#include "uart_def.h"

/* 监听状态：只在主工程蓝牙链路模块里保存，不进入ctu_cfg，不写外置Flash。
 * 645写命令在645_sl线程里置位/清位，转发判据由串口管理线程直接读取。 */
static volatile Ble_Monitor_State_t g_ble_monitor_state = BLE_MONITOR_OFF;

/* 自动关闭计时起点：只在监听状态下有意义，非监听状态下不使用。 */
static volatile rt_tick_t g_ble_monitor_start_tick = 0U;

/* 监听计时线程控制块：只在监听中做秒级推进，创建失败时监听不会自动关闭。 */
static rt_thread_t g_ble_link_thread = RT_NULL;

/* 转发帧暂存区：原始报文加尾部方向与串口号，只有一份静态缓冲，不占用线程栈。
 * 写入后立即交给hj02c_send，串口收发钩子都在串口管理线程里串行执行，因此不需要额外互斥。 */
static uint8_t g_ble_frame_buf[BLE_LINK_FRAME_MAX];

/* 监听计时线程入口，前向声明供ble_link_init创建线程时引用。 */
static void ble_link_thread_entry(void *parameter);

/* 模块初始化：默认关闭监听、清零计时，并创建监听计时线程。 */
void ble_link_init(void)
{
    g_ble_monitor_state = BLE_MONITOR_OFF;
    g_ble_monitor_start_tick = 0U;

    if(g_ble_link_thread == RT_NULL)
    {
        g_ble_link_thread = rt_thread_create("ble_link", ble_link_thread_entry, RT_NULL,
                                             BLE_LINK_THREAD_STACK, BLE_LINK_THREAD_PRIORITY, BLE_LINK_THREAD_TICK);
        if(g_ble_link_thread != RT_NULL)
        {
            rt_thread_startup(g_ble_link_thread);
        }
        else
        {
            rt_kprintf("ble_link thread create failed\n");
        }
    }
}

/* 读取当前监听状态。 */
Ble_Monitor_State_t ble_link_monitor_get(void)
{
    return g_ble_monitor_state;
}

/* 开启或关闭监听：开启时重置计时起点，关闭时停止计时。 */
void ble_link_monitor_set(Ble_Monitor_State_t state)
{
    if(state == BLE_MONITOR_ON)
    {
        g_ble_monitor_start_tick = rt_tick_get(); /* 重复开启等于续期，从当前时刻重新计满。 */
        g_ble_monitor_state = BLE_MONITOR_ON;
    }
    else
    {
        g_ble_monitor_state = BLE_MONITOR_OFF;
    }
}

void cmd_ble_link_monitor_set(int argc, char **argv)
{
    if(argc != 2)
    {
        rt_kprintf("Usage: ble_link_monitor_set <0|1>\n");
        return;
    }

    int state = atoi(argv[1]);
    if(state == 0)
    {
        ble_link_monitor_set(BLE_MONITOR_OFF);
        rt_kprintf("ble monitor closed\n");
    }
    else if(state == 1)
    {
        ble_link_monitor_set(BLE_MONITOR_ON);
        rt_kprintf("ble monitor opened\n");
    }
    else
    {
        rt_kprintf("Invalid argument: %s\n", argv[1]);
    }
}
MSH_CMD_EXPORT(cmd_ble_link_monitor_set, set ble link monitor state);

/* 剩余自动关闭时间，单位秒，向上取整；未监听时返回0。 */
uint16_t ble_link_monitor_remain_seconds(void)
{
    rt_tick_t elapsed;
    rt_tick_t timeout_ticks;
    rt_tick_t remain;

    if(g_ble_monitor_state != BLE_MONITOR_ON)
    {
        return 0U;
    }

    elapsed = rt_tick_get() - g_ble_monitor_start_tick; /* tick差值可自然跨越回绕。 */
    timeout_ticks = rt_tick_from_millisecond(BLE_MONITOR_TIMEOUT_MS);
    if(elapsed >= timeout_ticks)
    {
        return 0U;
    }

    /* rt_tick在本工程为毫秒刻度，先按毫秒向上取整再折算成秒。 */
    remain = timeout_ticks - elapsed;
    return (uint16_t)((remain + (RT_TICK_PER_SECOND - 1U)) / RT_TICK_PER_SECOND);
}

/* 计时推进：由监听计时线程周期调用。到点时置为关闭，之后不再向蓝牙外发。 */
rt_bool_t ble_link_monitor_tick(void)
{
    if(g_ble_monitor_state != BLE_MONITOR_ON)
    {
        return RT_FALSE;
    }

    /* 用tick差值与超时长度比较，可以自然跨越tick回绕。 */
    if((rt_tick_get() - g_ble_monitor_start_tick) < rt_tick_from_millisecond(BLE_MONITOR_TIMEOUT_MS))
    {
        return RT_FALSE;
    }

    g_ble_monitor_state = BLE_MONITOR_OFF;
    rt_kprintf("[%08d] ble monitor timeout, closed\n", rt_tick_get());
    return RT_TRUE;
}

/* 转发入口：把原始报文复制到静态暂存区，尾部追加1字节方向和1字节串口号，再整帧交给蓝牙发送。
 * 发送成败只影响本次转发，不返回给调用者，串口原有业务流程不受影响。 */
static void ble_link_forward(uint16_t uart_no, uint8_t direction, const uint8_t *frame, uint16_t frame_len)
{
    if((g_ble_monitor_state != BLE_MONITOR_ON) || (frame == RT_NULL) || (frame_len == 0U))
    {
        return;
    }

    /* 串口号超出启用范围或整帧超出暂存区容量时不转发，避免越界写静态缓冲。 */
    if((uart_no >= UART_NO_MAXS) || ((frame_len + BLE_LINK_HDR_LEN) > BLE_LINK_FRAME_MAX))
    {
        rt_kprintf("ble forward dropped, uart=%d len=%d\n", uart_no, frame_len);
        return;
    }

    rt_memcpy(g_ble_frame_buf, frame, frame_len);
    g_ble_frame_buf[frame_len] = direction;              /* 尾部第1字节：01接收，02发送。 */
    g_ble_frame_buf[frame_len + 1U] = (uint8_t)uart_no;  /* 尾部第2字节：串口数组下标，0～6。 */

    (void)hj02c_send(g_ble_frame_buf, (rt_size_t)(frame_len + BLE_LINK_HDR_LEN));
}

/* 串口收帧钩子：监听中把原始报文追加方向01和串口号后发给蓝牙。 */
void ble_link_capture_rx(uint16_t uart_no, const uint8_t *frame, uint16_t frame_len)
{
    ble_link_forward(uart_no, BLE_LINK_DIR_RX, frame, frame_len);
}

/* 串口发包钩子：监听中把原始报文追加方向02和串口号后发给蓝牙。 */
void ble_link_capture_tx(uint16_t uart_no, const uint8_t *frame, uint16_t frame_len)
{
    ble_link_forward(uart_no, BLE_LINK_DIR_TX, frame, frame_len);
}

/* 监听计时线程：只在监听中进行秒级推进，不参与任何报文收发。 */
static void ble_link_thread_entry(void *parameter)
{
    RT_UNUSED(parameter);

    while(1)
    {
        ble_link_monitor_tick();
        rt_thread_mdelay(1000U);
    }
}
