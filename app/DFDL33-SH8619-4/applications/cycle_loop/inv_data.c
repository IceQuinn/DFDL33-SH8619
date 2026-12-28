/*
 * Copyright (c) 2006-2021, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2026-08-16     mutou       the first version
 */
#include "inv_data.h"

#include <limits.h>
#include <rthw.h>

#include "ctu_cfg.h"
#include "inverter_protocol_library.h"
#include "main_uart.h"
#include "modbus_master.h"
#include "sys.h"
#include "uart_def.h"
#include "user_rtc.h"
#include "event_data_deal.h"
#include <string.h>

#define INV_DATA_PORT_COUNT                3U
#define INV_DATA_PERIODIC_POINT_COUNT     18U
#define INV_DATA_POINT_COUNT              29U
#define INV_DATA_RESPONSE_TIMEOUT_TICKS  1000U
#define INV_BLE_QUEUE_TICKS (2U * RT_TICK_PER_SECOND) /* 识别间隙与空闲期都可插入透传，排队窗口放宽到2秒。 */
#define INV_BLE_REPLY_TICKS (RT_TICK_PER_SECOND)
#define INV_DATA_POLL_TICKS               10U
#define INV_DATA_TIME_CHECK_TICKS        1000U
#define INV_RUN_POWER_MAX_AGE_TICKS      120000U
#define INV_RUN_POWER_THRESHOLD_W             5
#define INV_DATA_RX_FRAME_SIZE            MODBUS_RTU_ADU_MAX
#define INV_DATA_NUMERIC_BYTE_MAX          8U
#define INV_DATA_PHASE_COMBINE_MAX         3U
#define INV_CONTROL_QUEUE_SIZE             4U
#define INV_CONTROL_RESULT_QUEUE_SIZE     16U
#define INV_CONTROL_REGISTER_MAX          (INV_DATA_NUMERIC_BYTE_MAX / 2U)
#define INV_CONTROL_PREREG_GAP_TICKS       50U   /* 同一控制点多条前置使能之间等待50ms。 */
#define INV_CONTROL_PREREG_DELAY_TICKS    100U   /* 最后一条前置使能写成功后等待100ms再下发实际控制写。 */

/* 每个端口的抄读状态独立变化，等待某一路响应时其他端口仍可继续发送或解析。 */
typedef enum Inv_Data_Port_State {
    INV_DATA_PORT_READY = 0,              /* 当前端口可以查找并发送下一项寄存器请求。 */
    INV_DATA_PORT_DEVICE_IDLE,            /* 本端口没有到期档案，等待任一档案独立周期到期。 */
    INV_DATA_PORT_WAIT_PERIODIC_READ,     /* 当前端口正在等待周期抄读响应。 */
    INV_DATA_PORT_WAIT_ON_DEMAND_READ,    /* 当前端口正在等待645触发的实时读取响应。 */
    INV_DATA_PORT_WAIT_CONTROL_PREREG,    /* 当前端口正在等待控制前置使能写响应。 */
    INV_DATA_PORT_WAIT_CONTROL_DELAY,     /* 前置写成功后等待固定延时，再下发实际控制写。 */
    INV_DATA_PORT_WAIT_CONTROL_WRITE,     /* 当前端口正在等待实时控制写响应。 */
    INV_DATA_PORT_WAIT_FORWARD_RESPONSE,  /* 第一路已发送第二路报文，正在等待逆变器原始回复。 */
    INV_DATA_PORT_WAIT_BLE_RESPONSE       /* 已通过第一路发出蓝牙透传报文，正在等待其Modbus回复。 */
} Inv_Data_Port_State_t;

/* 第二路接收到的一帧原始报文，入队时复制内容，不能引用串口接收复用缓冲区。 */
typedef struct Inv_Forward_Frame {
    uint16_t frame_len;                    /* 当前报文的实际字节数。 */
    uint8_t frame[INV_DATA_RX_FRAME_SIZE]; /* 当前待转发的完整原始报文。 */
} Inv_Forward_Frame_t;

/* 每个RJ45只缓存最新待发送帧，在途帧另存，不能被新请求覆盖。 */
typedef struct Inv_Forward_Queue {
    Inv_Forward_Frame_t pending; /* 最新的一帧待发送请求。 */
    rt_bool_t valid;             /* RT_TRUE表示pending中有待发送请求。 */
} Inv_Forward_Queue_t;

/* 当前待抄读点的统一描述，数据类、参数类和控制类最终都转换为该格式。 */
typedef struct Inv_Data_Point_Config {
    uint16_t reg_addr;                       /* Modbus请求中直接使用的寄存器起始地址。 */
    uint16_t reg_count;                      /* 本次请求连续读取的16位寄存器数量。 */
    uint8_t function_code;                   /* 读取寄存器使用的Modbus功能码0x03或0x04。 */
    uint8_t data_type;                       /* 寄存器数据解析类型，使用TYPE_*定义。 */
    uint8_t byte_order;                      /* 多字节数据排列方式，使用Type_Byte_t定义。 */
    uint8_t decimal_places;                  /* 实时值采用定点整数保存时保留的小数位数。 */
    Inv_RealtimeValue_t *number_target;      /* 数值型数据解析成功后的实时数据存储地址。 */
    Inv_RealtimeString_t *string_target;     /* 设备编号等字符串数据解析成功后的存储地址。 */
    const char *name;                        /* 当前数据点用于日志打印的可读名称。 */
    uint8_t point_index;                     /* 该点在29个统一数据点中的下标。 */
} Inv_Data_Point_Config_t;

/* 当前控制命令转换后的寄存器配置和写入数据全部保存在端口上下文中。 */
typedef struct Inv_Control_Active {
    Inv_Control_Request_t request;                  /* 当前正在执行的控制请求。 */
    uint16_t reg_addr;                              /* 控制寄存器起始地址。 */
    uint16_t reg_count;                             /* 本次控制连续写入的寄存器数量。 */
    uint16_t registers[INV_CONTROL_REGISTER_MAX];  /* 已按协议字节序转换的Modbus寄存器数据。 */
    uint8_t function_code;                          /* 控制寄存器使用的06或10功能码。 */
    uint8_t data_type;                              /* 控制值的数据类型，使用TYPE_*定义。 */
    uint8_t byte_order;                             /* 控制值多字节排列方式。 */
    uint8_t decimal_places;                         /* 浮点控制值转换时使用的小数位数。 */
    Inv_RealtimeValue_t *target;                    /* 控制后需要置为无效的旧实时控制数据。 */
    const char *name;                               /* 当前控制项用于日志打印的名称。 */

    const Inv_CtrlDefaultRegBlk_t *prereg;          /* 前置使能寄存器首条配置，为空表示无前置。 */
    uint16_t prereg_stride;                         /* 前置数据表中相邻两条同名成员的字节间隔。 */
    uint8_t prereg_count;                           /* 本次控制需要依次下发的前置使能条数。 */
    uint8_t prereg_index;                           /* 下一条待下发的前置使能在列表中的下标。 */
    uint16_t prereg_registers[INV_CONTROL_REGISTER_MAX]; /* 已按协议格式转换的前置写数据。 */
    rt_bool_t prereg_valid;                         /* RT_TRUE表示本次控制需要先写前置寄存器。 */
    const char *prereg_name;                        /* 前置写日志名称。 */
} Inv_Control_Active_t;

/* 每个物理端口使用独立的控制请求环形队列，端口忙时不会阻塞提交线程。 */
typedef struct Inv_Control_Queue {
    Inv_Control_Request_t requests[INV_CONTROL_QUEUE_SIZE]; /* 等待执行的控制请求。 */
    uint8_t read_index;                                      /* 下一项待取控制请求下标。 */
    uint8_t write_index;                                     /* 下一项待写控制请求下标。 */
    uint8_t count;                                           /* 当前队列中的有效请求数量。 */
} Inv_Control_Queue_t;

/* 周期抄读活动数据只在等待周期读响应期间有效，普通请求也统一放在points[0]。 */
typedef struct Inv_Data_Read_Active {
    Inv_Data_Point_Config_t points[INV_DATA_PHASE_COMBINE_MAX]; /* 当前请求合并的数据点配置，最多包含三相数据。 */
    uint8_t point_count;                                        /* 当前请求合并的数据点数量，普通请求固定为1。 */
    uint16_t reg_count;                                         /* 当前请求包含的寄存器总数，用于组帧及校验响应长度。 */
    rt_bool_t idle_after_active;                                /* RT_TRUE表示当前数据点完成后需要进入10秒空闲。 */
} Inv_Data_Read_Active_t;

/* 周期读与控制事务不会同时占用同一串口，使用联合体复用两类活动数据内存。 */
typedef union Inv_Data_Active {
    Inv_Data_Read_Active_t read;       /* 周期抄读及连续三相数据合并使用的活动数据。 */
    Inv_Control_Active_t control;      /* 控制写使用的活动数据。 */
} Inv_Data_Active_t;

/* 串口编号和档案端口映射固定不变，放入只读表后无需在每个运行上下文中重复保存。 */
typedef struct Inv_Data_Port_Config {
    uint16_t uart_no;                  /* 串口管理模块使用的逻辑串口编号。 */
    uint8_t archive_port;              /* 当前串口对应的逆变器档案接入端口。 */
    uint16_t secondary_uart_no;        /* 同一RJ45的第二路串口；UART_NO_MAXS表示不支持转发。 */
} Inv_Data_Port_Config_t;

/* 单个端口上下文保存独立档案游标、当前请求、超时tick及接收邮箱。 */
typedef struct Inv_Data_Port_Context {
    uint8_t port_index;                      /* 只读端口配置表下标，范围0～2。 */
    volatile rt_bool_t poll_enabled;         /* 识别结束后才允许本端口抄读和控制，防止两类事务占用同一串口。 */
    volatile rt_bool_t scan_active;          /* RT_TRUE表示识别状态机持有本端口线路，抄读侧只收尾不发起。 */
    uint8_t archive_index;                   /* 下一次查找数据点使用的档案槽位游标。 */
    uint8_t point_index;                     /* 周期抄读下一点下标，范围0～17。 */
    uint8_t active_archive_index;            /* 当前已发送请求所属的档案槽位下标。 */
    uint8_t slave_addr;                      /* 当前已发送请求使用的Modbus从站地址。 */
    Inv_Data_Port_State_t state;             /* 当前端口处于可发送、等待响应或空闲状态。 */
    Inv_Data_Port_State_t resume_state;      /* 实时控制完成后需要恢复的周期抄读状态。 */
    Inv_Data_Active_t active;                /* 当前线上事务使用的周期读或控制活动数据。 */
    Inv_Control_Queue_t control_queue;       /* 当前端口等待发送的高优先级控制请求。 */
    rt_tick_t request_tick;                  /* 当前请求完整写入串口时记录的系统tick。 */
    rt_tick_t archive_poll_start_tick[INVERTER_ARCHIVE_MAX_COUNT]; /* 各档案最近一轮首帧成功发送时间。 */
    rt_bool_t archive_poll_valid[INVERTER_ARCHIVE_MAX_COUNT]; /* 独立计时是否已建立，首次抄读不等待。 */
    uint8_t archive_poll_index;              /* 当前周期起点所属的档案槽位下标。 */
    rt_bool_t archive_poll_started;          /* RT_TRUE表示当前档案至少成功发送过一帧周期请求。 */
    uint8_t rx_frame[INV_DATA_RX_FRAME_SIZE]; /* 当前端口接收到的完整Modbus响应报文。 */
    uint16_t rx_frame_len;                   /* rx_frame缓冲区中的有效响应报文长度。 */
    volatile rt_bool_t rx_ready;             /* RT_TRUE表示接收邮箱中存在待解析响应。 */
    Inv_Forward_Queue_t forward_queue;       /* 第二路提交并等待从当前第一路发出的原始报文队列。 */
    Inv_Forward_Frame_t forward_active;      /* 当前已经通过第一路发送并等待回复的原始报文。 */
    rt_bool_t forward_superseded;            /* 新请求已登记，当前在途请求的回复必须丢弃。 */
    struct rt_mutex forward_reply_mutex;     /* 串行化新请求登记与旧回复检查、发送，不在中断中使用。 */
    Inv_Data_Port_State_t forward_resume_state; /* 转发结束后恢复的周期READY或设备空闲状态。 */
    rt_bool_t forward_allowed;               /* 每完成一项周期读或识别请求，最多允许转发一帧。 */
    volatile rt_bool_t demand_pending;        /* RT_TRUE表示645线程正在等待本端口实时读取。 */
    volatile rt_bool_t demand_cancelled;      /* 上层等待超时后停止未发送的后续点。 */
    uint8_t demand_archive_index;             /* 实时读取目标档案下标。 */
    uint32_t demand_point_mask;               /* 尚未完成的实时读取点位图。 */
    struct rt_semaphore demand_sem;           /* 实时读取整批完成后唤醒645线程。 */
    rt_bool_t demand_sem_initialized;         /* 防止重复初始化静态信号量。 */
} Inv_Data_Port_Context_t;

/* 三个物理串口与档案接入端口保持固定映射，运行上下文只需保存本表下标。 */
static const Inv_Data_Port_Config_t g_inv_data_port_configs[INV_DATA_PORT_COUNT] = {
        {UART6_NO, INV_PORT_RS485_2, UART_NO_MAXS}, /* 独立RS485-II没有配对的第二路串口。 */
        {UART4_NO, INV_PORT_RJ45_1, UART1_NO},      /* 档案端口1：RJ45-1-2（UART1）收到的报文通过RJ45-1-1（UART4）转发。 */
        {UART7_NO, INV_PORT_RJ45_2, UART5_NO},      /* 档案端口2：RJ45-2-2（UART5）收到的报文通过RJ45-2-1（UART7）转发。 */
};

/* 实时数据数组下标与档案槽位下标固定对应，数据不写入Flash。 */
Inv_Data_t g_inv_data[INVERTER_ARCHIVE_MAX_COUNT]; /* 12个档案槽位对应的数据、参数和控制实时值。 */

/* 三个有线端口分别维护一套完全独立的周期抄读状态。 */
static Inv_Data_Port_Context_t g_inv_data_ports[INV_DATA_PORT_COUNT];

/* Only the 645 worker submits exchanges. The cycle thread owns the physical bus. */
typedef enum {
    INV_BLE_IDLE, INV_BLE_QUEUED, INV_BLE_ACTIVE, INV_BLE_DONE, INV_BLE_ABANDONED
} Inv_Ble_Phase_t;

static struct {
    volatile Inv_Ble_Phase_t phase;
    uint16_t uart_no;
    uint16_t len;
    rt_tick_t queued_tick;
    Inv_Data_Port_State_t resume_state;
    rt_err_t result;
    uint8_t frame[MODBUS_RTU_ADU_MAX]; /* Reused for the reply after address/function matching. */
    struct rt_semaphore completion;
} g_inv_ble;

/* 控制结果使用独立环形队列，后续645模块可以通过查询接口异步取走。 */
static Inv_Control_Result_Info_t g_inv_control_results[INV_CONTROL_RESULT_QUEUE_SIZE]; /* 保存待上层读取的异步控制结果。 */
static uint8_t g_inv_control_result_read_index;  /* 下一项待取控制结果下标。 */
static uint8_t g_inv_control_result_write_index; /* 下一项待写控制结果下标。 */
static uint8_t g_inv_control_result_count;       /* 当前结果队列中的有效结果数量。 */
static uint32_t g_inv_control_request_id;        /* 所有控制请求共用的递增唯一流水号。 */
static struct rt_semaphore g_inv_control_result_sem; /* 控制结果到达时唤醒等待结果的上层线程。 */
static rt_bool_t g_inv_control_result_sem_initialized; /* RT_TRUE表示结果信号量已经初始化。 */
static volatile rt_bool_t g_inv_data_initialized; /* RT_TRUE表示端口上下文已经完成初始化。 */

/* 数据类各数组对应的日志名称。 */
static const char *g_inv_data_u_name[ENUM_PHASE_MAX] = {"Ua", "Ub", "Uc"}; /* 三相电压点日志名称。 */
static const char *g_inv_data_i_name[ENUM_PHASE_MAX] = {"Ia", "Ib", "Ic"}; /* 三相电流点日志名称。 */
static const char *g_inv_data_p_name[ENUM_PMAX] = {"Pa", "Pb", "Pc", "Pt"}; /* 分相及总有功功率日志名称。 */
static const char *g_inv_data_q_name[ENUM_QMAX] = {"Qa", "Qb", "Qc", "Qt"}; /* 分相及总无功功率日志名称。 */
static const char *g_inv_data_pf_name[ENUM_PFMAX] = {"PFa", "PFb", "PFc", "PFt"}; /* 分相及总功率因数日志名称。 */

/* 通信状态判断 */
#define INV_COMM_OK     0
#define INV_COMM_ERR    1

uint8_t comm_status[INVERTER_ARCHIVE_MAX_COUNT] = {0};
uint8_t comm_err_cnt[INVERTER_ARCHIVE_MAX_COUNT] = {0};

void is_comm_ok(uint8_t inv_index)
{
    if (inv_index >= INVERTER_ARCHIVE_MAX_COUNT) return;

    comm_status[inv_index]  = INV_COMM_OK;
    comm_err_cnt[inv_index] = 0;
    rt_kprintf("INV%d comm ok, comm_status = %d\n", inv_index, comm_status[inv_index]);
}

void is_comm_err(uint8_t inv_index)
{
    if (inv_index >= INVERTER_ARCHIVE_MAX_COUNT) return;

    if(comm_err_cnt[inv_index] < ctu_cfg.comm_err_daily_max_count)
    {
        ++comm_err_cnt[inv_index];
//        if(comm_err_cnt[inv_index] < ctu_cfg.comm_err_daily_max_count)
//        {
            comm_status[inv_index]  = INV_COMM_ERR;
//        }
    }
    else{
        comm_status[inv_index]  = INV_COMM_ERR;
    }

    rt_kprintf("INV%d comm err, comm_status = %d\n", inv_index, comm_status[inv_index]);
}


/* 从只读端口配置表取得当前状态机对应的串口编号。 */
static uint16_t inv_data_uart_no(const Inv_Data_Port_Context_t *context)
{
    return g_inv_data_port_configs[context->port_index].uart_no;
}

/* 从只读端口配置表取得当前状态机对应的档案接入端口。 */
static uint8_t inv_data_archive_port(const Inv_Data_Port_Context_t *context)
{
    return g_inv_data_port_configs[context->port_index].archive_port;
}

/* 所有等待状态都表示串口已有在线事务，接收层只在这些状态下接收响应。 */
static rt_bool_t inv_data_state_waiting_response(Inv_Data_Port_State_t state)
{
    /* 周期读、控制及透明转发等待状态都已经独占第一路串口。 */
    if((state == INV_DATA_PORT_WAIT_PERIODIC_READ) ||
       (state == INV_DATA_PORT_WAIT_CONTROL_PREREG) ||
       (state == INV_DATA_PORT_WAIT_CONTROL_WRITE) ||
       (state == INV_DATA_PORT_WAIT_ON_DEMAND_READ) ||
       (state == INV_DATA_PORT_WAIT_FORWARD_RESPONSE) ||
       (state == INV_DATA_PORT_WAIT_BLE_RESPONSE)) {
        return RT_TRUE;
    }

    return RT_FALSE;
}


