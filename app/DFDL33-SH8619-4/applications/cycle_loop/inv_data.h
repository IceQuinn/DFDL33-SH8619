/*
 * Copyright (c) 2006-2021, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2026-08-16     mutou       the first version
 */
#ifndef APPLICATIONS_CYCLE_LOOP_INV_DATA_H_
#define APPLICATIONS_CYCLE_LOOP_INV_DATA_H_

#include <stdint.h>
#include <rtthread.h>

/* 百分比控制允许幅值上限；与时段结束恢复目标100%相互独立。 */
#define INV_CONTROL_PERCENT_MAX 110

#include "inverter_archive.h"
#include "meas_cfg.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 设备编号在线上最多占用32字节，内存中额外保留一个字符串结束符。 */
#define INV_DATA_DEVICE_NO_MAX_LEN                  32U

/* 实时读取使用与内部29个数据点一一对应的位图。 */
#define INV_DATA_MASK_VOLTAGE             0x00000007UL
#define INV_DATA_MASK_CURRENT             0x00000038UL
#define INV_DATA_MASK_ACTIVE_POWER        0x000003C0UL
#define INV_DATA_MASK_TOTAL_ACTIVE_POWER  (1UL << 9U)
#define INV_DATA_MASK_REACTIVE_POWER      0x00003C00UL
#define INV_DATA_MASK_POWER_FACTOR        0x0003C000UL
#define INV_DATA_MASK_ALL_VARIABLES       0x0003FFFFUL
#define INV_DATA_MASK_PN                  (1UL << 19U)
#define INV_DATA_MASK_QN                  (1UL << 20U)
#define INV_DATA_MASK_OUTPUT_TYPE         (1UL << 22U)
#define INV_DATA_MASK_ACTIVE_CTRL         (1UL << 23U)
#define INV_DATA_MASK_REACTIVE_CTRL       (1UL << 24U)
#define INV_DATA_MASK_POWER_FACTOR_CTRL   (1UL << 25U)
#define INV_DATA_MASK_ACTIVE_PERCENT      (1UL << 26U)
#define INV_DATA_MASK_REACTIVE_PERCENT    (1UL << 27U)
#define INV_DATA_MASK_DAILY_ENERGY        (1UL << 28U)

/* 逆变器控制类型与协议库Inv_ProtoCtrl_t中的控制寄存器一一对应。 */
typedef enum Inv_Control_Type
{
    INV_CONTROL_POWER_ON = 0,             /* 使用协议默认值执行开机控制。 */
    INV_CONTROL_POWER_OFF,                /* 使用协议默认值执行关机控制。 */
    INV_CONTROL_ACTIVE_POWER,             /* 写入有功功率数值。 */
    INV_CONTROL_REACTIVE_POWER,           /* 写入无功功率数值。 */
    INV_CONTROL_POWER_FACTOR,             /* 写入功率因数。 */
    INV_CONTROL_ACTIVE_POWER_PERCENT,     /* 写入有功功率百分比。 */
    INV_CONTROL_REACTIVE_POWER_PERCENT,   /* 写入无功功率百分比。 */
    INV_CONTROL_TYPE_MAX                  /* 控制类型数量，仅用于参数范围检查。 */
} Inv_Control_Type_t;

/* 已受理控制请求的最终执行结果，提交接口返回成功不代表控制已经完成。 */
typedef enum Inv_Control_Result
{
    INV_CONTROL_RESULT_OK = 0,            /* Modbus写响应完整校验通过。 */
    INV_CONTROL_RESULT_ARCHIVE_INVALID,   /* 目标档案无效或已经失效。 */
    INV_CONTROL_RESULT_PROTOCOL_MISSING,  /* 目标档案没有匹配的协议对象。 */
    INV_CONTROL_RESULT_UNSUPPORTED,       /* 协议未配置该控制项或配置不支持。 */
    INV_CONTROL_RESULT_BUILD_FAILED,      /* 控制值转换或Modbus写请求组帧失败。 */
    INV_CONTROL_RESULT_SEND_FAILED,       /* 写请求没有完整写入下行串口。 */
    INV_CONTROL_RESULT_TIMEOUT,           /* 写请求发送后1秒内没有收到响应。 */
    INV_CONTROL_RESULT_RESPONSE_INVALID,  /* 收到响应，但CRC、地址、功能码或长度错误。 */
    INV_CONTROL_RESULT_DEVICE_EXCEPTION   /* 逆变器返回Modbus异常响应。 */
} Inv_Control_Result_t;

/* 调用方提交的异步控制请求，request_id由调用方生成并在结果中原样返回。 */
typedef struct Inv_Control_Request
{
    uint32_t request_id;                   /* 调用方用于关联请求和结果的流水号。 */
    int32_t value;                         /* 协议定点整数值，开关机控制时忽略该字段。 */
    uint8_t archive_index;                 /* 目标档案槽位下标，范围0～11。 */
    Inv_Control_Type_t type;               /* 本次需要执行的逆变器控制类型。 */
} Inv_Control_Request_t;