/* 每秒根据总有功功率更新全部档案的运行状态，不额外增加轮询线程。 */
static void inv_data_update_run_states(rt_tick_t now)
{
    uint8_t archive_index;

    for(archive_index = 0U; archive_index < INVERTER_ARCHIVE_MAX_COUNT; ++archive_index) {
        Inv_Data_t *data = &g_inv_data[archive_index];
        const Inv_RealtimeValue_t *total_power = &data->data.Px[ENUM_PT];
        const Inv_Proto_t *protocol;
        int64_t power_scale = 1;
        int64_t power_w_left;
        int64_t threshold_right;
        uint8_t decimal_index;

        /* 没有有效档案时不存在可判断的逆变器。 */
        if(g_inv_archive_lib.valid[archive_index] != INVERTER_ARCHIVE_VALID) {
            data->run_state = INV_RUN_STATE_UNKNOWN;
            continue;
        }


        protocol = Inv_Archive_Get_Protocol(archive_index);
        if((protocol == RT_NULL) ||
           (protocol->data.Px[ENUM_PT].reg_addr == INVERTER_PROTOCOL_REGISTER_UNUSED) ||
           (total_power->valid == 0U) ||
           ((rt_tick_t)(now - total_power->update_tick) > INV_RUN_POWER_MAX_AGE_TICKS)) {
            data->run_state = INV_RUN_STATE_UNKNOWN;
            continue;
        }

        /* 功率点按kW定点数保存：value×1000与5W×10^decimal_places比较，避免浮点误差。 */
        for(decimal_index = 0U;
            decimal_index < protocol->data.Px[ENUM_PT].decimal_places;
            ++decimal_index) {
            power_scale *= 10;
        }
        power_w_left = (int64_t)total_power->value * 1000;
        threshold_right = (int64_t)INV_RUN_POWER_THRESHOLD_W * power_scale;

        if(power_w_left > threshold_right) {
            data->run_state = INV_RUN_STATE_ON;
        }
        else if(power_w_left < threshold_right) {
            data->run_state = INV_RUN_STATE_OFF;
        }
        else {
            data->run_state = INV_RUN_STATE_OFF; /* 总有功功率等于5W时归入关机状态，避免产生不连续的未知点。 */
        }
    }
}

/* 供645实时刷新总有功功率后立即重算状态，避免等待下一次1秒维护。 */
void Inv_Data_Update_Run_States(void)
{
    inv_data_update_run_states(rt_tick_get());
}


/* 按档案接入端口查找对应的周期抄读端口上下文。 */
static Inv_Data_Port_Context_t *inv_control_find_port_context(uint8_t archive_index)
{
    uint8_t archive_port; /* 目标档案记录的物理接入端口。 */
    uint8_t index;        /* 三个周期抄读端口的遍历下标。 */

    /* 档案下标越界或档案当前无效时不能查找下行端口。 */
    if((archive_index >= INVERTER_ARCHIVE_MAX_COUNT) ||
       (g_inv_archive_lib.valid[archive_index] != INVERTER_ARCHIVE_VALID)) {
        return RT_NULL;
    }

    archive_port = g_inv_archive_lib.archives[archive_index].port; /* 保存端口号以便匹配只读映射表。 */

    /* 三个端口配置的archive_port与档案中的接入端口使用同一套编号。 */
    for(index = 0U; index < INV_DATA_PORT_COUNT; ++index) {
        /* 映射表端口号与档案端口号一致时返回该端口的独立状态机。 */
        if(inv_data_archive_port(&g_inv_data_ports[index]) == archive_port) {
            return &g_inv_data_ports[index];
        }
    }

    return RT_NULL;
}

/* 从端口控制队列安全取出最早提交的一项请求。 */
static rt_bool_t inv_control_queue_get(Inv_Control_Queue_t *queue, Inv_Control_Request_t *request)
{
    rt_base_t level; /* 读取环形队列前保存的中断级别。 */

    /* 队列或输出指针为空时不能读取控制请求。 */
    if((queue == RT_NULL) || (request == RT_NULL)) {
        return RT_FALSE;
    }

    level = rt_hw_interrupt_disable();

    /* 队列为空时恢复中断并返回没有请求。 */
    if(queue->count == 0U) {
        rt_hw_interrupt_enable(level);
        return RT_FALSE;
    }

    *request = queue->requests[queue->read_index];
    queue->read_index = (queue->read_index + 1U) % INV_CONTROL_QUEUE_SIZE;
    --queue->count;
    rt_hw_interrupt_enable(level);
    return RT_TRUE;
}

/* 按流水号删除尚未执行的时段命令，保留队列中其他请求的原有顺序。 */
void Inv_Control_Cancel_Queued(uint32_t request_id)
{
    uint8_t port_index;
    rt_base_t level;

    if(request_id == 0U) {
        return;
    }
    level = rt_hw_interrupt_disable();
    for(port_index = 0U; port_index < INV_DATA_PORT_COUNT; ++port_index) {
        Inv_Control_Queue_t *queue = &g_inv_data_ports[port_index].control_queue;
        uint8_t offset;
        uint8_t kept = 0U;
        for(offset = 0U; offset < queue->count; ++offset) {
            uint8_t source = (queue->read_index + offset) % INV_CONTROL_QUEUE_SIZE;
            if(queue->requests[source].request_id != request_id) {
                uint8_t target = (queue->read_index + kept) % INV_CONTROL_QUEUE_SIZE;
                queue->requests[target] = queue->requests[source];
                ++kept;
            }
        }
        queue->count = kept;
        queue->write_index = (queue->read_index + kept) % INV_CONTROL_QUEUE_SIZE;
    }
    rt_hw_interrupt_enable(level);
}

/* 查询端口控制队列是否存在待执行命令，读取计数时使用临界区避免并发提交。 */
static rt_bool_t inv_control_queue_has_request(Inv_Control_Queue_t *queue)
{
    rt_base_t level;       /* 读取队列计数前保存的中断级别。 */
    rt_bool_t has_request; /* 当前端口队列是否至少包含一项控制请求。 */

    level = rt_hw_interrupt_disable();
    has_request = (queue->count > 0U) ? RT_TRUE : RT_FALSE;
    rt_hw_interrupt_enable(level);
    return has_request;
}

/* 将控制最终结果写入公共结果队列，队列满时保留最新结果并丢弃最旧结果。 */
static void inv_control_push_result(const Inv_Control_Request_t *request,
                                    Inv_Control_Result_t result,
                                    uint8_t exception_code)
{
    Inv_Control_Result_Info_t result_info;  /* 即将写入公共结果队列的完整结果。 */
    rt_base_t level;                        /* 更新公共结果队列前保存的中断级别。 */
    rt_bool_t release_result_sem = RT_TRUE; /* 是否需要为新增结果增加一次信号量计数。 */

    rt_memset(&result_info, 0, sizeof(result_info)); /* 清除结果结构的保留内容。 */
    result_info.request = *request;
    result_info.result = result;
    result_info.exception_code = exception_code;
    result_info.finish_tick = rt_tick_get(); /* 记录下行控制流程结束时刻供上层诊断。 */

    level = rt_hw_interrupt_disable();

    /* 队列已满时用最新结果替换最旧结果，结果总数不变，因此不增加信号量计数。 */
    if(g_inv_control_result_count >= INV_CONTROL_RESULT_QUEUE_SIZE) {
        g_inv_control_result_read_index = (g_inv_control_result_read_index + 1U) % INV_CONTROL_RESULT_QUEUE_SIZE;
        --g_inv_control_result_count;
        release_result_sem = RT_FALSE;
    }

    g_inv_control_results[g_inv_control_result_write_index] = result_info;
    g_inv_control_result_write_index = (g_inv_control_result_write_index + 1U) % INV_CONTROL_RESULT_QUEUE_SIZE;
    ++g_inv_control_result_count;
    rt_hw_interrupt_enable(level);

    /* 新增结果后释放一次信号量，正在等待的上层线程会立即被唤醒。 */
    if(release_result_sem == RT_TRUE) {
        rt_sem_release(&g_inv_control_result_sem); /* 唤醒一个正在等待控制结果的上层线程。 */
    }
}

/* 将只读协议寄存器复制为统一抄读配置，避免直接读取1字节对齐结构中的16位字段。 */
static void inv_data_copy_read_config(Inv_Data_Point_Config_t *point, const Inv_RegBlk_t *reg)
{
    Inv_RegBlk_t local_reg; /* 对齐副本，避免直接访问紧凑结构中的16位字段。 */

    rt_memcpy(&local_reg, reg, sizeof(local_reg)); /* 通过字节复制安全取得协议库配置。 */
    point->reg_addr = local_reg.reg_addr;
    point->reg_count = local_reg.reg_cnt;
    point->function_code = local_reg.func_code;
    point->data_type = local_reg.data_type;
    point->byte_order = local_reg.byte_order;
    point->decimal_places = local_reg.decimal_places;
}

/* 将控制点的读寄存器配置转换为周期采集配置，功能码取自协议库读块。 */
static void inv_data_copy_ctrl_config(Inv_Data_Point_Config_t *point, const Inv_ReadRegBlk_t *reg)
{
    Inv_ReadRegBlk_t local_reg; /* 控制点读寄存器配置的对齐副本。 */

    rt_memcpy(&local_reg, reg, sizeof(local_reg));
    point->reg_addr = local_reg.reg_addr;
    point->reg_count = local_reg.reg_cnt;
    point->function_code = local_reg.func_code;
    point->data_type = local_reg.data_type;
    point->byte_order = local_reg.byte_order;
    point->decimal_places = local_reg.decimal_places;
}

/* 按控制类型选择协议库中对应的前置使能寄存器首条配置、条数和步长。
 * 同一厂家某个控制点存在多个前置使能时，首条指针之后按步长排列的就是全部前置。
 * 步长取自前置数据表的元素大小，因为元素结构为{厂家ID, 前置配置}，
 * 相邻两条同名成员的间隔并不等于sizeof(Inv_CtrlDefaultRegBlk_t)。 */
static const Inv_CtrlDefaultRegBlk_t *inv_control_prereg_block(const Inv_ProtoPreReg_t *prereg,
                                                               Inv_Control_Type_t type,
                                                               uint16_t *stride,
                                                               uint8_t *count)
{
    switch(type) {
    case INV_CONTROL_POWER_ON:
        *count = prereg->pwr_on_pre_cnt;
        *stride = prereg->pwr_on_pre_stride;
        return prereg->pwr_on_pre;
    case INV_CONTROL_POWER_OFF:
        *count = prereg->pwr_off_pre_cnt;
        *stride = prereg->pwr_off_pre_stride;
        return prereg->pwr_off_pre;
    case INV_CONTROL_ACTIVE_POWER:
        *count = prereg->active_pwr_pre_cnt;
        *stride = prereg->active_pwr_pre_stride;
        return prereg->active_pwr_pre;
    case INV_CONTROL_REACTIVE_POWER:
        *count = prereg->reactive_pwr_pre_cnt;
        *stride = prereg->reactive_pwr_pre_stride;
        return prereg->reactive_pwr_pre;
    case INV_CONTROL_POWER_FACTOR:
        *count = prereg->pwr_factor_pre_cnt;
        *stride = prereg->pwr_factor_pre_stride;
        return prereg->pwr_factor_pre;
    case INV_CONTROL_ACTIVE_POWER_PERCENT:
        *count = prereg->active_pwr_pct_pre_cnt;
        *stride = prereg->active_pwr_pct_pre_stride;
        return prereg->active_pwr_pct_pre;
    default:
        *count = prereg->reactive_pwr_pct_pre_cnt;
        *stride = prereg->reactive_pwr_pct_pre_stride;
        return prereg->reactive_pwr_pct_pre;
    }
}

/* 按步长取前置数据表中第index条配置，不能直接用数组下标，否则步长与元素大小不符时会错位。 */
static const Inv_CtrlDefaultRegBlk_t *inv_control_prereg_at(const Inv_Control_Active_t *active,
                                                            uint8_t index)
{
    const uint8_t *base = (const uint8_t *)active->prereg;
    uint16_t stride = active->prereg_stride;

    /* 未配置步长时退化为结构体大小，避免除以0或死循环。 */
    if(stride == 0U) {
        stride = (uint16_t)sizeof(Inv_CtrlDefaultRegBlk_t);
    }
    return (const Inv_CtrlDefaultRegBlk_t *)(base + ((uint32_t)index * (uint32_t)stride));
}

/* 前置寄存器配置是否可用于实际下发，地址0xFFFF或字段非法时视为未配置。 */
static rt_bool_t inv_control_prereg_config_valid(const Inv_CtrlDefaultRegBlk_t *prereg)
{
    /* 未配置前置寄存器时控制直接按原流程下发。 */
    if(prereg->reg_addr == INVERTER_PROTOCOL_REGISTER_UNUSED) {
        return RT_FALSE;
    }
    /* 前置写同样只能使用06、10或13功能码，寄存器数量不能超过内部容量。 */
    if((prereg->reg_cnt == 0U) || (prereg->reg_cnt > INV_CONTROL_REGISTER_MAX)) {
        return RT_FALSE;
    }
    if(((prereg->write_func_code == MODBUS_FUNC_WRITE_SINGLE) && (prereg->reg_cnt != 1U)) ||
       ((prereg->write_func_code != MODBUS_FUNC_WRITE_SINGLE) &&
        (MODBUS_IS_WRITE_MULTIPLE(prereg->write_func_code) == 0))) {
        return RT_FALSE;
    }
    return RT_TRUE;
}

/* 前置写日志名称与主控制名称区分，便于现场抓包核对两帧报文。 */
static const char *inv_control_prereg_name(Inv_Control_Type_t type)
{
    switch(type) {
    case INV_CONTROL_POWER_ON:
        return "power_on_pre";
    case INV_CONTROL_POWER_OFF:
        return "power_off_pre";
    case INV_CONTROL_ACTIVE_POWER:
        return "active_power_pre";
    case INV_CONTROL_REACTIVE_POWER:
        return "reactive_power_pre";
    case INV_CONTROL_POWER_FACTOR:
        return "power_factor_pre";
    case INV_CONTROL_ACTIVE_POWER_PERCENT:
        return "active_power_percent_pre";
    default:
        return "reactive_power_percent_pre";
    }
}

/* 根据控制类型从档案协议中取得写寄存器配置和实时数据存储位置。 */
static Inv_Control_Result_t inv_control_get_active(const Inv_Control_Request_t *request,
                                                   Inv_Control_Active_t *active)
{
    const Inv_Proto_t *protocol;         /* 目标档案绑定的厂家协议库。 */
    const Inv_ProtoPreReg_t *prereg;     /* 目标档案绑定的前置协议库。 */
    Inv_CtrlRegBlk_t ctrl_reg;           /* 数值类控制寄存器的对齐副本。 */
    Inv_CtrlDefaultRegBlk_t default_reg; /* 开关机控制寄存器的对齐副本。 */

    /* 请求指针、输出指针、档案下标或控制类型无效时不能取得配置。 */
    if((request == RT_NULL) || (active == RT_NULL) ||
       (request->archive_index >= INVERTER_ARCHIVE_MAX_COUNT) ||
       (request->type < INV_CONTROL_POWER_ON) || (request->type >= INV_CONTROL_TYPE_MAX)) {
        return INV_CONTROL_RESULT_ARCHIVE_INVALID;
    }

    /* 控制命令排队后档案可能被其他流程置为无效，因此执行前需要重新检查。 */
    if(g_inv_archive_lib.valid[request->archive_index] != INVERTER_ARCHIVE_VALID) {
        return INV_CONTROL_RESULT_ARCHIVE_INVALID;
    }

    protocol = Inv_Archive_Get_Protocol(request->archive_index); /* 取得组写报文所需的控制寄存器配置。 */

    /* 有效档案没有匹配协议指针时不能确定控制寄存器。 */
    if(protocol == RT_NULL) {
        return INV_CONTROL_RESULT_PROTOCOL_MISSING;
    }

    rt_memset(active, 0, sizeof(*active)); /* 防止上一次控制事务的配置残留。 */
    active->request = *request;

    /* 开关机控制使用协议库中各自配置的固定默认写入值。 */
    if((request->type == INV_CONTROL_POWER_ON) || (request->type == INV_CONTROL_POWER_OFF)) {
        /* 开机和关机分别选择协议库中的固定寄存器和值。 */
        if(request->type == INV_CONTROL_POWER_ON) {
            rt_memcpy(&default_reg, &protocol->ctrl.pwr_on, sizeof(default_reg));
            active->target = RT_NULL; /* 开机寄存器只写，不保存或回读实时值。 */
            active->name = "power_on";
        }
        /* 关机请求选择关机固定值，同样不配置实时回读目标。 */
        else {
            rt_memcpy(&default_reg, &protocol->ctrl.pwr_off, sizeof(default_reg));
            active->target = RT_NULL; /* 关机寄存器只写，不保存或回读实时值。 */
            active->name = "power_off";
        }

        active->reg_addr = default_reg.reg_addr;
        active->reg_count = default_reg.reg_cnt;
        active->function_code = default_reg.write_func_code;
        active->data_type = default_reg.data_type;
        active->byte_order = default_reg.byte_order;
        active->decimal_places = default_reg.decimal_places;
        active->request.value = default_reg.write_default_val;
    }
    /* 其他控制项使用调用方提供的定点整数值。 */
    else {
        /* 根据控制类型选择对应寄存器配置和实时数据回读目标。 */
        switch(request->type) {
        case INV_CONTROL_ACTIVE_POWER:
            rt_memcpy(&ctrl_reg, &protocol->ctrl.active_pwr_ctrl, sizeof(ctrl_reg));
            active->target = &g_inv_data[request->archive_index].ctrl.active_pwr_ctrl;
            active->name = "active_power";
            break;

        case INV_CONTROL_REACTIVE_POWER:
            rt_memcpy(&ctrl_reg, &protocol->ctrl.reactive_pwr_ctrl, sizeof(ctrl_reg));
            active->target = &g_inv_data[request->archive_index].ctrl.reactive_pwr_ctrl;
            active->name = "reactive_power";
            break;

        case INV_CONTROL_POWER_FACTOR:
            rt_memcpy(&ctrl_reg, &protocol->ctrl.pwr_factor_ctrl, sizeof(ctrl_reg));
            active->target = &g_inv_data[request->archive_index].ctrl.pwr_factor_ctrl;
            active->name = "power_factor";
            break;

        case INV_CONTROL_ACTIVE_POWER_PERCENT:
            rt_memcpy(&ctrl_reg, &protocol->ctrl.active_pwr_pct_ctrl, sizeof(ctrl_reg));
            active->target = &g_inv_data[request->archive_index].ctrl.active_pwr_pct_ctrl;
            active->name = "active_power_percent";
            break;

        default:
            rt_memcpy(&ctrl_reg, &protocol->ctrl.reactive_pwr_pct_ctrl, sizeof(ctrl_reg));
            active->target = &g_inv_data[request->archive_index].ctrl.reactive_pwr_pct_ctrl;
            active->name = "reactive_power_percent";
            break;
        }

        active->reg_addr = ctrl_reg.reg_addr;
        active->reg_count = ctrl_reg.reg_cnt;
        active->function_code = ctrl_reg.func_code;
        active->data_type = ctrl_reg.data_type;
        active->byte_order = ctrl_reg.byte_order;
        active->decimal_places = ctrl_reg.decimal_places;
    }

    /* 未配置地址、寄存器数量超出内部编码容量或写功能码不匹配时不支持控制。 */
    if((active->reg_addr == INVERTER_PROTOCOL_REGISTER_UNUSED) ||
       (active->reg_count == 0U) || (active->reg_count > INV_CONTROL_REGISTER_MAX) ||
       ((active->function_code != MODBUS_FUNC_WRITE_SINGLE) &&
        (MODBUS_IS_WRITE_MULTIPLE(active->function_code) == 0))) {
        return INV_CONTROL_RESULT_UNSUPPORTED;
    }

    /* 06功能码只能写一个寄存器，10或13功能码数量还必须符合Modbus上限。 */
    if(((active->function_code == MODBUS_FUNC_WRITE_SINGLE) && (active->reg_count != 1U)) ||
       (MODBUS_IS_WRITE_MULTIPLE(active->function_code) &&
        (active->reg_count > MODBUS_WRITE_REG_MAX))) {
        return INV_CONTROL_RESULT_UNSUPPORTED;
    }

    /* 取档案绑定的前置协议库，按控制类型取得前置使能首条配置和条数。 */
    prereg = Inv_Archive_Get_PreReg(request->archive_index);
    if(prereg != RT_NULL) {
        uint8_t prereg_count = 0U;
        uint16_t prereg_stride = 0U;
        const Inv_CtrlDefaultRegBlk_t *prereg_block =
            inv_control_prereg_block(prereg, request->type, &prereg_stride, &prereg_count);

        /* 首条配置地址非FFFF且字段合法时，本次控制先依次下发全部前置使能寄存器。 */
        if((prereg_block != RT_NULL) && (prereg_count != 0U) &&
           (inv_control_prereg_config_valid(prereg_block) == RT_TRUE)) {
            active->prereg = prereg_block;
            active->prereg_stride = prereg_stride;
            active->prereg_count = prereg_count;
            active->prereg_index = 0U;
            active->prereg_valid = RT_TRUE;
            active->prereg_name = inv_control_prereg_name(request->type);
        }
        /* 配置了非FFFF地址但字段非法时记录日志并按无前置处理，避免整台控制不可用。 */
        else if((prereg_block != RT_NULL) && (prereg_count != 0U) &&
                (prereg_block->reg_addr != INVERTER_PROTOCOL_REGISTER_UNUSED)) {
            rt_kprintf("%s archive[%d] control type[%d] prereg config invalid, write without prereg\n",
                       get_char_time(), request->archive_index + 1, request->type);
        }
    }

    return INV_CONTROL_RESULT_OK;
}

/* 按0～28数据点下标取得协议寄存器配置和对应实时数据存储位置。 */
static rt_bool_t inv_data_get_point(uint8_t archive_index,
                                    uint8_t point_index,
                                    Inv_Data_Point_Config_t *point)
{
    const Inv_Proto_t *protocol; /* 当前档案绑定的协议库。 */
    Inv_Data_t *data;            /* 当前档案对应的实时数据结构。 */
    uint8_t offset;              /* 数组类数据点在相应数组中的偏移。 */

    /* 档案下标、数据点下标或输出指针无效时无法取得抄读点。 */
    if((archive_index >= INVERTER_ARCHIVE_MAX_COUNT) ||
       (point_index >= INV_DATA_POINT_COUNT) || (point == RT_NULL)) {
        return RT_FALSE;
    }

    protocol = Inv_Archive_Get_Protocol(archive_index); /* 取得数据点寄存器配置来源。 */

    /* 档案没有匹配协议时不能取得寄存器配置。 */
    if(protocol == RT_NULL) {
        return RT_FALSE;
    }

    data = &g_inv_data[archive_index];     /* 实时数据槽位与档案下标一一对应。 */
    rt_memset(point, 0, sizeof(*point));   /* 清除未使用目标指针及名称等字段。 */
    point->point_index = point_index;

    /* 下标0～2对应A、B、C三相电压。 */
    if(point_index < ENUM_PHASE_MAX) {
        offset = point_index;
        inv_data_copy_read_config(point, &protocol->data.Ux[offset]);
        point->number_target = &data->data.Ux[offset];
        point->name = g_inv_data_u_name[offset];
    }
    /* 下标3～5对应A、B、C三相电流。 */
    else if(point_index < (ENUM_PHASE_MAX * 2U)) {
        offset = point_index - ENUM_PHASE_MAX;
        inv_data_copy_read_config(point, &protocol->data.Ix[offset]);
        point->number_target = &data->data.Ix[offset];
        point->name = g_inv_data_i_name[offset];
    }
    /* 下标6～9对应A、B、C三相及总有功功率。 */
    else if(point_index < (ENUM_PHASE_MAX * 2U + ENUM_PMAX)) {
        offset = point_index - ENUM_PHASE_MAX * 2U;
        inv_data_copy_read_config(point, &protocol->data.Px[offset]);
        point->number_target = &data->data.Px[offset];
        point->name = g_inv_data_p_name[offset];
    }
    /* 下标10～13对应A、B、C三相及总无功功率。 */
    else if(point_index < (ENUM_PHASE_MAX * 2U + ENUM_PMAX + ENUM_QMAX)) {
        offset = point_index - ENUM_PHASE_MAX * 2U - ENUM_PMAX;
        inv_data_copy_read_config(point, &protocol->data.Qx[offset]);
        point->number_target = &data->data.Qx[offset];
        point->name = g_inv_data_q_name[offset];
    }
    /* 下标14～17对应A、B、C三相及总功率因数。 */
    else if(point_index < 18U) {
        offset = point_index - 14U;
        inv_data_copy_read_config(point, &protocol->data.PFx[offset]);
        point->number_target = &data->data.PFx[offset];
        point->name = g_inv_data_pf_name[offset];
    }
    /* 下标18～22对应参数类的5个只读数据点。 */
    else if(point_index < 23U) {
        /* 参数类点下标固定映射到协议库中的五项参数配置。 */
        switch(point_index) {
        case 18U:
            inv_data_copy_read_config(point, &protocol->param.dev_no);
            point->string_target = &data->param.dev_no;
            point->name = "device_no";
            break;

        case 19U:
            inv_data_copy_read_config(point, &protocol->param.Pn);
            point->number_target = &data->param.Pn;
            point->name = "Pn";
            break;

        case 20U:
            inv_data_copy_read_config(point, &protocol->param.Qn);
            point->number_target = &data->param.Qn;
            point->name = "Qn";
            break;

        case 21U:
            inv_data_copy_read_config(point, &protocol->param.set_volt);
            point->number_target = &data->param.set_volt;
            point->name = "set_voltage";
            break;

        default:
            inv_data_copy_read_config(point, &protocol->param.output_type);
            point->number_target = &data->param.output_type;
            point->name = "output_type";
            break;
        }
    }
    /* 下标23～27对应五个允许读取的数值控制寄存器。 */
    else if(point_index < 28U) {
        /* 开机和关机是纯写命令，不加入周期轮询点。 */
        switch(point_index) {
        case 23U:
            inv_data_copy_ctrl_config(point, &protocol->ctrl.active_pwr_read);
            point->number_target = &data->ctrl.active_pwr_ctrl;
            point->name = "active_pwr_ctrl";
            break;

        case 24U:
            inv_data_copy_ctrl_config(point, &protocol->ctrl.reactive_pwr_read);
            point->number_target = &data->ctrl.reactive_pwr_ctrl;
            point->name = "reactive_pwr_ctrl";
            break;

        case 25U:
            inv_data_copy_ctrl_config(point, &protocol->ctrl.pwr_factor_read);
            point->number_target = &data->ctrl.pwr_factor_ctrl;
            point->name = "power_factor_ctrl";
            break;

        case 26U:
            inv_data_copy_ctrl_config(point, &protocol->ctrl.active_pwr_pct_read);
            point->number_target = &data->ctrl.active_pwr_pct_ctrl;
            point->name = "active_pwr_pct_ctrl";
            break;

        default:
            inv_data_copy_ctrl_config(point, &protocol->ctrl.reactive_pwr_pct_read);
            point->number_target = &data->ctrl.reactive_pwr_pct_ctrl;
            point->name = "reactive_pwr_pct_ctrl";
            break;
        }
    }
    /* 下标28对应Inv_Proto_t末尾独立的日发电量寄存器。 */
    else {
        inv_data_copy_read_config(point, &protocol->daily_energy);
        point->number_target = &data->daily_energy;
        point->name = "daily_energy";
    }

    /* 控制类回读只按读寄存器配置抄读，读寄存器配置不是03/04时将地址置0xFFFF明确按不支持处理。 */
    if((point_index >= 23U) && (point_index < 28U) &&
       ((point->reg_addr == INVERTER_PROTOCOL_REGISTER_UNUSED) ||
        ((point->function_code != MODBUS_FUNC_READ_HOLDING) &&
         (point->function_code != MODBUS_FUNC_READ_INPUT)))) {
        point->reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    }

    return RT_TRUE;
}

/* 判断数据点是否具有可以组成Modbus读请求的完整寄存器配置。 */
static rt_bool_t inv_data_point_is_readable(const Inv_Data_Point_Config_t *point)
{
    /* 地址0xFFFF或寄存器数量0表示厂家协议没有配置该数据点。 */
    if((point->reg_addr == INVERTER_PROTOCOL_REGISTER_UNUSED) || (point->reg_count == 0U)) {
        return RT_FALSE;
    }

    /* 单次读取数量超过Modbus最大值时不能组成合法请求。 */
    if(point->reg_count > MODBUS_READ_REG_MAX) {
        return RT_FALSE;
    }

    /* 数据类和控制类使用协议库中配置的03或04读功能码，参数类同样只允许这两类读功能码。 */
    if((point->function_code != MODBUS_FUNC_READ_HOLDING) &&
       (point->function_code != MODBUS_FUNC_READ_INPUT)) {
        return RT_FALSE;
    }

    return RT_TRUE;
}

/* 清除单个周期抄读数据点的有效标志，保留原数值或字符串内容供故障分析。 */
static void inv_data_invalidate_point(Inv_Data_Point_Config_t *point)
{
    /* 数值型目标存在时清除数值有效标志，后续645读取会把该数据项回复为无效。 */
    if(point->number_target != RT_NULL) {
        point->number_target->valid = 0U;
    }

    /* 字符串目标存在时清除字符串有效标志，设备编号等字符串点不会继续沿用旧协议数据。 */
    if(point->string_target != RT_NULL) {
        point->string_target->valid = 0U;
    }
}

/* 周期游标遍历18个变量点，结束后切换到下一个档案槽位。 */
static void inv_data_advance_cursor(Inv_Data_Port_Context_t *context)
{
    ++context->point_index;

    /* 当前档案的18个周期变量点遍历完成时切换下一档案。 */
    if(context->point_index >= INV_DATA_PERIODIC_POINT_COUNT) {
        context->point_index = 0U;
        ++context->archive_index;

        /* 档案槽位11完成后回到槽位0，开始下一轮周期抄读。 */
        if(context->archive_index >= INVERTER_ARCHIVE_MAX_COUNT) {
            context->archive_index = 0U;
        }
    }
}

/* 将配置的全局轮询秒数换算为系统tick，异常配置使用10秒保护值避免忙轮询。 */
static rt_tick_t inv_data_device_idle_ticks(void)
{
    uint16_t interval_seconds = ctu_cfg.poll_interval_seconds; /* 当前配置的全局逆变器周期抄读秒数。 */

    if((interval_seconds != 0U) && ((interval_seconds < 5U) || (interval_seconds > 3600U))) /* 0表示关闭周期抄读，其他异常值回退10秒。 */
    {
        interval_seconds = 10U; /* 保护回退只影响本次调度，不在后台反复擦写配置Flash。 */
    }
    return rt_tick_from_millisecond((rt_int32_t)interval_seconds * 1000); /* 最大3600000ms不会超过32位有符号范围。 */
}

/* 判断指定档案是否到期，首次抄读立即允许；tick差值支持计数回绕。 */
static rt_bool_t inv_data_archive_due(const Inv_Data_Port_Context_t *context,
                                      uint8_t archive_index, rt_tick_t now)
{
    return ((context->archive_poll_valid[archive_index] != RT_TRUE) ||
            ((rt_tick_t)(now - context->archive_poll_start_tick[archive_index]) >=
             inv_data_device_idle_ticks())) ? RT_TRUE : RT_FALSE;
}

/* 空闲期间检查本端口是否有首次或到期档案，不改变轮询游标。 */
static rt_bool_t inv_data_port_has_due_archive(const Inv_Data_Port_Context_t *context,
                                               rt_tick_t now)
{
    uint8_t archive_index;

    for(archive_index = 0U; archive_index < INVERTER_ARCHIVE_MAX_COUNT; ++archive_index) {
        if((g_inv_archive_lib.valid[archive_index] == INVERTER_ARCHIVE_VALID) &&
           (g_inv_archive_lib.archives[archive_index].port == inv_data_archive_port(context)) &&
           (Inv_Archive_Get_Protocol(archive_index) != RT_NULL) &&
           (inv_data_archive_due(context, archive_index, now) == RT_TRUE)) {
            return RT_TRUE;
        }
    }
    return RT_FALSE;
}

/* 一台读完立即释放端口，下一次调度继续检查后续档案，不等待本台剩余周期。 */
static void inv_data_start_device_idle(Inv_Data_Port_Context_t *context, uint8_t archive_index)
{
    RT_UNUSED(archive_index);
    context->active.read.idle_after_active = RT_FALSE;
    context->archive_poll_started = RT_FALSE;
    context->state = INV_DATA_PORT_READY;
}

/* 从当前游标开始查找本端口下一项有效寄存器，并返回首个数据点下标供三相合并使用。 */
static rt_bool_t inv_data_find_next_point(Inv_Data_Port_Context_t *context, uint8_t *first_point_index)
{
    uint16_t attempt; /* 为避免无可读点时死循环而设置的有限查找次数。 */

    /* 输出指针为空时无法返回本次请求的首个数据点下标。 */
    if(first_point_index == RT_NULL) {
        return RT_FALSE;
    }

    /* 查找次数上限为12个档案的18个周期点，避免没有可读点时死循环。 */
    for(attempt = 0U; attempt < (INVERTER_ARCHIVE_MAX_COUNT * INV_DATA_PERIODIC_POINT_COUNT); ++attempt) {
        uint8_t archive_index = context->archive_index; /* 本次尝试对应的档案游标。 */
        uint8_t point_index = context->point_index;     /* 本次尝试对应的数据点游标。 */
        const Inv_Archive_t *archive = &g_inv_archive_lib.archives[archive_index]; /* 当前档案只读信息。 */
        Inv_Data_Point_Config_t point;                  /* 当前候选寄存器的统一配置。 */
        rt_bool_t archive_last_point = (point_index == (INV_DATA_PERIODIC_POINT_COUNT - 1U)) ? RT_TRUE : RT_FALSE; /* 是否为档案末点。 */

        inv_data_advance_cursor(context); /* 先移动下一游标，当前点完成后可以直接继续查找。 */

        /* 只在一轮首点检查周期；本轮后续点不能被刚更新的计时起点跳过。 */
        if((point_index == 0U) &&
           (inv_data_archive_due(context, archive_index, rt_tick_get()) != RT_TRUE)) {
            context->point_index = 0U;
            context->archive_index = (archive_index + 1U) % INVERTER_ARCHIVE_MAX_COUNT;
            continue;
        }

        /* 无效档案或接入其他端口的档案不属于当前端口状态机。 */
        if((g_inv_archive_lib.valid[archive_index] != INVERTER_ARCHIVE_VALID) ||
           (archive->port != inv_data_archive_port(context))) {
            continue;
        }

        /* 档案没有实时协议指针时无法取得数据点目标，直接检查下一点。 */
        if(inv_data_get_point(archive_index, point_index, &point) == RT_FALSE) {
            /* 本台最后一项没有配置时同样结束本轮，继续检查下一档案。 */
            if(archive_last_point == RT_TRUE) {
                inv_data_start_device_idle(context, archive_index);
                return RT_FALSE;
            }

            continue;
        }

        /* 当前实时协议中的寄存器不支持或配置不可读时清除旧有效标志，并且不发送Modbus请求。 */
        if(inv_data_point_is_readable(&point) == RT_FALSE) {
            inv_data_invalidate_point(&point); /* 每轮都按当前协议库状态刷新该点的无效状态。 */

            /* 本台最后一项不可读时结束本轮，不占用端口等待本台周期。 */
            if(archive_last_point == RT_TRUE) {
                inv_data_start_device_idle(context, archive_index);
                return RT_FALSE;
            }

            continue;
        }

        context->active_archive_index = archive_index;
        context->slave_addr = archive->mb_addr;
        rt_memset(&context->active.read, 0, sizeof(context->active.read)); /* 清除上一读事务的合并点信息。 */
        context->active.read.points[0] = point;
        context->active.read.point_count = 1U;
        context->active.read.reg_count = point.reg_count;
        context->active.read.idle_after_active = archive_last_point;
        *first_point_index = point_index; /* 首点下标只参与本次组帧，不需要长期保存在端口上下文。 */
        return RT_TRUE;
    }

    context->state = INV_DATA_PORT_DEVICE_IDLE; /* 所有档案均未到期或无可读点，空闲期间允许透传。 */
    return RT_FALSE;
}

/* 按合并下标取得当前请求中的数据点配置，下标0对应第一个数据点。 */
static Inv_Data_Point_Config_t *inv_data_get_active_point(Inv_Data_Port_Context_t *context, uint8_t point_index)
{
    return &context->active.read.points[point_index];
}

/* 将地址连续且功能码相同的三相电压或三相电流合并到当前Modbus读请求。 */
static void inv_data_combine_phase_points(Inv_Data_Port_Context_t *context, uint8_t first_point_index)
{
    Inv_Data_Point_Config_t next_point;     /* 等待判断是否可合并的后一相数据点。 */
    Inv_Data_Point_Config_t *previous_point; /* 当前合并请求中的最后一个数据点。 */
    uint8_t group_last_index;                /* 当前三相电压或电流组的末点下标。 */
    uint8_t next_point_index;                /* 下一候选三相数据点下标。 */

    /* 数据点0～2是三相电压，数据点3～5是三相电流，其他类型不进行合并。 */
    if(first_point_index < ENUM_PHASE_MAX) {
        group_last_index = ENUM_PHASE_MAX - 1U;
    }
    /* 首点位于3～5时只允许继续合并同组三相电流。 */
    else if(first_point_index < (ENUM_PHASE_MAX * 2U)) {
        group_last_index = ENUM_PHASE_MAX * 2U - 1U;
    }
    /* 有功、无功、功率因数和参数控制点不使用本连续合并功能。 */
    else {
        return;
    }

    /* 最多合并同一组中的三个数据点，遇到地址不连续或配置不同立即停止。 */
    while(context->active.read.point_count < INV_DATA_PHASE_COMBINE_MAX) {
        next_point_index = first_point_index + context->active.read.point_count;

        /* 当前点已经是本组三相数据最后一点时没有后续数据可以合并。 */
        if(next_point_index > group_last_index) {
            break;
        }

        /* 游标不在同一档案的紧邻下一点时不能越过其他数据点进行合并。 */
        if((context->archive_index != context->active_archive_index) ||
           (context->point_index != next_point_index)) {
            break;
        }

        /* 后一个三相数据点未配置有效寄存器时保留给正常游标逻辑处理。 */
        if((inv_data_get_point(context->active_archive_index, next_point_index, &next_point) == RT_FALSE) ||
           (inv_data_point_is_readable(&next_point) == RT_FALSE)) {
            break;
        }

        previous_point = inv_data_get_active_point(context, context->active.read.point_count - 1U);

        /* 只有功能码相同并且后一个起始地址紧跟前一个寄存器结束地址时才能合并。 */
        if((next_point.function_code != context->active.read.points[0].function_code) ||
           (next_point.reg_addr != (previous_point->reg_addr + previous_point->reg_count))) {
            break;
        }

        /* 合并后的寄存器总数不能超过Modbus单次读寄存器数量上限。 */
        if((context->active.read.reg_count + next_point.reg_count) > MODBUS_READ_REG_MAX) {
            break;
        }

        context->active.read.points[context->active.read.point_count] = next_point;
        ++context->active.read.point_count;
        context->active.read.reg_count += next_point.reg_count;
        inv_data_advance_cursor(context); /* 后一个数据点已并入当前请求，游标同步移动到再下一点。 */
    }

    /* 实际合并成功时打印批量读取范围，普通单点读取不增加额外日志。 */
    // if(context->active.read.point_count > 1U) {
    //     rt_kprintf("%s uart[%d] archive[%d] combined read starts at[%s], values[%d], registers[%d]\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.read.points[0].name, context->active.read.point_count, context->active.read.reg_count);
    // }
}