/* 控制完成结果由查询接口取出，Modbus异常码只在DEVICE_EXCEPTION时有效。 */
typedef struct Inv_Control_Result_Info
{
    Inv_Control_Request_t request;         /* 已完成的控制请求，开关机会带回实际默认写入值。 */
    Inv_Control_Result_t result;           /* 本次控制最终执行结果。 */
    uint8_t exception_code;                /* 逆变器返回的Modbus异常码，其他结果固定为0。 */
    uint32_t finish_tick;                  /* 生成控制结果时rt_tick_get()返回的实时tick。 */
} Inv_Control_Result_Info_t;

/* 单个数值型实时数据项，协议原始值完成数据类型和字节序转换后写入value。 */
typedef struct Inv_RealtimeValue
{
    /* 统一使用int32_t保存实时值，小数按照协议配置的decimal_places保留为定点整数。 */
    int32_t value;

    /* 最近一次成功更新时rt_tick_get()返回的tick，当前工程中1tick等于1ms。 */
    uint32_t update_tick;

    /* 1表示value和update_tick有效，0表示尚未读取成功或本协议未配置该数据项。 */
    uint8_t valid;
} Inv_RealtimeValue_t;

/* 根据总有功功率推导的逆变器运行状态。 */
typedef enum Inv_Run_State
{
    INV_RUN_STATE_OFF = 0,       /* 有效总有功功率小于或等于5W。 */
    INV_RUN_STATE_ON = 1,        /* 总有功功率大于5W。 */
    INV_RUN_STATE_UNKNOWN = 0xFF /* 数据无效、过期或无法取得协议。 */
} Inv_Run_State_t;

/* 设备编号实时数据项，单独保存字符串以兼容协议库中的ASCII或BCD设备编号。 */
typedef struct Inv_RealtimeString
{
    /* 最后一个字节始终预留给'\0'，因此最多保存32字节有效设备编号。 */
    char value[INV_DATA_DEVICE_NO_MAX_LEN + 1U];

    /* 最近一次成功更新时rt_tick_get()返回的tick。 */
    uint32_t update_tick;

    /* value中不包含字符串结束符的有效字节数量。 */
    uint8_t length;

    /* 1表示value和update_tick有效，0表示尚未读取成功或本协议未配置设备编号。 */
    uint8_t valid;
} Inv_RealtimeString_t;

/* 数据类实时数据，字段和Inv_ProtoData_t保持一一对应。 */
typedef struct Inv_RealtimeData
{
    Inv_RealtimeValue_t Ux[ENUM_PHASE_MAX]; /* A、B、C三相电压。 */
    Inv_RealtimeValue_t Ix[ENUM_PHASE_MAX]; /* A、B、C三相电流。 */
    Inv_RealtimeValue_t Px[ENUM_PMAX];      /* A、B、C三相及总有功功率。 */
    Inv_RealtimeValue_t Qx[ENUM_QMAX];      /* A、B、C三相及总无功功率。 */
    Inv_RealtimeValue_t PFx[ENUM_PFMAX];    /* A、B、C三相及总功率因数。 */
} Inv_RealtimeData_t;

/* 参数类实时数据，字段和Inv_ProtoParam_t保持一一对应。 */
typedef struct Inv_RealtimeParam
{
    Inv_RealtimeString_t dev_no;                  /* 设备编号或序列号。 */
    Inv_RealtimeValue_t Pn;                       /* 逆变器额定有功功率。 */
    Inv_RealtimeValue_t Qn;                       /* 逆变器额定无功功率。 */
    Inv_RealtimeValue_t set_volt;                 /* 逆变器设定电压。 */
    Inv_RealtimeValue_t output_type;              /* 逆变器输出类型。 */
} Inv_RealtimeParam_t;

/* 控制类实时数据，用于记录最近一次成功执行或确认的控制值。 */
typedef struct Inv_RealtimeCtrl
{
    Inv_RealtimeValue_t active_pwr_ctrl;          /* 有功功率控制值。 */
    Inv_RealtimeValue_t reactive_pwr_ctrl;        /* 无功功率控制值。 */
    Inv_RealtimeValue_t pwr_factor_ctrl;          /* 功率因数控制值。 */
    Inv_RealtimeValue_t active_pwr_pct_ctrl;      /* 有功功率百分比控制值。 */
    Inv_RealtimeValue_t reactive_pwr_pct_ctrl;    /* 无功功率百分比控制值。 */
} Inv_RealtimeCtrl_t;

/* 单台逆变器的完整实时数据，档案槽位可直接对应一个Inv_Data_t对象。 */
typedef struct Inv_Data
{
    Inv_RealtimeData_t data;    /* 周期抄读的数据类实时数据。 */
    Inv_RealtimeParam_t param;  /* 周期或初始化抄读的参数类实时数据。 */
    Inv_RealtimeCtrl_t ctrl;    /* 最近一次控制类实时数据。 */
    Inv_RealtimeValue_t daily_energy; /* 日发电量实时数据，与协议结构末尾寄存器对应。 */
    Inv_Run_State_t run_state;  /* 根据总有功功率、数据有效性及更新时间推导的运行状态。 */
} Inv_Data_t;