/* 当前请求失败或超时时清除请求内全部目标有效标志，保留旧值供故障分析。 */
static void inv_data_invalidate_active_point(Inv_Data_Port_Context_t *context)
{
    uint8_t point_index; /* 当前合并请求内的数据点遍历下标。 */

    /* 合并请求中的任意一点不能独立确认有效，因此失败时统一清除有效标志。 */
    for(point_index = 0U; point_index < context->active.read.point_count; ++point_index) {
        Inv_Data_Point_Config_t *point = inv_data_get_active_point(context, point_index); /* 当前待清除有效标志的数据点。 */

        inv_data_invalidate_point(point); /* 单点和合并点统一使用同一有效标志清除规则。 */
    }
}

/* 完成一批645触发的实时读取，恢复请求前的周期状态并通知等待线程。 */
static void inv_data_finish_demand(Inv_Data_Port_Context_t *context)
{
    context->demand_point_mask = 0U;
    context->demand_pending = RT_FALSE;
    context->state = context->resume_state;
    rt_sem_release(&context->demand_sem);
}

/* 实时读取的当前Modbus请求结束后，清除已处理点并判断整批是否完成。 */
static void inv_data_finish_demand_point(Inv_Data_Port_Context_t *context)
{
    uint8_t index;

    for(index = 0U; index < context->active.read.point_count; ++index) {
        context->demand_point_mask &= ~(1UL << context->active.read.points[index].point_index);
    }
    if((context->demand_cancelled == RT_TRUE) || (context->demand_point_mask == 0U)) {
        inv_data_finish_demand(context);
    }
    else {
        context->state = context->resume_state; /* 下一调度周期继续发送本批后续点。 */
    }
}

/* 当前已发送数据点结束后，根据档案边界进入下一数据点或10秒空闲。 */
static void inv_data_finish_active_point(Inv_Data_Port_Context_t *context)
{
    context->forward_allowed = RT_TRUE; /* 一项周期请求结束后只发放一次第二路转发机会。 */

    if(context->state == INV_DATA_PORT_WAIT_ON_DEMAND_READ) {
        inv_data_finish_demand_point(context);
        return;
    }

    /* 当前点是该逆变器最后一项时，完成后进入该端口独立的10秒空闲。 */
    if(context->active.read.idle_after_active == RT_TRUE) {
        inv_data_start_device_idle(context, context->active_archive_index);
    }
    /* 当前逆变器仍有后续数据点时直接恢复READY状态。 */
    else {
        context->state = INV_DATA_PORT_READY;
    }
}

/* 按协议字节序将Modbus寄存器转换为连续字节，返回实际写入字节数。 */
static uint16_t inv_data_registers_to_bytes(const uint16_t *registers,
                                            uint16_t register_count,
                                            uint8_t byte_order,
                                            uint8_t *output,
                                            uint16_t output_size)
{
    uint8_t source[MODBUS_RTU_ADU_MAX];          /* 按Modbus高字节在前展开的临时字节序列。 */
    uint16_t byte_count = register_count * 2U;   /* 输入寄存器对应的总字节数量。 */
    uint16_t index;                              /* 字节转换循环下标。 */

    /* 输入指针为空或输出容量为0时不能转换。 */
    if((registers == RT_NULL) || (output == RT_NULL) || (output_size == 0U)) {
        return 0U;
    }

    /* 输出缓冲区小于寄存器数据时，只转换调用方能够保存的前部数据。 */
    if(byte_count > output_size) {
        byte_count = output_size;
    }

    /* 先恢复Modbus线上高字节在前的原始字节序列。 */
    for(index = 0U; index < byte_count; ++index) {
        uint16_t register_index = index / 2U; /* 当前字节所属的输入寄存器下标。 */

        /* 偶数下标取寄存器高字节，奇数下标取寄存器低字节。 */
        if((index & 1U) == 0U) {
            source[index] = (uint8_t)(registers[register_index] >> 8U);
        }
        /* 多寄存器CDAB保持寄存器内部顺序并反转寄存器先后顺序。 */
        else {
            source[index] = (uint8_t)registers[register_index];
        }
    }

    /* BADC表示每个16位寄存器内部交换两个字节。 */
    if(byte_order == Type_Byte_BADC) {
        /* 每次处理一个16位寄存器对应的两个字节。 */
        for(index = 0U; index + 1U < byte_count; index += 2U) {
            output[index] = source[index + 1U];
            output[index + 1U] = source[index];
        }
    }
    /* DCBA表示整个数据的全部字节完全反序。 */
    else if(byte_order == Type_Byte_DCBA) {
        /* 从源数据末尾开始逐字节复制到输出缓冲区。 */
        for(index = 0U; index < byte_count; ++index) {
            output[index] = source[byte_count - 1U - index];
        }
    }
    /* CDAB表示交换16位寄存器顺序，单寄存器时交换寄存器内部字节。 */
    else if(byte_order == Type_Byte_CDAB) {
        /* 只有一个寄存器时，CDAB表示交换寄存器内部高低字节。 */
        if(byte_count == 2U) {
            output[0] = source[1];
            output[1] = source[0];
        }
        /* 多个寄存器时，CDAB保持寄存器内部字节不变并反转寄存器顺序。 */
        else {
            for(index = 0U; index + 1U < byte_count; index += 2U) {
                uint16_t source_index = byte_count - 2U - index; /* 反转后对应的源寄存器首字节。 */
                output[index] = source[source_index];
                output[index + 1U] = source[source_index + 1U];
            }
        }
    }
    /* NORMAL及未知字节序都保持Modbus线上字节顺序。 */
    /* NORMAL及未知字节序保持Modbus响应原始高字节在前顺序。 */
    else {
        rt_memcpy(output, source, byte_count);
    }

    return byte_count;
}

/* 计算10的decimal_places次方，供浮点数据转换为int32_t定点值。 */
static int32_t inv_data_decimal_scale(uint8_t decimal_places)
{
    int32_t scale = 1; /* 最终返回的10次幂缩放因子。 */
    uint8_t index;     /* 已完成乘10的小数位计数。 */

    /* int32_t最多安全保存10的9次方，超过9位时按9位处理。 */
    if(decimal_places > 9U) {
        decimal_places = 9U;
    }

    /* 逐次乘10得到定点数缩放倍数。 */
    for(index = 0U; index < decimal_places; ++index) {
        scale *= 10;
    }

    return scale;
}

/* 将int32_t控制值按照协议数据类型和字节序转换为Modbus写寄存器。 */
static rt_bool_t inv_control_value_to_registers(Inv_Control_Active_t *active)
{
    uint8_t logical_bytes[INV_DATA_NUMERIC_BYTE_MAX] = {0}; /* 高有效字节在前的逻辑数值字节。 */
    uint8_t wire_bytes[INV_DATA_NUMERIC_BYTE_MAX] = {0};    /* 按协议字节序排列的线上字节。 */
    uint64_t raw_value = 0U;                                /* 整数或浮点位模式的统一容器。 */
    uint64_t raw_float64;                                   /* float64控制值的原始位模式。 */
    uint32_t raw_float32;                                   /* float32控制值的原始位模式。 */
    float float32_value;                                    /* 按小数位还原的单精度控制值。 */
    double float64_value;                                   /* 按小数位还原的双精度控制值。 */
    uint16_t byte_count = active->reg_count * 2U;            /* 控制寄存器对应的有效字节数。 */
    uint16_t index;                                         /* 字节或寄存器转换循环下标。 */

    /* 当前控制接口不允许写入超过内部数值缓冲区容量的寄存器数据。 */
    if((active->reg_count == 0U) || (byte_count > INV_DATA_NUMERIC_BYTE_MAX)) {
        return RT_FALSE;
    }

    /* 根据协议数据类型检查数值范围并取得需要写入的原始位模式。 */
    switch(active->data_type) { /* 每个分支把调用方int32_t定点值转换为协议原始位模式。 */
    case TYPE_I8:
        /* 有符号8位控制值必须处于INT8范围。 */
        if((active->request.value < INT8_MIN) || (active->request.value > INT8_MAX)) {
            return RT_FALSE;
        }
        raw_value = (uint8_t)(int8_t)active->request.value;
        break;

    case TYPE_U8:
        /* 无符号8位控制值不允许为负数或超过UINT8上限。 */
        if((active->request.value < 0) || (active->request.value > UINT8_MAX)) {
            return RT_FALSE;
        }
        raw_value = (uint8_t)active->request.value;
        break;

    case TYPE_I16:
        /* 有符号16位控制值必须处于INT16范围。 */
        if((active->request.value < INT16_MIN) || (active->request.value > INT16_MAX)) {
            return RT_FALSE;
        }
        raw_value = (uint16_t)(int16_t)active->request.value;
        break;

    case TYPE_U16:
        /* 无符号16位控制值不允许为负数或超过UINT16上限。 */
        if((active->request.value < 0) || (active->request.value > UINT16_MAX)) {
            return RT_FALSE;
        }
        raw_value = (uint16_t)active->request.value;
        break;

    case TYPE_I32:
        /* 32位数据至少需要两个16位寄存器承载。 */
        if(byte_count < 4U) {
            return RT_FALSE;
        }
        raw_value = (uint32_t)active->request.value;
        break;

    case TYPE_U32:
    case TYPE_BIT_FIELD:
    case TYPE_BCD_TIME:
        /* 无符号32位及位域类型要求非负值并至少配置两个寄存器。 */
        if((active->request.value < 0) || (byte_count < 4U)) {
            return RT_FALSE;
        }
        raw_value = (uint32_t)active->request.value;
        break;

    case TYPE_FLOAT32:
        /* 单精度浮点位模式至少需要两个寄存器。 */
        if(byte_count < 4U) {
            return RT_FALSE;
        }
        float32_value = (float)active->request.value / inv_data_decimal_scale(active->decimal_places);
        rt_memcpy(&raw_float32, &float32_value, sizeof(raw_float32));
        raw_value = raw_float32;
        break;

    case TYPE_FLOAT64:
        /* 双精度浮点位模式必须完整占用四个寄存器。 */
        if(byte_count < 8U) {
            return RT_FALSE;
        }
        float64_value = (double)active->request.value / inv_data_decimal_scale(active->decimal_places);
        rt_memcpy(&raw_float64, &float64_value, sizeof(raw_float64));
        raw_value = raw_float64;
        break;

    /* ASCII和普通BCD控制值没有统一的int32_t编码规则，因此暂不支持。 */
    case TYPE_ASCII:
    case TYPE_BCD:
    default:
        return RT_FALSE;
    }

    /* 先按照最高有效字节在前生成协议逻辑字节序列，不足位数在前部补0。 */
    for(index = 0U; index < byte_count; ++index) {
        logical_bytes[byte_count - 1U - index] = (uint8_t)(raw_value >> (index * 8U));
    }

    /* BADC将每个16位寄存器内部的两个字节交换。 */
    if(active->byte_order == Type_Byte_BADC) {
        /* 每次交换一个寄存器对应的两个字节。 */
        for(index = 0U; index + 1U < byte_count; index += 2U) {
            wire_bytes[index] = logical_bytes[index + 1U];
            wire_bytes[index + 1U] = logical_bytes[index];
        }
    }
    /* DCBA将全部数据字节完全反序。 */
    else if(active->byte_order == Type_Byte_DCBA) {
        /* 按源数组末尾到开头的顺序逐字节复制。 */
        for(index = 0U; index < byte_count; ++index) {
            wire_bytes[index] = logical_bytes[byte_count - 1U - index];
        }
    }
    /* CDAB对单寄存器交换字节，对多寄存器反转寄存器顺序。 */
    else if(active->byte_order == Type_Byte_CDAB) {
        /* 单寄存器和多寄存器的CDAB含义不同，需要分别处理。 */
        if(byte_count == 2U) {
            wire_bytes[0] = logical_bytes[1];
            wire_bytes[1] = logical_bytes[0];
        }
        /* 多寄存器CDAB反转寄存器顺序但保持每个寄存器内部字节顺序。 */
        else {
            /* 每次复制一个反转位置上的完整16位寄存器。 */
            for(index = 0U; index + 1U < byte_count; index += 2U) {
                uint16_t source_index = byte_count - 2U - index; /* 反转后的源寄存器首字节。 */
                wire_bytes[index] = logical_bytes[source_index];
                wire_bytes[index + 1U] = logical_bytes[source_index + 1U];
            }
        }
    }
    /* NORMAL保持最高有效字节在前，未知字节序配置直接判定为转换失败。 */
    else if(active->byte_order == Type_Byte_ABCD) {
        rt_memcpy(wire_bytes, logical_bytes, byte_count);
    }
    /* 未知字节序无法可靠生成控制报文，直接返回转换失败。 */
    else {
        return RT_FALSE;
    }

    /* 将线上字节序列每两个字节组合为一个Modbus写寄存器。 */
    for(index = 0U; index < active->reg_count; ++index) {
        active->registers[index] = ((uint16_t)wire_bytes[index * 2U] << 8U) |
                                   wire_bytes[index * 2U + 1U];
    }

    return RT_TRUE;
}

/* 将BCD字节转换为int32_t，每个半字节必须位于0～9。 */
static rt_bool_t inv_data_decode_bcd(const uint8_t *bytes, uint16_t byte_count, int32_t *value)
{
    int32_t result = 0; /* 逐字节累加得到的十进制整数。 */
    uint16_t index;     /* BCD输入字节遍历下标。 */

    /* 输入或输出指针为空时不能解析BCD。 */
    if((bytes == RT_NULL) || (value == RT_NULL)) {
        return RT_FALSE;
    }

    /* 每个字节按高位十进制数字、低位十进制数字依次累加。 */
    for(index = 0U; index < byte_count; ++index) {
        uint8_t high = bytes[index] >> 4U;   /* 当前字节高半字节表示的十进制数字。 */
        uint8_t low = bytes[index] & 0x0FU;  /* 当前字节低半字节表示的十进制数字。 */

        /* 任意半字节大于9时说明数据不是合法BCD。 */
        if((high > 9U) || (low > 9U)) {
            return RT_FALSE;
        }

        /* 继续追加两位十进制数会溢出int32_t时停止解析。 */
        if(result > (INT32_MAX - (int32_t)(high * 10U + low)) / 100) {
            return RT_FALSE;
        }

        result = result * 100 + high * 10U + low;
    }

    *value = result;
    return RT_TRUE;
}

/* 根据协议数据类型和字节序将寄存器响应转换为int32_t实时值。 */
static rt_bool_t inv_data_decode_number(const Inv_Data_Point_Config_t *point,
                                        const uint16_t *registers,
                                        int32_t *value)
{
    uint8_t bytes[INV_DATA_NUMERIC_BYTE_MAX] = {0}; /* 按协议字节序恢复的连续数值字节。 */
    uint64_t raw_value = 0U;                        /* 连续字节组合后的无符号原始位模式。 */
    uint32_t raw_float;                             /* float32数据的32位原始位模式。 */
    float float32_value;                            /* 从原始位模式恢复的单精度值。 */
    double float64_value;                           /* 从原始位模式恢复的双精度值。 */
    double scaled_value;                            /* 浮点值按协议小数位放大后的定点值。 */
    uint16_t byte_count;                            /* 实际转换得到的有效字节数量。 */
    uint16_t index;                                 /* 原始字节组合循环下标。 */

    byte_count = inv_data_registers_to_bytes(registers, point->reg_count, point->byte_order, bytes, sizeof(bytes)); /* 先还原协议逻辑字节序。 */

    /* 没有得到任何数据字节时不能生成实时值。 */
    if(byte_count == 0U) {
        return RT_FALSE;
    }

    /* 连续字节按高字节在前组合为无符号原始值。 */
    for(index = 0U; index < byte_count; ++index) {
        raw_value = (raw_value << 8U) | bytes[index];
    }

    /* 不同协议数据类型最终统一转换为int32_t保存。 */
    switch(point->data_type) { /* 按协议类型解释原始位模式并统一输出int32_t。 */
    case TYPE_I8:
        *value = (int8_t)raw_value;
        break;

    case TYPE_U8:
        *value = (uint8_t)raw_value;
        break;

    case TYPE_I16:
        *value = (int16_t)raw_value;
        break;

    case TYPE_U16:
        *value = (uint16_t)raw_value;
        break;

    case TYPE_I32:
        *value = (int32_t)(uint32_t)raw_value;
        break;

    case TYPE_U32:
    case TYPE_BIT_FIELD:
    case TYPE_BCD_TIME:
        *value = (int32_t)(uint32_t)raw_value;
        break;

    case TYPE_FLOAT32:
        raw_float = (uint32_t)raw_value;
        rt_memcpy(&float32_value, &raw_float, sizeof(float32_value));
        scaled_value = (double)float32_value * inv_data_decimal_scale(point->decimal_places);

        /* 浮点定点化结果超过int32_t上限时按最大值保存。 */
        if(scaled_value > INT32_MAX) {
            *value = INT32_MAX;
        }
        /* 浮点定点化结果低于int32_t下限时按最小值保存。 */
        else if(scaled_value < INT32_MIN) {
            *value = INT32_MIN;
        }
        /* 浮点定点化结果位于int32_t范围内时直接转换。 */
        else {
            *value = (int32_t)scaled_value;
        }
        break;

    case TYPE_FLOAT64:
        rt_memcpy(&float64_value, &raw_value, sizeof(float64_value));
        scaled_value = float64_value * inv_data_decimal_scale(point->decimal_places);

        /* 双精度定点化结果超过int32_t上限时按最大值保存。 */
        if(scaled_value > INT32_MAX) {
            *value = INT32_MAX;
        }
        /* 双精度定点化结果低于int32_t下限时按最小值保存。 */
        else if(scaled_value < INT32_MIN) {
            *value = INT32_MIN;
        }
        /* 双精度定点化结果位于int32_t范围内时直接转换。 */
        else {
            *value = (int32_t)scaled_value;
        }
        break;

    case TYPE_BCD:
        return inv_data_decode_bcd(bytes, byte_count, value);

    case TYPE_ASCII:
    default:
        *value = (int32_t)(uint32_t)raw_value;
        break;
    }

    return RT_TRUE;
}

/* 将设备编号响应保存为字符串，非ASCII类型先转换为int32_t十进制文本。 */
static rt_bool_t inv_data_store_string(const Inv_Data_Point_Config_t *point,
                                       const uint16_t *registers)
{
    Inv_RealtimeString_t *target = point->string_target; /* 设备编号的实时字符串存储位置。 */
    uint8_t bytes[INV_DATA_DEVICE_NO_MAX_LEN];            /* 按协议字节序恢复的设备编号字节。 */
    uint16_t byte_count;                                  /* 实际恢复的设备编号字节数。 */
    uint16_t index;                                       /* 字符串复制循环下标。 */

    /* 字符串目标为空时不能保存设备编号。 */
    if(target == RT_NULL) {
        return RT_FALSE;
    }

    rt_memset(target->value, 0, sizeof(target->value));

    /* ASCII类型按照协议字节序直接复制可见内容。 */
    if(point->data_type == TYPE_ASCII) {
        byte_count = inv_data_registers_to_bytes(registers, point->reg_count, point->byte_order, bytes, sizeof(bytes));

        /* 遇到字符串结束符或Flash空白值时结束设备编号。 */
        for(index = 0U; index < byte_count; ++index) {
            /* 当前字节是结束符或擦除值时停止复制。 */
            if((bytes[index] == 0U) || (bytes[index] == 0xFFU)) {
                break;
            }

            target->value[index] = (char)bytes[index];
        }

        target->length = (uint8_t)index;
    }
    /* 整数或BCD设备编号统一转换为十进制字符串。 */
    else {
        int32_t number; /* 非ASCII设备编号解析得到的整数。 */

        /* 数值解析失败时设备编号保持无效。 */
        if(inv_data_decode_number(point, registers, &number) == RT_FALSE) {
            return RT_FALSE;
        }

        target->length = (uint8_t)rt_snprintf(target->value, sizeof(target->value), "%d", number);
    }

    target->update_tick = rt_tick_get();
    target->valid = 1U;
    return RT_TRUE;
}

/* 将一个数据点对应的寄存器数据写入当前档案实时数据。 */
static rt_bool_t inv_data_store_point_value(const Inv_Data_Point_Config_t *point,
                                            const uint16_t *registers)
{
    int32_t value; /* 当前寄存器按协议类型解析得到的统一实时整数。 */

    /* 字符串目标存在时按设备编号规则保存。 */
    if(point->string_target != RT_NULL) {
        return inv_data_store_string(point, registers);
    }

    /* 数值目标为空或数值解析失败时不能更新实时数据。 */
    if((point->number_target == RT_NULL) ||
       (inv_data_decode_number(point, registers, &value) == RT_FALSE)) {
        return RT_FALSE;
    }

    point->number_target->value = value;
    point->number_target->update_tick = rt_tick_get();
    point->number_target->valid = 1U;
    return RT_TRUE;
}

/* 按各数据点寄存器数量拆分合并响应，并分别写入对应的实时数据。 */
static rt_bool_t inv_data_store_active_values(Inv_Data_Port_Context_t *context,
                                              const uint16_t *registers)
{
    uint16_t register_offset = 0U; /* 当前数据点在合并响应寄存器数组中的偏移。 */
    uint8_t point_index;           /* 合并响应中的数据点遍历下标。 */

    /* 普通请求循环一次，三相连续请求最多循环三次。 */
    for(point_index = 0U; point_index < context->active.read.point_count; ++point_index) {
        Inv_Data_Point_Config_t *point = inv_data_get_active_point(context, point_index); /* 当前待保存的合并数据点配置。 */

        /* 任意数据点转换失败时整批响应按失败处理，防止部分数据被误认为本轮有效。 */
        if(inv_data_store_point_value(point, &registers[register_offset]) == RT_FALSE) {
            return RT_FALSE;
        }

        register_offset += point->reg_count;
    }

    return RT_TRUE;
}