/* 实时数据只保存在RAM中，下标与g_inv_archive_lib中的档案槽位一一对应。 */
extern Inv_Data_t g_inv_data[INVERTER_ARCHIVE_MAX_COUNT];

/* 初始化三个端口的独立周期抄读状态机，并清空全部档案实时数据。 */
void Inv_Data_Init(void);

/* 统一调度线程在指定串口识别结束后开放其抄读与控制，不清空实时缓存。 */
void Inv_Data_Enable_Port(uint16_t uart_no);

/* 记录第一路线路归属：识别态由识别状态机独占，休眠交接后才放开抄读侧。 */
void Inv_Data_Set_Scan_Active(uint16_t uart_no, rt_bool_t active);

/* 非阻塞推进所有已开放端口一次，并维护运行状态。 */
void Inv_Data_Poll_Step(rt_tick_t now);

/* 清除指定档案槽位的全部RAM实时数据，删除档案后调用以避免重新建档时显示旧值。 */
void Inv_Data_Clear_Archive(uint8_t archive_index);

/* 周期抄读主循环，三个有效端口的发送、接收和超时状态分别推进。 */
void Inv_Data_Poll_Loop(void);

/* 串口管理层调用本接口提交周期抄读阶段收到的一帧完整响应。 */
rt_err_t Inv_Data_Rx_Frame(uint16_t uart_no, const uint8_t *frame, uint16_t frame_len);

/* Called by the 645 worker; queues one request and returns the matched RTU reply. */
rt_err_t Inv_Ble_Trans_Exchange(uint16_t uart_no, const uint8_t *frame, uint16_t frame_len,
                                uint8_t *response, uint16_t capacity, uint16_t *response_len);
/* Do not mirror the active diagnostic transaction into the separate monitor stream. */
rt_bool_t Inv_Ble_Trans_Active(uint16_t uart_no);

/* 在线程中提交完整请求，新帧覆盖旧待发送帧，并取消旧在途请求的回复转发资格。 */
rt_err_t Inv_Forward_Submit(uint16_t secondary_uart_no, const uint8_t *frame, uint16_t frame_len);

/* 自动识别的一项请求结束后允许对应第一路最多转发一帧。 */
void Inv_Forward_Allow(uint16_t primary_uart_no);

/* 自动识别发送下一项前收回未使用的旧转发机会。 */
void Inv_Forward_Consume_Allowance(uint16_t primary_uart_no);

/* 在自动识别请求之间推进透明转发，返回RT_TRUE表示本轮识别不能使用该第一路。 */
rt_bool_t Inv_Forward_Scan_Step(uint16_t primary_uart_no, rt_tick_t now);

/* 由自动识别在收发结束点和空闲期调用，只推进蓝牙透传与第二路转发，返回RT_TRUE表示线路被占用。 */
rt_bool_t Inv_Data_Cycle_Gap_Step(uint16_t primary_uart_no, rt_tick_t now);

/* 异步提交逆变器控制请求，返回RT_EOK仅表示请求已经进入目标端口队列。 */
rt_err_t Inv_Control_Submit(const Inv_Control_Request_t *request);

/* 撤销指定流水号尚未取出的排队命令，已开始执行的请求不可撤回。 */
void Inv_Control_Cancel_Queued(uint32_t request_id);

/* 等待并取出一项控制结果，timeout单位为系统tick，支持0和RT_WAITING_FOREVER。 */
rt_err_t Inv_Control_Get_Result(Inv_Control_Result_Info_t *result, int32_t timeout);

/* 分配跨645、时段控制和调试入口唯一的控制请求流水号。 */
uint32_t Inv_Control_Allocate_Request_Id(void);

/* 按请求流水号等待并取出对应控制结果，不会误取或丢弃其他调用方的结果。 */
rt_err_t Inv_Control_Get_Result_By_Id(uint32_t request_id, Inv_Control_Result_Info_t *result, int32_t timeout);


/* 在目标档案所属Modbus端口完成指定点位图的实时读取，失败点会置为无效。 */
rt_err_t Inv_Data_Refresh(uint8_t archive_index, uint32_t point_mask, int32_t timeout);

/* 清除指定点的有效标志，供整批实时读取在发送前排除旧缓存。 */
void Inv_Data_Invalidate(uint8_t archive_index, uint32_t point_mask);

/* 使用当前总有功功率及其有效性立即重新计算全部档案运行状态。 */
void Inv_Data_Update_Run_States(void);

/* 按0～11档案槽位获取实时数据，槽位无效或越界时返回RT_NULL。 */
Inv_Data_t *Inv_Data_Get(uint8_t archive_index);

void comm_err_monitor_thread_entry(void *param);

#ifdef __cplusplus
}
#endif

#endif /* APPLICATIONS_CYCLE_LOOP_INV_DATA_H_ */