/* 查找当前端口下一数据点、组成Modbus请求并写入对应串口。 */
static void inv_data_send_next_request(Inv_Data_Port_Context_t *context)
{
    uint8_t frame[MODBUS_READ_REQUEST_LEN]; /* 标准Modbus读请求报文缓冲区。 */
    uint8_t first_point_index;              /* 当前请求首点下标，用于判断三相连续合并。 */
    uint16_t frame_len = 0U;                /* 主机协议接口返回的请求报文长度。 */
    rt_size_t written_size;                 /* 串口管理接口实际接受的发送字节数。 */
//    char frame_name[96];

    /* 当前端口没有有效档案或可读寄存器时保持READY，等待下一次调度重新检查。 */
    if(inv_data_find_next_point(context, &first_point_index) == RT_FALSE) {
        return;
    }

    inv_data_combine_phase_points(context, first_point_index); /* 首点下标仅在本次组帧阶段用于连续三相数据判断。 */

    /* 当前寄存器配置无法组成合法Modbus请求时将该数据点置为无效。 */
    if(modbus_m_read_request(context->slave_addr,
                             context->active.read.points[0].function_code,
                             context->active.read.points[0].reg_addr,
                             context->active.read.reg_count,
                             frame,
                             sizeof(frame),
                             &frame_len) != RT_EOK) {
        rt_kprintf("%s uart[%d] archive[%d] could not build request for data[%s]\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.read.points[0].name);
        inv_data_invalidate_active_point(context);
        inv_data_finish_active_point(context);
        return;
    }

    // rt_snprintf(frame_name, sizeof(frame_name), "uart[%d] archive[%d] addr[%d] data[%s] values[%d] request", inv_data_uart_no(context), context->active_archive_index + 1, context->slave_addr, context->active.read.points[0].name, context->active.read.point_count);
    // show_arr(frame_name, frame, frame_len);
    written_size = uart_mgmt_write(inv_data_uart_no(context), frame, frame_len); /* 非阻塞提交完整Modbus请求到目标串口。 */

    /* 请求没有完整写入串口时不启动响应超时，下一次调度继续读取后续数据点。 */
    if(written_size != frame_len) {
        rt_kprintf("%s uart[%d] archive[%d] could not send full data[%s] request, expected[%d], sent[%d]\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.read.points[0].name, frame_len, written_size);
        inv_data_invalidate_active_point(context);
        inv_data_finish_active_point(context);
        return;
    }

    /* 当前档案第一帧完整提交成功时开始计算轮询周期，后续数据、控制和转发均不重置。 */
    if((context->archive_poll_started != RT_TRUE) ||
       (context->archive_poll_index != context->active_archive_index)) {
        context->archive_poll_start_tick[context->active_archive_index] = rt_tick_get();
        context->archive_poll_valid[context->active_archive_index] = RT_TRUE;
        context->archive_poll_index = context->active_archive_index;
        context->archive_poll_started = RT_TRUE;
    }

    context->request_tick = rt_tick_get();
    context->state = INV_DATA_PORT_WAIT_PERIODIC_READ;
}

/* 从端口接收邮箱安全取出一帧，复制完成后立即释放邮箱。 */
static uint16_t inv_data_take_rx_frame(Inv_Data_Port_Context_t *context, uint8_t *frame)
{
    rt_base_t level;    /* 复制单帧邮箱前保存的中断级别。 */
    uint16_t frame_len; /* 从邮箱取出的完整响应长度。 */

    level = rt_hw_interrupt_disable(); /* 防止串口接收回调在复制过程中覆盖邮箱。 */
    frame_len = context->rx_frame_len;
    rt_memcpy(frame, context->rx_frame, frame_len);
    context->rx_ready = RT_FALSE;
    rt_hw_interrupt_enable(level);
    return frame_len;
}

/* 查找并发送645实时读取批次的下一个Modbus请求。 */
static void inv_data_send_demand_request(Inv_Data_Port_Context_t *context)
{
    uint8_t frame[MODBUS_READ_REQUEST_LEN];
    uint16_t frame_len = 0U;
    rt_size_t written_size;
    uint8_t point_index;
    uint8_t group_last_index;

    /* 即使位图中全是不支持点，也要能恢复进入实时读前的端口状态。 */
    context->resume_state = context->state;

    if(context->demand_cancelled == RT_TRUE) {
        inv_data_finish_demand(context);
        return;
    }
    for(point_index = 0U; point_index < INV_DATA_POINT_COUNT; ++point_index) {
        Inv_Data_Point_Config_t point;
        if((context->demand_point_mask & (1UL << point_index)) == 0U) {
            continue;
        }
        rt_memset(&point, 0, sizeof(point));
        if((inv_data_get_point(context->demand_archive_index, point_index, &point) != RT_TRUE) ||
           (inv_data_point_is_readable(&point) != RT_TRUE)) {
            inv_data_invalidate_point(&point);
            context->demand_point_mask &= ~(1UL << point_index);
            continue;
        }
        context->active_archive_index = context->demand_archive_index;
        context->slave_addr = g_inv_archive_lib.archives[context->demand_archive_index].mb_addr;
        rt_memset(&context->active.read, 0, sizeof(context->active.read));
        context->active.read.points[0] = point;
        context->active.read.point_count = 1U;
        context->active.read.reg_count = point.reg_count;

        /* 只保留现有三相电压和三相电流的连续寄存器合并。 */
        group_last_index = (point_index < 3U) ? 2U : ((point_index < 6U) ? 5U : point_index);
        while((context->active.read.point_count < INV_DATA_PHASE_COMBINE_MAX) &&
              ((uint8_t)(point_index + context->active.read.point_count) <= group_last_index)) {
            uint8_t next_index = point_index + context->active.read.point_count;
            Inv_Data_Point_Config_t next_point;
            Inv_Data_Point_Config_t *previous = &context->active.read.points[context->active.read.point_count - 1U];
            if((context->demand_point_mask & (1UL << next_index)) == 0U) break;
            if((inv_data_get_point(context->demand_archive_index, next_index, &next_point) != RT_TRUE) ||
               (inv_data_point_is_readable(&next_point) != RT_TRUE) ||
               (next_point.function_code != point.function_code) ||
               (next_point.reg_addr != (uint16_t)(previous->reg_addr + previous->reg_count)) ||
               ((context->active.read.reg_count + next_point.reg_count) > MODBUS_READ_REG_MAX)) break;
            context->active.read.points[context->active.read.point_count++] = next_point;
            context->active.read.reg_count += next_point.reg_count;
        }

        context->state = INV_DATA_PORT_WAIT_ON_DEMAND_READ;
        if(modbus_m_read_request(context->slave_addr, point.function_code, point.reg_addr,
                                 context->active.read.reg_count, frame, sizeof(frame), &frame_len) != RT_EOK) {
            inv_data_invalidate_active_point(context);
            inv_data_finish_demand_point(context);
            return;
        }
        written_size = uart_mgmt_write(inv_data_uart_no(context), frame, frame_len);
        if(written_size != frame_len) {
            inv_data_invalidate_active_point(context);
            inv_data_finish_demand_point(context);
            return;
        }
        context->request_tick = rt_tick_get();
        return;
    }
    inv_data_finish_demand(context); /* 位图中只有不支持点时也必须唤醒上层。 */
}

/* 判断当前第一路端口是否至少存在一个有效档案，无档案时透明转发无需等待周期机会。 */
static rt_bool_t inv_forward_port_has_archive(const Inv_Data_Port_Context_t *context)
{
    uint8_t archive_index; /* 当前检查的固定档案槽位下标。 */

    for(archive_index = 0U; archive_index < INVERTER_ARCHIVE_MAX_COUNT; ++archive_index) {
        if((g_inv_archive_lib.valid[archive_index] == INVERTER_ARCHIVE_VALID) &&
           (g_inv_archive_lib.archives[archive_index].port == inv_data_archive_port(context))) {
            return RT_TRUE;
        }
    }
    return RT_FALSE;
}

/* 原子取出最新缓存到在途缓冲，后续新帧只能覆盖待发送缓存。 */
static rt_bool_t inv_forward_queue_take(Inv_Data_Port_Context_t *context)
{
    Inv_Forward_Queue_t *queue = &context->forward_queue; /* 当前RJ45对应的第二路报文队列。 */
    rt_base_t level = rt_hw_interrupt_disable();          /* 防止串口线程同时写入队列。 */

    if(queue->valid != RT_TRUE) {
        rt_hw_interrupt_enable(level);
        return RT_FALSE;
    }
    context->forward_active = queue->pending;
    context->forward_superseded = RT_FALSE;
    queue->valid = RT_FALSE;
    rt_hw_interrupt_enable(level);
    return RT_TRUE;
}

/* 结束当前透明转发事务并恢复此前周期状态，已经出队的报文不自动重试。 */
static void inv_forward_finish(Inv_Data_Port_Context_t *context)
{
    context->state = context->forward_resume_state;
    context->rx_ready = RT_FALSE;
    rt_memset(&context->forward_active, 0, sizeof(context->forward_active));
}

/* 校验第一路回复的CRC、地址和功能码，只把属于当前第二路请求的Modbus帧转回。 */
static rt_bool_t inv_forward_response_matches(const Inv_Forward_Frame_t *request,
                                              const uint8_t *response,
                                              uint16_t response_len)
{
    uint16_t received_crc;   /* 回复末尾携带的Modbus CRC低字节在前数值。 */
    uint16_t calculated_crc; /* 对回复中除CRC外全部字节重新计算的数值。 */

    if((request == RT_NULL) || (response == RT_NULL) ||
       (request->frame_len < 2U) || (response_len < 5U)) {
        return RT_FALSE;
    }
    received_crc = response[response_len - 2U] |
                   ((uint16_t)response[response_len - 1U] << 8U);
    calculated_crc = modbus_m_crc16(response, response_len - 2U);
    if((received_crc != calculated_crc) || (response[0] != request->frame[0])) {
        return RT_FALSE;
    }
    return ((response[1] == request->frame[1]) ||
            (response[1] == (uint8_t)(request->frame[1] | 0x80U))) ? RT_TRUE : RT_FALSE;
}

/* 将第一路收到的原始回复完整转回配对第二路，再释放第一路事务。 */
static void inv_forward_handle_response(Inv_Data_Port_Context_t *context)
{
    uint8_t frame[INV_DATA_RX_FRAME_SIZE]; /* 从第一路单帧邮箱取出的完整回复。 */
    uint16_t frame_len = inv_data_take_rx_frame(context, frame); /* 先释放邮箱再进行第二路发送。 */
    uint16_t secondary_uart_no = g_inv_data_port_configs[context->port_index].secondary_uart_no; /* 回复目标第二路。 */
    rt_size_t written_size; /* 第二路串口实际接收的回复字节数。 */

    /* 地址、功能码或CRC不匹配时丢弃本帧并继续等待，避免把前一事务迟到回复转错。 */
    if(inv_forward_response_matches(&context->forward_active, frame, frame_len) != RT_TRUE) {
        rt_kprintf("%s uart[%d] ignored unmatched frame while forwarding for uart[%d]\n", get_char_time(), inv_data_uart_no(context), secondary_uart_no);
        is_comm_err(context->active_archive_index); //通讯异常
        return;
    }
    /* 最终检查与提交发送互斥；新请求已登记时，即使旧回复刚收到也不转回。 */
    rt_mutex_take(&context->forward_reply_mutex, RT_WAITING_FOREVER);
    if(context->forward_superseded == RT_TRUE) {
        rt_mutex_release(&context->forward_reply_mutex);
        inv_forward_finish(context); /* 丢弃旧回复，但保留最新待发送缓存。 */
        is_comm_err(context->active_archive_index); //通讯异常
        return;
    }
    written_size = uart_mgmt_write(secondary_uart_no, frame, frame_len); /* 已开始发送的回复无法撤回。 */
    rt_mutex_release(&context->forward_reply_mutex);

    if(written_size != frame_len) {
        rt_kprintf("%s uart[%d] forward reply to uart[%d] failed, expected[%d], sent[%d]\n", get_char_time(), inv_data_uart_no(context), secondary_uart_no, frame_len, written_size);
    }
    inv_forward_finish(context);
    is_comm_ok(context->active_archive_index);
}

/* 当前第一路空闲且获得转发机会时，从队列取一帧发送并进入独占等待状态。 */
static rt_bool_t inv_forward_send_next(Inv_Data_Port_Context_t *context)
{
    uint16_t secondary_uart_no = g_inv_data_port_configs[context->port_index].secondary_uart_no; /* 当前配对第二路。 */
    rt_size_t written_size; /* 第一路串口实际接收的发送字节数。 */

    if((secondary_uart_no >= UART_NO_MAXS) || (inv_forward_queue_take(context) != RT_TRUE)) {
        return RT_FALSE;
    }
    context->forward_allowed = RT_FALSE; /* 一次机会只允许取一帧，剩余报文等待下一周期项目。 */
    written_size = uart_mgmt_write(inv_data_uart_no(context), context->forward_active.frame,
                                   context->forward_active.frame_len);
    if(written_size != context->forward_active.frame_len) {
        rt_kprintf("%s uart[%d] forward request from uart[%d] failed, expected[%d], sent[%d]\n", get_char_time(), inv_data_uart_no(context), secondary_uart_no, context->forward_active.frame_len, written_size);
        rt_memset(&context->forward_active, 0, sizeof(context->forward_active)); /* 发送失败也不重新入队。 */
        return RT_TRUE;
    }
    /* Modbus广播地址0没有回复，完整发出后直接结束，不占用第一路等待时间。 */
    if((context->forward_active.frame_len > 0U) && (context->forward_active.frame[0] == 0U)) {
        rt_memset(&context->forward_active, 0, sizeof(context->forward_active));
        return RT_TRUE;
    }
    context->forward_resume_state = context->state; /* READY和DEVICE_IDLE都按原状态恢复。 */
    context->request_tick = rt_tick_get();
    context->state = INV_DATA_PORT_WAIT_FORWARD_RESPONSE;
    return RT_TRUE;
}

/* 解析当前端口收到的响应，成功时更新实时数据，失败时立即进入下一数据点。 */
static void inv_data_handle_response(Inv_Data_Port_Context_t *context)
{
    uint8_t frame[INV_DATA_RX_FRAME_SIZE];       /* 从端口邮箱复制出的响应报文。 */
    uint16_t registers[MODBUS_READ_REG_MAX];     /* 解析成功后保存的寄存器数组。 */
    uint16_t frame_len;                          /* 当前响应报文的有效长度。 */
    uint16_t register_count = 0U;                /* 主机解析接口返回的寄存器数量。 */
    uint8_t exception_code = 0U;                 /* 从站异常响应中的Modbus异常码。 */
    modbus_m_parse_result result;                 /* 当前周期读响应的完整校验结果。 */
    char frame_name[112];                        /* 调试数组打印使用的报文名称缓冲区。 */

    frame_len = inv_data_take_rx_frame(context, frame); /* 取走报文后立即释放端口单帧邮箱。 */
    result = modbus_m_read_response(context->slave_addr,
                                    context->active.read.points[0].function_code,
                                    context->active.read.reg_count,
                                    frame,
                                    frame_len,
                                    registers,
                                    MODBUS_READ_REG_MAX,
                                    &register_count,
                                    &exception_code);
//    rt_snprintf(frame_name, sizeof(frame_name), "uart[%d] archive[%d] data[%s] values[%d] reply[%s]", inv_data_uart_no(context), context->active_archive_index + 1, context->active.read.points[0].name, context->active.read.point_count, modbus_m_parse_result_text(result));
//    show_arr(frame_name, frame, frame_len);

    /* 报文解析成功并且实时数据转换成功时打印本次保存结果。 */
    if((g_inv_archive_lib.valid[context->active_archive_index] == INVERTER_ARCHIVE_VALID) && /* 档案在请求期间被删除时丢弃迟到响应，禁止恢复旧实时值。 */
       (result == MODBUS_M_PARSE_OK) &&
       (register_count == context->active.read.reg_count) &&
       (inv_data_store_active_values(context, registers) == RT_TRUE)) {
//        rt_kprintf("%s uart[%d] archive[%d] saved data[%s], values[%d]\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.read.points[0].name, context->active.read.point_count);
        is_comm_ok(context->active_archive_index);
    }
     /* 收到报文但解析或数据转换失败时，本次请求立即结束，不再继续计算超时。 */
     else {
        rt_snprintf(frame_name, sizeof(frame_name), "uart[%d] archive[%d] data[%s] values[%d] reply[%s]", inv_data_uart_no(context), context->active_archive_index + 1, context->active.read.points[0].name, context->active.read.point_count, modbus_m_parse_result_text(result));
        show_arr(frame_name, frame, frame_len);
        rt_kprintf("%s uart[%d] archive[%d] data[%s] reply rejected: %s, exception[%d]\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.read.points[0].name, modbus_m_parse_result_text(result), exception_code);
        inv_data_invalidate_active_point(context);

//        //通信异常事件发送
//        EventTime event_time;
//        Get_EventTime(&event_time);
//        Send_CommErrEvent_Data(event_time, event_time, context->active_archive_index);
        is_comm_err(context->active_archive_index); //通讯异常
     }

    inv_data_finish_active_point(context);
}

/* 控制事务结束后恢复写请求插入前的周期抄读状态。 */
static void inv_control_finish(Inv_Data_Port_Context_t *context)
{
    context->state = context->resume_state;
}

/* 数值控制可能改变设备设定值，写入结果确定或无法确认时旧缓存不再可信。 */
static void inv_control_invalidate_cached_value(Inv_Data_Port_Context_t *context)
{
    /* 开机、关机没有对应的数值缓存；五类数值控制只清有效标志，不保存下发值。 */
    if(context->active.control.target != RT_NULL) {
        context->active.control.target->valid = 0U;
    }
}

/* 组帧并发送一条控制写请求，返回OK、组帧失败或发送失败。 */
static Inv_Control_Result_t inv_control_send_frame(Inv_Data_Port_Context_t *context,
                                                   uint16_t reg_addr,
                                                   uint16_t reg_count,
                                                   uint8_t function_code,
                                                   const uint16_t *registers,
                                                   const char *name)
{
    uint8_t frame[MODBUS_RTU_ADU_MAX];        /* 06或10功能码写请求报文缓冲区。 */
    uint16_t frame_len = 0U;                  /* 主机协议接口返回的写请求长度。 */
    rt_size_t written_size;                   /* 串口管理接口实际接受的发送字节数。 */
    char frame_name[112];                     /* show_arr打印控制请求时使用的名称。 */

    /* 根据协议库配置的06或10功能码组成下行写请求。 */
    if(modbus_m_write_request(context->slave_addr,
                              function_code,
                              reg_addr,
                              registers,
                              reg_count,
                              frame,
                              sizeof(frame),
                              &frame_len) != RT_EOK) {
        return INV_CONTROL_RESULT_BUILD_FAILED;
    }

    rt_snprintf(frame_name, sizeof(frame_name), "uart[%d] archive[%d] addr[%d] control[%s] request", inv_data_uart_no(context), context->active_archive_index + 1, context->slave_addr, name);
    show_arr(frame_name, frame, frame_len); /* 下发前打印完整报文，便于核对寄存器和值。 */
    written_size = uart_mgmt_write(inv_data_uart_no(context), frame, frame_len); /* 提交到对应物理串口。 */

    /* 请求没有完整写入串口时立即返回发送失败，不启动1秒响应超时。 */
    if(written_size != frame_len) {
        rt_kprintf("%s uart[%d] archive[%d] could not send full control[%s] request, expected[%d], sent[%d]\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, name, frame_len, written_size);
        return INV_CONTROL_RESULT_SEND_FAILED;
    }
    return INV_CONTROL_RESULT_OK;
}

/* 把前置固定使能值按协议格式转换成写寄存器数据。 */
static rt_bool_t inv_control_prereg_to_registers(Inv_Control_Active_t *active)
{
    Inv_Control_Active_t temp; /* 借用主控制转换流程，避免复制数据类型和字节序处理。 */
    const Inv_CtrlDefaultRegBlk_t *block; /* 本次需要下发的那一条前置使能配置。 */

    /* 下标越界时不能取配置，避免读到前置数据表之外的内容。 */
    if((active->prereg == RT_NULL) || (active->prereg_index >= active->prereg_count)) {
        return RT_FALSE;
    }

    block = inv_control_prereg_at(active, active->prereg_index);
    rt_memset(&temp, 0, sizeof(temp));
    temp.request.value = (int32_t)block->write_default_val;
    temp.reg_count = block->reg_cnt;
    temp.data_type = block->data_type;
    temp.byte_order = block->byte_order;
    temp.decimal_places = block->decimal_places;

    if(inv_control_value_to_registers(&temp) == RT_FALSE) {
        return RT_FALSE;
    }
    rt_memcpy(active->prereg_registers, temp.registers, sizeof(active->prereg_registers));
    return RT_TRUE;
}

/* 下发控制前置使能寄存器列表中的下一条前置写；定义在发送入口之后，此处提前声明。 */
static void inv_control_send_prereg(Inv_Data_Port_Context_t *context);

/* 发送实际控制写请求；resume_state在进入控制事务前已经保存。 */
static void inv_control_send_main(Inv_Data_Port_Context_t *context)
{
    Inv_Control_Result_t result; /* 控制值转换、组帧或发送结果。 */

    /* 控制值必须先按照协议数据类型和字节序转换为线上寄存器数据。 */
    if(inv_control_value_to_registers(&context->active.control) == RT_FALSE) {
        inv_control_push_result(&context->active.control.request, INV_CONTROL_RESULT_BUILD_FAILED, 0U);
        rt_kprintf("%s uart[%d] archive[%d] control[%s] value[%d] cannot be converted\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.control.name, context->active.control.request.value);
        inv_control_finish(context);
        return;
    }

    result = inv_control_send_frame(context,
                                    context->active.control.reg_addr,
                                    context->active.control.reg_count,
                                    context->active.control.function_code,
                                    context->active.control.registers,
                                    context->active.control.name);
    if(result != INV_CONTROL_RESULT_OK) {
        inv_control_push_result(&context->active.control.request, result, 0U);
        inv_control_finish(context);
        return;
    }

    context->request_tick = rt_tick_get();
    context->state = INV_DATA_PORT_WAIT_CONTROL_WRITE;
}

/* 从当前端口队列取出一项控制请求，必要时先发前置使能写，再发实际控制写。 */
static void inv_control_send_next_request(Inv_Data_Port_Context_t *context)
{
    Inv_Control_Request_t request;            /* 从当前端口队列取出的最早控制请求。 */
    Inv_Control_Result_t result;              /* 请求配置检查阶段的控制结果。 */

    /* 队列可能在状态判断后被其他线程改变，实际取不到请求时直接返回。 */
    if(inv_control_queue_get(&context->control_queue, &request) == RT_FALSE) {
        return;
    }

    result = inv_control_get_active(&request, &context->active.control); /* 把控制类型转换为当前协议寄存器配置。 */

    /* 档案或协议控制配置无效时生成结果，不占用串口等待状态。 */
    if(result != INV_CONTROL_RESULT_OK) {
        inv_control_push_result(&request, result, 0U);
        rt_kprintf("%s uart[%d] archive[%d] control type[%d] cannot run, result[%d]\n", get_char_time(), inv_data_uart_no(context), request.archive_index + 1, request.type, result);
        return;
    }

    context->active_archive_index = request.archive_index;
    context->slave_addr = g_inv_archive_lib.archives[request.archive_index].mb_addr;

    /* 前置写和实际写共用同一个入口状态，事务结束后恢复原周期状态。 */
    context->resume_state = context->state;

    /* 档案绑定前置库且该控制点配置了使能寄存器时，先下发第一条前置写。 */
    if(context->active.control.prereg_valid == RT_TRUE) {
        inv_control_send_prereg(context);
        return;
    }

    inv_control_send_main(context);
}

/* 下发控制前置使能寄存器列表中的下一条；全部下发完成后进入延时再发实际控制。 */
static void inv_control_send_prereg(Inv_Data_Port_Context_t *context)
{
    Inv_Control_Active_t *active = &context->active.control;
    const Inv_CtrlDefaultRegBlk_t *block; /* 本次需要下发的那一条前置使能配置。 */
    Inv_Control_Result_t result;          /* 前置值转换、组帧或发送结果。 */

    /* 前置下标已经走到末尾时说明全部前置均已成功下发，延时后下发实际控制。 */
    if(active->prereg_index >= active->prereg_count) {
        context->request_tick = rt_tick_get();
        context->state = INV_DATA_PORT_WAIT_CONTROL_DELAY;
        return;
    }

    if(inv_control_prereg_to_registers(active) == RT_FALSE) {
        block = inv_control_prereg_at(active, active->prereg_index);
        inv_control_push_result(&active->request, INV_CONTROL_RESULT_BUILD_FAILED, 0U);
        rt_kprintf("%s uart[%d] archive[%d] control[%s] prereg %d/%d value cannot be converted, addr[%d] cnt[%d] fc[0x%02X] type[%d] order[%d] dec[%d] val[%d]\n",
                   get_char_time(), inv_data_uart_no(context),
                   context->active_archive_index + 1, active->prereg_name,
                   (int)(active->prereg_index + 1U), (int)active->prereg_count,
                   (int)block->reg_addr, (int)block->reg_cnt,
                   (unsigned int)block->write_func_code,
                   (int)block->data_type, (int)block->byte_order,
                   (int)block->decimal_places, (int)block->write_default_val);
        inv_control_finish(context);
        return;
    }

    block = inv_control_prereg_at(active, active->prereg_index);
    result = inv_control_send_frame(context,
                                    block->reg_addr,
                                    block->reg_cnt,
                                    block->write_func_code,
                                    active->prereg_registers,
                                    active->prereg_name);
    if(result != INV_CONTROL_RESULT_OK) {
        inv_control_push_result(&active->request, result, 0U);
        inv_control_finish(context);
        return;
    }

    context->request_tick = rt_tick_get();
    context->state = INV_DATA_PORT_WAIT_CONTROL_PREREG;
}

/* 解析当前控制写响应，生成异步结果并恢复该端口原来的周期状态。 */
static void inv_control_handle_response(Inv_Data_Port_Context_t *context)
{
    uint8_t frame[INV_DATA_RX_FRAME_SIZE]; /* 从邮箱取出的控制写响应。 */
    uint16_t frame_len;                    /* 控制写响应的有效长度。 */
    uint8_t exception_code = 0U;           /* 从站异常响应中的异常码。 */
    modbus_m_parse_result parse_result;     /* 写响应地址、功能码、数据和CRC校验结果。 */
    Inv_Control_Result_t control_result;    /* 转换给上层使用的异步控制结果。 */
    char frame_name[112];                   /* show_arr打印控制响应时使用的名称。 */

    frame_len = inv_data_take_rx_frame(context, frame);
    parse_result = modbus_m_write_response(context->slave_addr,
                                           context->active.control.function_code,
                                           context->active.control.reg_addr,
                                           context->active.control.registers,
                                           context->active.control.reg_count,
                                           frame,
                                           frame_len,
                                           &exception_code);
    rt_snprintf(frame_name, sizeof(frame_name), "uart[%d] archive[%d] control[%s] reply[%s]", inv_data_uart_no(context), context->active_archive_index + 1, context->active.control.name, modbus_m_parse_result_text(parse_result));
    show_arr(frame_name, frame, frame_len); /* 收到报文后统一打印原始内容和解析结果。 */

    /* 完整写响应校验通过时确认控制成功，但不把下发值当作设备实际值保存。 */
    if(parse_result == MODBUS_M_PARSE_OK) {
        control_result = INV_CONTROL_RESULT_OK;
        inv_control_invalidate_cached_value(context);

        is_comm_ok(context->active_archive_index);

        rt_kprintf("%s uart[%d] archive[%d] control[%s] write finished, value[%d]\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.control.name, context->active.control.request.value);
    }
    /* 从站异常响应需要保留异常码，便于上层转换成自己的应答状态。 */
    else if(parse_result == MODBUS_M_PARSE_EXCEPTION) {
        control_result = INV_CONTROL_RESULT_DEVICE_EXCEPTION;
        rt_kprintf("%s uart[%d] archive[%d] control[%s] device exception[%d]\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.control.name, exception_code);

//        //通信异常事件发送
//        EventTime event_time;
//        Get_EventTime(&event_time);
//        Send_CommErrEvent_Data(event_time, event_time, context->active_archive_index);
        is_comm_err(context->active_archive_index); //通讯异常
    }
    /* 已收到但不能匹配本次写请求的报文直接结束，不再继续计算超时。 */
    else {
        control_result = INV_CONTROL_RESULT_RESPONSE_INVALID;
        inv_control_invalidate_cached_value(context); /* 写请求可能已经执行，旧控制值不能继续视为有效。 */
        rt_kprintf("%s uart[%d] archive[%d] control[%s] reply rejected: %s\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.control.name, modbus_m_parse_result_text(parse_result));

//        //通信异常事件发送
//        EventTime event_time;
//        Get_EventTime(&event_time);
//        Send_CommErrEvent_Data(event_time, event_time, context->active_archive_index);
        is_comm_err(context->active_archive_index); //通讯异常
    }

    inv_control_push_result(&context->active.control.request, control_result, exception_code);
    inv_control_finish(context);
}

/* 写请求1秒内没有收到任何报文时生成超时结果，并恢复原周期状态。 */
static void inv_control_handle_timeout(Inv_Data_Port_Context_t *context)
{
    rt_kprintf("%s uart[%d] archive[%d] addr[%d] control[%s] no reply within 1s\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->slave_addr, context->active.control.name);
    inv_control_invalidate_cached_value(context); /* 响应丢失不能证明写入失败，旧控制值不再可信。 */
    inv_control_push_result(&context->active.control.request, INV_CONTROL_RESULT_TIMEOUT, 0U);
    inv_control_finish(context);
}

/* 解析前置使能写响应；成功后再延时下发实际控制，失败直接结束本次控制。 */
static void inv_control_handle_prereg_response(Inv_Data_Port_Context_t *context)
{
    uint8_t frame[INV_DATA_RX_FRAME_SIZE]; /* 从邮箱取出的前置写响应。 */
    uint16_t frame_len;                    /* 前置写响应的有效长度。 */
    uint8_t exception_code = 0U;           /* 从站异常响应中的异常码。 */
    modbus_m_parse_result parse_result;     /* 写响应地址、功能码、数据和CRC校验结果。 */
    Inv_Control_Result_t control_result;    /* 转换给上层使用的异步控制结果。 */
    char frame_name[112];                   /* show_arr打印前置写响应时使用的名称。 */
    Inv_Control_Active_t *active = &context->active.control;
    const Inv_CtrlDefaultRegBlk_t *block = inv_control_prereg_at(active, active->prereg_index); /* 刚下发的前置配置。 */

    frame_len = inv_data_take_rx_frame(context, frame);
    parse_result = modbus_m_write_response(context->slave_addr,
                                           block->write_func_code,
                                           block->reg_addr,
                                           active->prereg_registers,
                                           block->reg_cnt,
                                           frame,
                                           frame_len,
                                           &exception_code);
    rt_snprintf(frame_name, sizeof(frame_name), "uart[%d] archive[%d] control[%s] reply[%s]", inv_data_uart_no(context), context->active_archive_index + 1, active->prereg_name, modbus_m_parse_result_text(parse_result));
    show_arr(frame_name, frame, frame_len);

    /* 前置写正常应答后按剩余条数决定延时：还有前置时等50ms，最后一条后等100ms。 */
    if(parse_result == MODBUS_M_PARSE_OK) {
        uint8_t finished = (uint8_t)(active->prereg_index + 1U); /* 刚下发完成的序号，从1开始。 */
        uint32_t wait_ticks;

        active->prereg_index = finished;
        wait_ticks = (active->prereg_index < active->prereg_count)
                   ? INV_CONTROL_PREREG_GAP_TICKS : INV_CONTROL_PREREG_DELAY_TICKS;
        rt_kprintf("%s uart[%d] archive[%d] prereg[%s] %d/%d write finished, value[%d], wait %dms\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, active->prereg_name, (int)finished, (int)active->prereg_count, block->write_default_val, (int)wait_ticks);
        context->request_tick = rt_tick_get();
        context->state = INV_DATA_PORT_WAIT_CONTROL_DELAY;
        is_comm_ok(context->active_archive_index);
        return;
    }

    /* 前置失败时不再下发实际控制，本次控制按对应失败状态结束。 */
    if(parse_result == MODBUS_M_PARSE_EXCEPTION) {
        control_result = INV_CONTROL_RESULT_DEVICE_EXCEPTION;
        rt_kprintf("%s uart[%d] archive[%d] prereg[%s] %d/%d device exception[%d], control aborted\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.control.prereg_name, (int)(context->active.control.prereg_index + 1U), (int)context->active.control.prereg_count, exception_code);
    }
    else {
        control_result = INV_CONTROL_RESULT_RESPONSE_INVALID;
        rt_kprintf("%s uart[%d] archive[%d] prereg[%s] %d/%d reply rejected: %s, control aborted\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->active.control.prereg_name, (int)(context->active.control.prereg_index + 1U), (int)context->active.control.prereg_count, modbus_m_parse_result_text(parse_result));
    }

    inv_control_push_result(&context->active.control.request, control_result, exception_code);
    inv_control_finish(context);
    is_comm_err(context->active_archive_index); //通讯异常
}

/* 前置写1秒内没有收到响应时按超时结束本次控制，不再下发实际控制。 */
static void inv_control_handle_prereg_timeout(Inv_Data_Port_Context_t *context)
{
    rt_kprintf("%s uart[%d] archive[%d] addr[%d] prereg[%s] %d/%d no reply within 1s, control aborted\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->slave_addr, context->active.control.prereg_name, (int)(context->active.control.prereg_index + 1U), (int)context->active.control.prereg_count);
    inv_control_push_result(&context->active.control.request, INV_CONTROL_RESULT_TIMEOUT, 0U);
    inv_control_finish(context);
}

static void inv_ble_finish(Inv_Data_Port_Context_t *context, rt_err_t result,
                           const uint8_t *response, uint16_t response_len)
{
    rt_base_t level = rt_hw_interrupt_disable();
    context->state = g_inv_ble.resume_state;
    context->rx_ready = RT_FALSE;
    if(g_inv_ble.phase == INV_BLE_ABANDONED) {
        g_inv_ble.phase = INV_BLE_IDLE;
        rt_hw_interrupt_enable(level);
        return;
    }
    if(result == RT_EOK) {
        rt_memcpy(g_inv_ble.frame, response, response_len);
    }
    g_inv_ble.len = response_len;
    g_inv_ble.result = result;
    g_inv_ble.phase = INV_BLE_DONE;
    rt_sem_release(&g_inv_ble.completion);
    rt_hw_interrupt_enable(level);
}

static void inv_ble_try_send(Inv_Data_Port_Context_t *context)
{
    rt_base_t level = rt_hw_interrupt_disable();
    if((g_inv_ble.phase != INV_BLE_QUEUED) || (g_inv_ble.uart_no != inv_data_uart_no(context)) ||
       ((rt_tick_t)(rt_tick_get() - g_inv_ble.queued_tick) >= INV_BLE_QUEUE_TICKS)) {
        rt_hw_interrupt_enable(level);
        return;
    }
    g_inv_ble.phase = INV_BLE_ACTIVE;
    g_inv_ble.resume_state = context->state;
    context->rx_ready = RT_FALSE;
    context->state = INV_DATA_PORT_WAIT_BLE_RESPONSE;
    rt_hw_interrupt_enable(level);

    if(uart_mgmt_write(g_inv_ble.uart_no, g_inv_ble.frame, g_inv_ble.len) != g_inv_ble.len) {
        inv_ble_finish(context, -RT_EIO, RT_NULL, 0U);
        return;
    }
    context->request_tick = rt_tick_get();
}

static void inv_ble_wait_response(Inv_Data_Port_Context_t *context)
{
    uint8_t frame[INV_DATA_RX_FRAME_SIZE];
    uint16_t len;

    if((rt_tick_t)(rt_tick_get() - context->request_tick) >= INV_BLE_REPLY_TICKS) {
        inv_ble_finish(context, -RT_ETIMEOUT, RT_NULL, 0U);
        return;
    }
    if(context->rx_ready != RT_TRUE) {
        return;
    }
    len = inv_data_take_rx_frame(context, frame);
    if((len >= 5U) && (frame[0] == g_inv_ble.frame[0]) &&
       ((frame[1] == g_inv_ble.frame[1]) ||
        (frame[1] == (uint8_t)(g_inv_ble.frame[1] | 0x80U))) &&
       (modbus_m_crc16(frame, len - 2U) == (frame[len - 2U] | ((uint16_t)frame[len - 1U] << 8U)))) {
        inv_ble_finish(context, RT_EOK, frame, len);
    }
}

/* 每次调度只推进一个端口状态机的一步，三个端口之间不会互相等待。 */
static void inv_data_process_port(Inv_Data_Port_Context_t *context, rt_tick_t now)
{
    if(context->state == INV_DATA_PORT_WAIT_BLE_RESPONSE) {
        inv_ble_wait_response(context);
        return;
    }
    /* 等待响应时必须先结束当前线上事务，排队的实时控制不能破坏读写应答对应关系。 */
    if(inv_data_state_waiting_response(context->state) == RT_TRUE) {
        /* 收到完整响应时直接按等待状态解析，状态本身已经包含事务类型。 */
        if(context->rx_ready == RT_TRUE) {
            /* 透明转发回复不参与本机协议解析，直接按原始字节转回对应第二路。 */
            if(context->state == INV_DATA_PORT_WAIT_FORWARD_RESPONSE) {
                inv_forward_handle_response(context);
            }
            /* 等待前置使能写响应时先解析前置写，再决定是否下发实际控制。 */
            else if(context->state == INV_DATA_PORT_WAIT_CONTROL_PREREG) {
                inv_control_handle_prereg_response(context);
            }
            /* 等待控制写响应时按写回显规则解析并生成异步结果。 */
            else if(context->state == INV_DATA_PORT_WAIT_CONTROL_WRITE) {
                inv_control_handle_response(context);
            }
            /* 其余等待状态只可能是普通周期抄读。 */
            else {
                inv_data_handle_response(context);
            }

            return;
        }

        /* 只有没有收到报文并且等待达到1秒时，才结束当前读写事务。 */
        if((rt_tick_t)(now - context->request_tick) >= INV_DATA_RESPONSE_TIMEOUT_TICKS) {
            /* 透明转发超时后不伪造第二路回复，也不自动重试已经出队的报文。 */
            if(context->state == INV_DATA_PORT_WAIT_FORWARD_RESPONSE) {
                rt_kprintf("%s uart[%d] forward request from uart[%d] no reply within 1s\n", get_char_time(), inv_data_uart_no(context), g_inv_data_port_configs[context->port_index].secondary_uart_no);
                inv_forward_finish(context);
            }
            /* 前置写无报文时不再下发实际控制，本次控制直接按超时结束。 */
            else if(context->state == INV_DATA_PORT_WAIT_CONTROL_PREREG) {
                inv_control_handle_prereg_timeout(context);
            }
            /* 控制写无报文时生成超时结果并使旧控制缓存失效。 */
            else if(context->state == INV_DATA_PORT_WAIT_CONTROL_WRITE) {
                inv_control_handle_timeout(context);
            }
            /* 普通周期读超时时使当前数据失效并继续后续数据点。 */
            else {
                rt_kprintf("%s uart[%d] archive[%d] addr[%d] data[%s] no reply within 1s\n", get_char_time(), inv_data_uart_no(context), context->active_archive_index + 1, context->slave_addr, context->active.read.points[0].name);
                inv_data_invalidate_active_point(context);
                inv_data_finish_active_point(context);
            }

//            //通信异常事件发送
//            EventTime event_time;
//            Get_EventTime(&event_time);
//            Send_CommErrEvent_Data(event_time, event_time, context->active_archive_index);
            is_comm_err(context->active_archive_index); //通讯异常
        }
        return;
    }

    /* 前置写成功后的间隔延时到期：还有前置则继续下发前置，否则下发实际控制写入。 */
    if(context->state == INV_DATA_PORT_WAIT_CONTROL_DELAY) {
        const Inv_Control_Active_t *active = &context->active.control;
        uint32_t wait_ticks = (active->prereg_index < active->prereg_count)
                            ? INV_CONTROL_PREREG_GAP_TICKS : INV_CONTROL_PREREG_DELAY_TICKS;

        if((rt_tick_t)(now - context->request_tick) >= wait_ticks) {
            if(active->prereg_index < active->prereg_count) {
                inv_control_send_prereg(context);
            }
            else {
                inv_control_send_main(context);
            }
        }
        return;
    }

    /* 识别状态机持有本端口线路时只允许在途事务收尾，禁止发起抄读、控制、转发或透传。 */
    if(context->scan_active == RT_TRUE) {
        return;
    }

    /* 当前端口没有线上事务时优先执行控制，避免10秒设备空闲延迟实时命令。 */
    if(inv_control_queue_has_request(&context->control_queue) == RT_TRUE) {
        inv_control_send_next_request(context);
        return;
    }

    /* 645实时读取全天允许，仍优先于周期抄读和第二路转发。 */
    if(context->demand_pending == RT_TRUE) {
        inv_data_send_demand_request(context);
        return;
    }

    /* 任一档案到期时先恢复周期检查，避免连续透传使到期设备长期得不到抄读。 */
    if((ctu_cfg.poll_interval_seconds != 0U) &&
       (context->state == INV_DATA_PORT_DEVICE_IDLE) &&
       (inv_data_port_has_due_archive(context, now) == RT_TRUE)) {
        context->state = INV_DATA_PORT_READY;
        context->forward_allowed = RT_FALSE; /* 空闲期未使用的旧机会不能抢在新一轮周期首项之前。 */
        return;
    }

    /* 周期项目完成后最多转发一帧；周期关闭、无档案或设备空闲时可使用空闲线路。 */
    if((context->forward_allowed == RT_TRUE) ||
       (ctu_cfg.poll_interval_seconds == 0U) ||
       (context->state == INV_DATA_PORT_DEVICE_IDLE) ||
       (inv_forward_port_has_archive(context) != RT_TRUE)) {
        if(inv_forward_send_next(context) == RT_TRUE) {
            return;
        }
    }


    /* Diagnostic traffic uses only opportunities left by the existing scheduler. */
    if((ctu_cfg.poll_interval_seconds != 0U) && (context->state == INV_DATA_PORT_READY)) {
        inv_data_send_next_request(context);
    }
    if((context->state == INV_DATA_PORT_READY) || (context->state == INV_DATA_PORT_DEVICE_IDLE)) {
        inv_ble_try_send(context);
    }
}

/* 初始化实时数据及三个端口状态机，端口映射与自动识别阶段保持一致。 */
void Inv_Data_Init(void)
{
    rt_err_t semaphore_result; /* 静态控制结果信号量的初始化返回值。 */
    static const char *demand_sem_names[INV_DATA_PORT_COUNT] = {"rd_rt0", "rd_rt1", "rd_rt2"};
    static const char *forward_mutex_names[INV_DATA_PORT_COUNT] = {"fw_rp0", "fw_rp1", "fw_rp2"};

    g_inv_data_initialized = RT_FALSE;
    rt_memset(g_inv_data, 0, sizeof(g_inv_data)); /* 上电时全部实时数据默认为无效。 */
    for(uint8_t archive_index = 0U;
        archive_index < INVERTER_ARCHIVE_MAX_COUNT;
        ++archive_index) {
        g_inv_data[archive_index].run_state = INV_RUN_STATE_UNKNOWN;
    }
    rt_memset(g_inv_data_ports, 0, sizeof(g_inv_data_ports)); /* 清除三个端口的游标、队列和接收邮箱。 */
    rt_memset(g_inv_control_results, 0, sizeof(g_inv_control_results)); /* 清除尚未被上层读取的旧结果。 */
    g_inv_control_result_read_index = 0U;
    g_inv_control_result_write_index = 0U;
    g_inv_control_result_count = 0U;

    /* 首次初始化时创建静态结果信号量，初始计数为0表示没有完成结果。 */
    if(g_inv_control_result_sem_initialized != RT_TRUE) {
        semaphore_result = rt_sem_init(&g_inv_control_result_sem, "ctrl_res", 0U, RT_IPC_FLAG_FIFO);
        /* 信号量创建失败时保持模块未初始化，禁止外部提交控制。 */
        if(semaphore_result != RT_EOK) {
            rt_kprintf("%s control result semaphore init failed, result[%d]\n", get_char_time(), semaphore_result);
            return;
        }
        g_inv_control_result_sem_initialized = RT_TRUE;
    }
    /* 重复初始化实时数据时清空旧信号，保证信号量计数与已清空的结果队列一致。 */
    else {
        /* 反复尝试非阻塞取信号，直到已有控制结果信号全部清空。 */
        while(rt_sem_trytake(&g_inv_control_result_sem) == RT_EOK) {
            /* 循环取走全部旧信号，直到信号量计数归零。 */
        }
    }

    g_inv_data_ports[0].port_index = 0U;
    g_inv_data_ports[1].port_index = 1U;
    g_inv_data_ports[2].port_index = 2U;
    for(uint8_t port_index = 0U; port_index < INV_DATA_PORT_COUNT; ++port_index) {
        if(rt_mutex_init(&g_inv_data_ports[port_index].forward_reply_mutex,
                          forward_mutex_names[port_index], RT_IPC_FLAG_PRIO) != RT_EOK) {
            rt_kprintf("%s forward reply mutex[%d] init failed\n", get_char_time(), port_index);
            return;
        }
        if(rt_sem_init(&g_inv_data_ports[port_index].demand_sem, demand_sem_names[port_index],
                       0U, RT_IPC_FLAG_FIFO) != RT_EOK) {
            rt_kprintf("%s realtime read semaphore[%d] init failed\n", get_char_time(), port_index);
            return;
        }
        g_inv_data_ports[port_index].demand_sem_initialized = RT_TRUE;
    }
    if(rt_sem_init(&g_inv_ble.completion, "ble_rtu", 0U, RT_IPC_FLAG_FIFO) != RT_EOK) {
        return;
    }
    g_inv_data_initialized = RT_TRUE;
}

/* 清除指定档案槽位的全部实时数据，并把运行状态恢复为未知。 */
void Inv_Data_Clear_Archive(uint8_t archive_index)
{
    rt_base_t level; /* 清除共享实时数据前保存的中断级别。 */
    uint8_t port_index; /* 当前检查是否正在计时被删除档案的端口下标。 */

    if(archive_index >= INVERTER_ARCHIVE_MAX_COUNT) /* 公共接口拒绝越界槽位，避免破坏相邻运行内存。 */
    {
        return;
    }

    level = rt_hw_interrupt_disable(); /* 防止周期线程或接收回调观察到只清除一部分的实时数据。 */
    rt_memset(&g_inv_data[archive_index], 0, sizeof(g_inv_data[archive_index])); /* 数据、参数、控制及日发电量统一恢复无效。 */
    g_inv_data[archive_index].run_state = INV_RUN_STATE_UNKNOWN; /* 全零对应关机，因此必须显式恢复未知状态。 */
    for(port_index = 0U; port_index < INV_DATA_PORT_COUNT; ++port_index) {
        g_inv_data_ports[port_index].archive_poll_valid[archive_index] = RT_FALSE;
        g_inv_data_ports[port_index].archive_poll_start_tick[archive_index] = 0U;
        if((g_inv_data_ports[port_index].archive_poll_started == RT_TRUE) &&
           (g_inv_data_ports[port_index].archive_poll_index == archive_index)) { /* 删除正在抄读的档案时不能保留它的旧周期起点。 */
            g_inv_data_ports[port_index].archive_poll_started = RT_FALSE;
        }
    }
    rt_hw_interrupt_enable(level);
}

/* 按物理串口开放抄读归属，仅统一调度线程调用，不重置已采集数据和端口事务。 */
void Inv_Data_Enable_Port(uint16_t uart_no)
{
    uint8_t index; /* 当前检查的端口配置下标。 */

    for(index = 0U; index < INV_DATA_PORT_COUNT; ++index) {
        if(g_inv_data_port_configs[index].uart_no == uart_no) { /* 只开放指定物理端口，其他端口可继续识别。 */
            if(g_inv_data_ports[index].poll_enabled == RT_TRUE) { /* 已交接端口不重复打印，且保留原有抄读游标。 */
                return;
            }
            g_inv_data_ports[index].poll_enabled = RT_TRUE;
            rt_kprintf("%s uart[%d] periodic scheduler enabled\n", get_char_time(), uart_no); /* 表示已交接，实际发送仍取决于有效档案和周期开关。 */
            return;
        }
    }
}

/* 记录第一路线路归属：识别态（就绪、等待、空闲）由识别状态机独占，休眠交接后才放开抄读侧。 */
void Inv_Data_Set_Scan_Active(uint16_t uart_no, rt_bool_t active)
{
    uint8_t index; /* 当前检查的端口配置下标。 */

    /* 遍历端口配置表，把标志写到串口号匹配的端口上下文。 */
    for(index = 0U; index < INV_DATA_PORT_COUNT; ++index) {
        if(g_inv_data_port_configs[index].uart_no == uart_no) {
            g_inv_data_ports[index].scan_active = active;
            return;
        }
    }
}

/* 非阻塞推进一次抄读调度，统一线程可在两次调用之间继续处理其他端口识别。 */
void Inv_Data_Poll_Step(rt_tick_t now)
{
    static rt_tick_t time_check_tick; /* 上一次检查RTC的tick，仅由统一调度线程维护。 */
    uint8_t index; /* 本轮正在推进的抄读端口下标。 */

    if(g_inv_data_initialized != RT_TRUE) { /* 初始化失败时禁止使用未就绪的事务和控制队列。 */
        return;
    }
    if((time_check_tick == 0U) ||
       ((rt_tick_t)(now - time_check_tick) >= INV_DATA_TIME_CHECK_TICKS)) { /* 首次立即检查，后续每秒维护运行状态。 */
        time_check_tick = now;
        inv_data_update_run_states(now);
    }
    for(index = 0U; index < INV_DATA_PORT_COUNT; ++index) {
        if(g_inv_data_ports[index].poll_enabled == RT_TRUE) { /* 尚未结束识别的端口不能发送周期读、控制或回读。 */
            inv_data_process_port(&g_inv_data_ports[index], now);
        }
    }
}

/* 保留纯抄读入口；识别与抄读并行时使用统一线程调用单步接口，不进入此无限循环。 */
void Inv_Data_Poll_Loop(void)
{
    uint8_t index; /* 纯抄读模式需要开放的端口下标。 */

    Inv_Data_Init();
    for(index = 0U; index < INV_DATA_PORT_COUNT; ++index) {
        Inv_Data_Enable_Port(g_inv_data_port_configs[index].uart_no);
    }
    while(1) {
        Inv_Data_Poll_Step(rt_tick_get());
        rt_thread_mdelay(INV_DATA_POLL_TICKS);
    }
}

/* 串口管理层提交周期读取或控制写响应，每个端口使用自己的单帧接收邮箱。 */
rt_err_t Inv_Data_Rx_Frame(uint16_t uart_no, const uint8_t *frame, uint16_t frame_len)
{
    Inv_Data_Port_Context_t *context = RT_NULL; /* 与接收串口对应的端口状态机。 */
    rt_base_t level;                            /* 写单帧邮箱前保存的中断级别。 */
    uint8_t index;                              /* 三个端口配置的查找下标。 */

    /* 报文指针为空、长度为0或超过接收邮箱容量时拒绝接收。 */
    if((frame == RT_NULL) || (frame_len == 0U) || (frame_len > INV_DATA_RX_FRAME_SIZE)) {
        return -RT_EINVAL;
    }

    /* 按串口编号查找对应的下行读写端口上下文。 */
    for(index = 0U; index < INV_DATA_PORT_COUNT; ++index) {
        /* 串口编号匹配时保存对应上下文并结束查找。 */
        if(inv_data_uart_no(&g_inv_data_ports[index]) == uart_no) {
            context = &g_inv_data_ports[index];
            break;
        }
    }

    /* 非下行管理串口或当前端口没有等待读写响应时不接收报文。 */
    if((context == RT_NULL) || (inv_data_state_waiting_response(context->state) != RT_TRUE)) {
        return -RT_EBUSY;
    }

    level = rt_hw_interrupt_disable(); /* 防止周期线程同时取走正在写入的报文。 */

    /* 上一帧尚未处理时禁止覆盖该端口的单帧邮箱。 */
    if(context->rx_ready == RT_TRUE) {
        rt_hw_interrupt_enable(level);
        return -RT_EBUSY;
    }

    rt_memcpy(context->rx_frame, frame, frame_len); /* 完整复制后再置rx_ready，避免读取半帧。 */
    context->rx_frame_len = frame_len;
    context->rx_ready = RT_TRUE;
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

/* 异步提交一项逆变器控制请求，同一物理端口按照提交顺序依次执行。 */
rt_err_t Inv_Control_Submit(const Inv_Control_Request_t *request)
{
    Inv_Data_Port_Context_t *context; /* 目标档案所在线路的独立端口状态机。 */
    rt_base_t level;                  /* 写控制请求队列前保存的中断级别。 */

    /* 周期线程尚未初始化、请求为空或参数越界时不能进入控制队列。 */
    if(g_inv_data_initialized != RT_TRUE) {
        return -RT_EBUSY;
    }

    /* 请求地址、档案下标和控制类型必须全部位于公开接口允许范围。 */
    if((request == RT_NULL) || (request->archive_index >= INVERTER_ARCHIVE_MAX_COUNT) ||
       (request->type < INV_CONTROL_POWER_ON) || (request->type >= INV_CONTROL_TYPE_MAX)) {
        return -RT_EINVAL;
    }

    context = inv_control_find_port_context(request->archive_index); /* 按档案端口把请求路由到对应串口队列。 */

    /* 无效档案或无法映射到三个下行端口时拒绝提交。 */
    if(context == RT_NULL) {
        return -RT_EINVAL;
    }

    level = rt_hw_interrupt_disable(); /* 防止提交线程同时修改队列计数和读写下标。 */

    if(context->poll_enabled != RT_TRUE) { /* 识别占用目标端口时拒绝控制，避免控制报文干扰识别应答。 */
        rt_hw_interrupt_enable(level);
        return -RT_EBUSY;
    }


    /* 每个端口最多暂存4项控制请求，队列满时由调用方稍后重试。 */
    if(context->control_queue.count >= INV_CONTROL_QUEUE_SIZE) {
        rt_hw_interrupt_enable(level);
        return -RT_EFULL;
    }

    context->control_queue.requests[context->control_queue.write_index] = *request;
    context->control_queue.write_index = (context->control_queue.write_index + 1U) % INV_CONTROL_QUEUE_SIZE;
    ++context->control_queue.count;
    rt_hw_interrupt_enable(level);
    rt_kprintf("%s archive[%d] control type[%d] request[%d] queued on uart[%d]\n", get_char_time(), request->archive_index + 1, request->type, request->request_id, inv_data_uart_no(context));
    return RT_EOK;
}

/* 等待结果信号量并取出最早生成的一项控制结果。 */
rt_err_t Inv_Control_Get_Result(Inv_Control_Result_Info_t *result, int32_t timeout)
{
    rt_base_t level;      /* 读取公共结果队列前保存的中断级别。 */
    rt_err_t wait_result; /* 等待结果信号量得到的RT-Thread返回码。 */

    /* 输出指针为空或等待时间小于永久等待值时，参数无效。 */
    if(result == RT_NULL) {
        return -RT_EINVAL;
    }

    /* RT_WAITING_FOREVER为允许的最小特殊值，更小的负数没有定义。 */
    if(timeout < RT_WAITING_FOREVER) {
        return -RT_EINVAL;
    }

    /* 结果信号量尚未初始化时不能进入阻塞等待。 */
    if(g_inv_control_result_sem_initialized != RT_TRUE) {
        return -RT_EBUSY;
    }

    /* 先等待结果信号，超时或线程等待被中断时直接返回RT-Thread错误码。 */
    wait_result = rt_sem_take(&g_inv_control_result_sem, timeout); /* 没有结果时按调用方超时时间阻塞。 */
    if(wait_result != RT_EOK) {
        return wait_result;
    }

    level = rt_hw_interrupt_disable(); /* 保证结果内容、读下标和计数同步取出。 */

    /* 正常情况下取得信号后队列必然有结果，队列为空仅可能由重复初始化引起。 */
    if(g_inv_control_result_count == 0U) {
        rt_hw_interrupt_enable(level);
        return -RT_EEMPTY;
    }

    *result = g_inv_control_results[g_inv_control_result_read_index];
    g_inv_control_result_read_index = (g_inv_control_result_read_index + 1U) % INV_CONTROL_RESULT_QUEUE_SIZE;
    --g_inv_control_result_count;
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

/* 第二路登记完整新请求：覆盖旧待发送帧，并取消旧在途请求的回复转发资格。 */
rt_err_t Inv_Forward_Submit(uint16_t secondary_uart_no, const uint8_t *frame, uint16_t frame_len)
{
    Inv_Data_Port_Context_t *context = RT_NULL; /* 与第二路串口配对的第一路端口上下文。 */
    Inv_Forward_Queue_t *queue;                /* 目标RJ45的独立环形队列。 */
    rt_base_t level;                           /* 写队列期间保存的中断状态。 */
    uint8_t index;                             /* 三个第一路端口配置的查找下标。 */

    if((g_inv_data_initialized != RT_TRUE) || (frame == RT_NULL) ||
       (frame_len == 0U) || (frame_len > INV_DATA_RX_FRAME_SIZE)) {
        return -RT_EINVAL;
    }
    for(index = 0U; index < INV_DATA_PORT_COUNT; ++index) {
        if(g_inv_data_port_configs[index].secondary_uart_no == secondary_uart_no) {
            context = &g_inv_data_ports[index];
            break;
        }
    }
    if(context == RT_NULL) {
        return -RT_EINVAL;
    }
    queue = &context->forward_queue;
    rt_mutex_take(&context->forward_reply_mutex, RT_WAITING_FOREVER);
    level = rt_hw_interrupt_disable(); /* 与调度线程取缓存互斥，不修改正在等待回复的原请求内容。 */
    queue->pending.frame_len = frame_len;
    rt_memcpy(queue->pending.frame, frame, frame_len);
    queue->valid = RT_TRUE;
    if(context->forward_active.frame_len != 0U) {
        context->forward_superseded = RT_TRUE;
    }
    rt_hw_interrupt_enable(level);
    rt_mutex_release(&context->forward_reply_mutex);
    return RT_EOK;
}

/* 按第一路串口查找转发上下文，供自动识别调度与周期调度共享同一事务状态。 */
static Inv_Data_Port_Context_t *inv_forward_find_primary(uint16_t primary_uart_no)
{
    uint8_t index; /* 当前检查的第一路端口配置下标。 */

    for(index = 0U; index < INV_DATA_PORT_COUNT; ++index) {
        if(g_inv_data_port_configs[index].uart_no == primary_uart_no) {
            return &g_inv_data_ports[index];
        }
    }
    return RT_NULL;
}

/* 自动识别的一项请求完成后发放一次转发机会，独立RS485端口没有队列但无需特殊处理。 */
void Inv_Forward_Allow(uint16_t primary_uart_no)
{
    Inv_Data_Port_Context_t *context = inv_forward_find_primary(primary_uart_no); /* 对应第一路上下文。 */

    if(context != RT_NULL) {
        context->forward_allowed = RT_TRUE;
    }
}

/* 自动识别准备发送下一项时收回旧机会，防止识别等待期间到达的报文抢占线上事务。 */
void Inv_Forward_Consume_Allowance(uint16_t primary_uart_no)
{
    Inv_Data_Port_Context_t *context = inv_forward_find_primary(primary_uart_no); /* 对应第一路上下文。 */

    if(context != RT_NULL) {
        context->forward_allowed = RT_FALSE;
    }
}

/* 自动识别请求之间推进一次透明转发；返回RT_TRUE表示本轮由转发占用，识别不得发送。 */
rt_bool_t Inv_Forward_Scan_Step(uint16_t primary_uart_no, rt_tick_t now)
{
    Inv_Data_Port_Context_t *context = inv_forward_find_primary(primary_uart_no); /* 对应第一路上下文。 */

    if((context == RT_NULL) || (g_inv_data_initialized != RT_TRUE)) {
        return RT_FALSE;
    }
    if(context->state == INV_DATA_PORT_WAIT_FORWARD_RESPONSE) {
        if(context->rx_ready == RT_TRUE) {
            inv_forward_handle_response(context);
        }
        else if((rt_tick_t)(now - context->request_tick) >= INV_DATA_RESPONSE_TIMEOUT_TICKS) {
            rt_kprintf("%s uart[%d] scan-gap forward from uart[%d] no reply within 1s\n", get_char_time(), primary_uart_no, g_inv_data_port_configs[context->port_index].secondary_uart_no);
            inv_forward_finish(context);
        }
        return RT_TRUE;
    }
    if((context->forward_allowed == RT_TRUE) && (inv_forward_send_next(context) == RT_TRUE)) {
        return RT_TRUE;
    }
    return RT_FALSE;
}

/* 由自动识别在识别事务结束点和空闲期调用：只推进蓝牙透传与第二路转发，不触发抄读或控制。 */
rt_bool_t Inv_Data_Cycle_Gap_Step(uint16_t primary_uart_no, rt_tick_t now)
{
    Inv_Data_Port_Context_t *context = inv_forward_find_primary(primary_uart_no); /* 对应第一路上下文。 */
    rt_bool_t busy = RT_FALSE; /* RT_TRUE表示本轮线上事务被透传或转发占用。 */

    RT_UNUSED(now);

    if((context == RT_NULL) || (g_inv_data_initialized != RT_TRUE)) {
        return RT_FALSE;
    }

    /* 蓝牙透传占用本端口时只推进其收发，识别不得插入自己的请求。 */
    if(context->state == INV_DATA_PORT_WAIT_BLE_RESPONSE) {
        inv_ble_wait_response(context);
        return RT_TRUE;
    }
    /* 第二路转发正在等待回复时先结束该事务，识别同样需要等待。 */
    if(context->state == INV_DATA_PORT_WAIT_FORWARD_RESPONSE) {
        if(context->rx_ready == RT_TRUE) {
            inv_forward_handle_response(context);
        }
        else if((rt_tick_t)(rt_tick_get() - context->request_tick) >= INV_DATA_RESPONSE_TIMEOUT_TICKS) {
            rt_kprintf("%s uart[%d] gap forward from uart[%d] no reply within 1s\n", get_char_time(), primary_uart_no, g_inv_data_port_configs[context->port_index].secondary_uart_no);
            inv_forward_finish(context);
        }
        return RT_TRUE;
    }
    /* 端口不在任何抄读或控制事务中时，优先插入一帧蓝牙透传。 */
    if(inv_data_state_waiting_response(context->state) != RT_TRUE) {
        inv_ble_try_send(context);
        busy = (context->state == INV_DATA_PORT_WAIT_BLE_RESPONSE) ? RT_TRUE : RT_FALSE;
        /* 蓝牙没有可利用请求或已被拒绝时，继续给第二路一帧转发机会。 */
        if((busy != RT_TRUE) &&
           ((context->forward_allowed == RT_TRUE) || (inv_forward_port_has_archive(context) != RT_TRUE))) {
            if(inv_forward_send_next(context) == RT_TRUE) {
                busy = RT_TRUE;
            }
        }
    }
    return busy;
}

/* 在临界区内分配唯一请求流水号，发生uint32_t回绕时跳过保留值0。 */
uint32_t Inv_Control_Allocate_Request_Id(void)
{
    rt_base_t level;   /* 更新跨线程流水号前保存的中断级别。 */
    uint32_t request_id; /* 本次分配给调用方的非零请求流水号。 */

    level = rt_hw_interrupt_disable(); /* 防止多个控制来源取得相同流水号。 */
    ++g_inv_control_request_id;
    if(g_inv_control_request_id == 0U) /* 回绕后的0不作为有效流水号使用。 */
    {
        ++g_inv_control_request_id;
    }
    request_id = g_inv_control_request_id;
    rt_hw_interrupt_enable(level);
    return request_id;
}


/* 按流水号等待控制结果，查找过程中保留队列内其他调用方的结果及原有先后顺序。 */
rt_err_t Inv_Control_Get_Result_By_Id(uint32_t request_id, Inv_Control_Result_Info_t *result, int32_t timeout)
{
    rt_tick_t start_tick = rt_tick_get(); /* 有限等待时用于计算已经消耗的总等待tick。 */

    if((request_id == 0U) || (result == RT_NULL) || (timeout < RT_WAITING_FOREVER)) /* 流水号、输出指针和等待参数必须有效。 */
    {
        return -RT_EINVAL;
    }
    if(g_inv_control_result_sem_initialized != RT_TRUE) /* 结果信号量尚未初始化时不能阻塞等待。 */
    {
        return -RT_EBUSY;
    }

    while(1)
    {
        int32_t wait_ticks = timeout; /* 本轮等待结果信号量允许使用的剩余tick。 */
        rt_err_t wait_result;         /* 本轮等待结果信号量的RT-Thread返回码。 */
        rt_base_t level;              /* 搜索及移动公共结果队列前保存的中断级别。 */
        uint8_t logical_index;        /* 从结果队列读位置开始计算的逻辑下标。 */
        uint8_t found_index = INV_CONTROL_RESULT_QUEUE_SIZE; /* 匹配结果的逻辑下标，初值表示未找到。 */

        if(timeout > 0) /* 大于0的有限等待需要扣除前几轮搜索消耗的时间，0保留为非阻塞查询。 */
        {
            rt_tick_t elapsed = rt_tick_get() - start_tick; /* RT-Thread无符号tick差支持正常回绕。 */
            if(elapsed >= (rt_tick_t)timeout) /* 总等待时间达到上限后不再继续搜索。 */
            {
                return -RT_ETIMEOUT;
            }
            wait_ticks = (int32_t)((rt_tick_t)timeout - elapsed);
        }

        wait_result = rt_sem_take(&g_inv_control_result_sem, wait_ticks); /* 每个队列结果对应一个信号量计数。 */
        if(wait_result != RT_EOK)
        {
            return wait_result;
        }

        level = rt_hw_interrupt_disable(); /* 保证搜索和删除指定结果期间队列不会变化。 */
        for(logical_index = 0U; logical_index < g_inv_control_result_count; ++logical_index)
        {
            uint8_t physical_index = (g_inv_control_result_read_index + logical_index) % INV_CONTROL_RESULT_QUEUE_SIZE; /* 将逻辑位置转换为环形数组下标。 */
            if(g_inv_control_results[physical_index].request.request_id == request_id) /* 只取当前调用方等待的结果。 */
            {
                found_index = logical_index;
                *result = g_inv_control_results[physical_index];
                break;
            }
        }

        if(found_index < g_inv_control_result_count) /* 找到结果后将后续元素前移一位以保持其他结果顺序。 */
        {
            for(logical_index = found_index; (uint8_t)(logical_index + 1U) < g_inv_control_result_count; ++logical_index)
            {
                uint8_t destination = (g_inv_control_result_read_index + logical_index) % INV_CONTROL_RESULT_QUEUE_SIZE; /* 当前需要填补的环形位置。 */
                uint8_t source = (g_inv_control_result_read_index + logical_index + 1U) % INV_CONTROL_RESULT_QUEUE_SIZE; /* 后一项结果的环形位置。 */
                g_inv_control_results[destination] = g_inv_control_results[source];
            }
            g_inv_control_result_write_index = (g_inv_control_result_write_index + INV_CONTROL_RESULT_QUEUE_SIZE - 1U) % INV_CONTROL_RESULT_QUEUE_SIZE; /* 写位置随队尾前移一格。 */
            --g_inv_control_result_count;
            rt_hw_interrupt_enable(level);
            return RT_EOK;
        }
        rt_hw_interrupt_enable(level);

        rt_sem_release(&g_inv_control_result_sem); /* 本次取得的是其他请求的信号，归还计数供对应调用方消费。 */
        if(timeout == 0) /* 非阻塞查询没有匹配结果时立即返回。 */
        {
            return -RT_ETIMEOUT;
        }
        rt_thread_mdelay(1U); /* 避免其他结果长期存在时当前线程持续空转占用CPU。 */
    }
}

void Inv_Data_Invalidate(uint8_t archive_index, uint32_t point_mask)
{
    uint8_t point_index;

    if(archive_index >= INVERTER_ARCHIVE_MAX_COUNT) return;
    for(point_index = 0U; point_index < INV_DATA_POINT_COUNT; ++point_index) {
        Inv_Data_Point_Config_t point;
        if((point_mask & (1UL << point_index)) != 0U) {
            rt_memset(&point, 0, sizeof(point));
            if(inv_data_get_point(archive_index, point_index, &point) == RT_TRUE) {
                inv_data_invalidate_point(&point);
            }
        }
    }
}

/* 同步等待一台逆变器的指定数据点完成实时Modbus读取。 */
rt_err_t Inv_Data_Refresh(uint8_t archive_index, uint32_t point_mask, int32_t timeout)
{
    Inv_Data_Port_Context_t *context;
    rt_base_t level;
    rt_err_t result;

    if((g_inv_data_initialized != RT_TRUE) || (archive_index >= INVERTER_ARCHIVE_MAX_COUNT) ||
       (point_mask == 0U) || ((point_mask >> INV_DATA_POINT_COUNT) != 0U) ||
       (timeout < RT_WAITING_FOREVER)) {
        return -RT_EINVAL;
    }
    Inv_Data_Invalidate(archive_index, point_mask); /* 任何失败路径都不能退回上次缓存。 */
    context = inv_control_find_port_context(archive_index);
    if((context == RT_NULL) || (context->poll_enabled != RT_TRUE) ||
       (context->demand_sem_initialized != RT_TRUE)) {
        return -RT_EBUSY;
    }

    while(rt_sem_trytake(&context->demand_sem) == RT_EOK) {
        /* 清理上次超时后迟到的完成信号。 */
    }
    level = rt_hw_interrupt_disable();
    if(context->demand_pending == RT_TRUE) {
        rt_hw_interrupt_enable(level);
        return -RT_EBUSY;
    }
    context->demand_archive_index = archive_index;
    context->demand_point_mask = point_mask;
    context->demand_cancelled = RT_FALSE;
    context->demand_pending = RT_TRUE;
    rt_hw_interrupt_enable(level);

    result = rt_sem_take(&context->demand_sem, timeout);
    if(result != RT_EOK) {
        context->demand_cancelled = RT_TRUE; /* 已发出的请求仍收尾，但不再发送后续点。 */
    }
    return result;
}

/* 按档案槽位获取实时数据，无效档案或越界时返回RT_NULL。 */
Inv_Data_t *Inv_Data_Get(uint8_t archive_index)
{
    /* 只有下标有效并且对应档案当前有效时才返回实时数据地址。 */
    if((archive_index >= INVERTER_ARCHIVE_MAX_COUNT) ||
       (g_inv_archive_lib.valid[archive_index] != INVERTER_ARCHIVE_VALID)) {
        return RT_NULL;
    }

    return &g_inv_data[archive_index];
}

time_t last_check_time = 0;
int    last_check_mday = -1;
uint8_t comm_err_act[INVERTER_ARCHIVE_MAX_COUNT] = {0};

void comm_err_monitor_thread_entry(void *param)
{
    while (1)
    {
        time_t now = time(RT_NULL);
        if (now == (time_t)-1 || now == 0)
        {
            /* RTC未就绪 */
            rt_thread_mdelay(1000);
            continue;
        }

        struct tm tm_now;
        localtime_r(&now, &tm_now);

        /* 跨天重置 */
        if (last_check_mday != -1 && last_check_mday != tm_now.tm_mday)
        {
            last_check_time = 0;
            memset(comm_err_cnt, 0, sizeof(comm_err_cnt));

            rt_kprintf("[CommMon] Day changed, counter reset\n");
        }
        last_check_mday = tm_now.tm_mday;

        /* 时间窗口判断 */
        uint32_t cur_sec = (uint32_t)(tm_now.tm_hour * 3600UL + tm_now.tm_min * 60UL + tm_now.tm_sec);
        if (cur_sec < ctu_cfg.comm_err_start_seconds || cur_sec > ctu_cfg.comm_err_end_seconds)
        {
            /* 不在监测窗口 */
            rt_thread_mdelay(1000);
            continue;
        }

        /* 间隔判断 */
        if (last_check_time != 0)
        {
            /* 时间回退保护（如RTC被重新设置） */
            if (now < last_check_time)
            {
                rt_kprintf("[CommMon] Time rollback detected, reset\n");
                last_check_time = 0;
            }
            else
            {
                uint32_t diff_sec = (uint32_t)(now - last_check_time);
                if (diff_sec < ctu_cfg.comm_err_interval_minutes * 60UL)
                {
                    /* 间隔未到，1秒后再查 */
                    rt_thread_mdelay(1000);
                    continue;
                }
            }
        }

        /* 到达检查点：更新时间戳 */
        last_check_time = now;

        /* 通信状态判断 */
        rt_kprintf("[CommMon] Checking comm status at %02d:%02d:%02d\n",
                   tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);

        for(int i = 0; i < INVERTER_ARCHIVE_MAX_COUNT; i++)
        {
            if(INV_COMM_ERR == comm_status[i])
            {
                if(1 != comm_err_act[i])
                {
                    comm_err_act[i] = 1;
                    //发送事件
                    EventTime event_time;
                    Get_EventTime(&event_time);
                    Send_CommErrEvent_Data(event_time, event_time, i);
                    rt_kprintf("Set, comm_err_act[%d] = %d\n", i, comm_err_act[i]);
                }
            }
            else if(INV_COMM_OK == comm_status[i])
            {
                if(0 != comm_err_act[i])
                {
                    comm_err_act[i] = 0;
                    rt_kprintf("Reset, comm_err_act[%d] = %d\n", i, comm_err_act[i]);
                }
            }
        }

        /* 1秒后进入下一轮 */
        rt_thread_mdelay(1000);
    }
}

rt_bool_t Inv_Ble_Trans_Active(uint16_t uart_no)
{
    return (((g_inv_ble.phase == INV_BLE_ACTIVE) || (g_inv_ble.phase == INV_BLE_ABANDONED)) &&
            (g_inv_ble.uart_no == uart_no)) ? RT_TRUE : RT_FALSE;
}

rt_err_t Inv_Ble_Trans_Exchange(uint16_t uart_no, const uint8_t *frame, uint16_t frame_len,
                                uint8_t *response, uint16_t capacity, uint16_t *response_len)
{
    uint8_t index;
    rt_base_t level;
    rt_err_t result;

    for(index = 0U; index < INV_DATA_PORT_COUNT; ++index) {
        if(g_inv_data_port_configs[index].uart_no == uart_no) {
            break;
        }
    }
    if(index == INV_DATA_PORT_COUNT) {
        return -RT_EEMPTY;
    }
    if((frame == RT_NULL) || (response == RT_NULL) || (response_len == RT_NULL) ||
       (frame_len < 4U) || (frame_len > MODBUS_RTU_ADU_MAX) ||
       (modbus_m_crc16(frame, frame_len - 2U) != (frame[frame_len - 2U] |
                                             ((uint16_t)frame[frame_len - 1U] << 8U)))) {
        return -RT_EINVAL;
    }
    *response_len = 0U;
    level = rt_hw_interrupt_disable();
    if((g_inv_data_initialized != RT_TRUE) || (g_inv_data_ports[index].poll_enabled != RT_TRUE) ||
       (g_inv_ble.phase != INV_BLE_IDLE)) {
        rt_hw_interrupt_enable(level);
        return -RT_EBUSY;
    }
    g_inv_ble.uart_no = uart_no;
    g_inv_ble.len = frame_len;
    rt_memcpy(g_inv_ble.frame, frame, frame_len);
    g_inv_ble.queued_tick = rt_tick_get();
    g_inv_ble.phase = INV_BLE_QUEUED;
    rt_hw_interrupt_enable(level);

    /* Allow the queue window plus a full reply window and scheduler tick margin. */
    result = rt_sem_take(&g_inv_ble.completion, INV_BLE_QUEUE_TICKS + INV_BLE_REPLY_TICKS +
                         rt_tick_from_millisecond(50U));
    level = rt_hw_interrupt_disable();
    if(g_inv_ble.phase == INV_BLE_DONE) {
        if(result != RT_EOK) {
            /* Completion raced the timer: discard its undelivered semaphore token. */
            (void)rt_sem_trytake(&g_inv_ble.completion);
        }
        result = g_inv_ble.result;
        if(result == RT_EOK) {
            if(g_inv_ble.len <= capacity) {
                rt_memcpy(response, g_inv_ble.frame, g_inv_ble.len);
                *response_len = g_inv_ble.len;
            } else {
                result = -RT_EINVAL;
            }
        }
        g_inv_ble.phase = INV_BLE_IDLE;
    } else {
        /* Queued requests cannot be sent after failure. An already sent request must drain. */
        g_inv_ble.phase = (g_inv_ble.phase == INV_BLE_ACTIVE) ? INV_BLE_ABANDONED : INV_BLE_IDLE;
        result = -RT_ETIMEOUT;
    }
    rt_hw_interrupt_enable(level);
    return result;
}



