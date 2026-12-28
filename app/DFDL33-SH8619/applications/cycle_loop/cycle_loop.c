/*
 * Copyright (c) 2006-2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cycle_loop.h"

#include <rthw.h>

#include "inverter_archive.h"
#include "inverter_protocol_library.h"
#include "inv_data.h"
#include "modbus_master.h"
#include "uart_def.h"
#include "main_uart.h"
#include "sys.h"
#include "user_rtc.h"

#define CYCLE_LOOP_THREAD_POLL_MS          10U
#define CYCLE_LOOP_RESPONSE_TIMEOUT_TICKS 1000U
#define CYCLE_LOOP_SCAN_PORT_COUNT          3U
#define CYCLE_LOOP_SCAN_ADDR_FIRST          1U
#define CYCLE_LOOP_SCAN_ADDR_LAST          10U
#define CYCLE_LOOP_PROBE_REG_ADDR            0U
#define CYCLE_LOOP_PROBE_REG_COUNT           1U
#define CYCLE_LOOP_RX_FRAME_SIZE            MODBUS_RTU_ADU_MAX

/* 一轮识别结束后的端口空闲时间，期满后从地址1重新开始下一轮识别。 */
#define CYCLE_LOOP_IDLE_TICKS          (10U * RT_TICK_PER_SECOND)

/* 关闭自动识别的报文打印，只保留建档和轮次结果日志。 */
#define CYCLE_LOOP_FRAME_LOG_ENABLE            0

/* 搜索分为固定探测和协议识别两个阶段，只有固定探测收到回复后才进入协议识别。 */
typedef enum Cycle_Loop_Scan_Phase {
    CYCLE_LOOP_PHASE_PROBE = 0,         /* 使用03功能码、寄存器地址0、数量1搜索从站地址。 */
    CYCLE_LOOP_PHASE_FEATURE            /* 使用有效协议中的feature配置识别设备协议。 */
} Cycle_Loop_Scan_Phase_t;

/* 每个串口独立运行状态机，等待某个串口响应时仍可继续推进另外两个串口。 */
typedef enum Cycle_Loop_Scan_State {
    CYCLE_LOOP_SCAN_READY = 0,          /* 当前串口可以组成并发送下一帧请求。 */
    CYCLE_LOOP_SCAN_WAIT_RESPONSE,      /* 请求已经完整写入串口，等待接收帧或者1秒超时。 */
    CYCLE_LOOP_SCAN_IDLE,               /* 本轮识别已经结束，等待空闲期后重新开始下一轮。 */
    CYCLE_LOOP_SCAN_SLEEPING            /* 端口已建档，识别休眠，档案删除后保持休眠，仅上电重新判定。 */
} Cycle_Loop_Scan_State_t;

/* 单个串口的扫描上下文，三个实例分别保存扫描游标、超时节拍和接收邮箱。 */
typedef struct Cycle_Loop_Uart_Context {
    uint16_t uart_no;                   /* 串口管理层使用的通道下标，例如UART1_NO。 */
    Cycle_Loop_Scan_Phase_t phase;      /* 当前处于固定探测阶段还是协议识别阶段。 */
    Cycle_Loop_Scan_State_t state;      /* 当前串口状态机状态。 */
    uint16_t feature_index;             /* 特征识别阶段正在测试的特征表行号，按表内行序递增。 */
    uint16_t protocol_index;            /* 当前特征行对应的厂家协议库槽位下标，用于建档与日志。 */
    uint16_t feature_reg_addr;          /* 当前协议的特征寄存器起始地址。 */
    uint32_t feature_lower_limit;       /* 用于判断协议是否匹配的特征下限值。 */
    uint32_t feature_upper_limit;       /* 用于判断协议是否匹配的特征上限值。 */
    uint8_t slave_addr;                 /* 当前设备的Modbus地址，搜索范围为1～10。 */
    uint8_t feature_reg_cnt;            /* 当前协议特征数据占用的寄存器数量。 */
    uint8_t feature_func_code;          /* 当前协议特征寄存器使用的读功能码。 */
    uint8_t feature_byte_order;         /* 当前协议特征数据的字节排列方式。 */
    rt_tick_t request_tick;             /* 最近一次请求完整写入串口时的系统tick。 */
    rt_tick_t idle_tick;                /* 进入空闲等待时记录的系统tick，用于计算10秒空闲期。 */

    uint8_t rx_frame[CYCLE_LOOP_RX_FRAME_SIZE]; /* 通信接收层提交的完整Modbus响应帧。 */
    uint16_t rx_frame_len;              /* 接收邮箱中响应帧的有效字节数。 */
    volatile rt_bool_t rx_ready;        /* RT_TRUE表示邮箱中存在待处理响应帧。 */
    rt_bool_t suspend_logged;           /* RT_TRUE表示休眠端口因档案被删除而停扫的日志已经打印。 */
} Cycle_Loop_Uart_Context_t;

/* 一项映射同时保存串口管理层编号和档案协议端口号，两套编号不要求数值相同。 */
typedef struct Cycle_Loop_Port_Map {
    uint16_t uart_no;                    /* 串口管理模块使用的逻辑串口编号。 */
    uint8_t archive_port;                /* 档案库记录设备接入位置时使用的端口编号。 */
} Cycle_Loop_Port_Map_t;

/* 三个串口分别使用独立上下文，允许它们同时处于等待响应状态。 */
static Cycle_Loop_Uart_Context_t g_scan_uarts[CYCLE_LOOP_SCAN_PORT_COUNT]; /* 三个物理端口的独立自动识别上下文。 */

/* 自动搜索使用固定映射表，扫描取串口号，识别成功后再按串口号查询档案端口。 */
static const Cycle_Loop_Port_Map_t g_scan_port_map[CYCLE_LOOP_SCAN_PORT_COUNT] = {
    {UART6_NO, INV_PORT_RS485_2},       /* 硬件UART6连接RS485-II，对应档案端口3。 */
    {UART4_NO, INV_PORT_RJ45_1},        /* 硬件UART4连接RJ45-1-1，对应档案端口1。 */
    {UART7_NO, INV_PORT_RJ45_2},        /* 硬件UART7连接RJ45-2-1，对应档案端口2。 */
};

/* 根据接收帧携带的端口号查找对应上下文，非扫描端口返回RT_NULL。 */
static Cycle_Loop_Uart_Context_t *cycle_loop_find_uart(uint16_t uart_no)
{
    uint8_t index;                       /* 当前正在检查的扫描端口下标。 */

    /* 遍历三个扫描上下文，查找串口编号相同的上下文。 */
    for(index = 0U; index < CYCLE_LOOP_SCAN_PORT_COUNT; ++index) {
        /* 串口编号匹配时立即返回对应上下文。 */
        if(g_scan_uarts[index].uart_no == uart_no) {
            return &g_scan_uarts[index];
        }
    }

    return RT_NULL;
}

/* 按串口号查询映射表中的档案端口，未配置的串口或空输出指针返回RT_FALSE。 */
static rt_bool_t cycle_loop_uart_to_archive_port(uint16_t uart_no,
                                                 uint8_t *archive_port)
{
    uint8_t index;                       /* 当前正在检查的固定端口映射下标。 */

    /* 输出指针为空时无法返回映射后的档案端口。 */
    if(archive_port == RT_NULL) {
        return RT_FALSE;
    }

    /* 遍历固定映射表，查找串口编号对应的档案端口。 */
    for(index = 0U; index < CYCLE_LOOP_SCAN_PORT_COUNT; ++index) {
        /* 找到串口编号后写入档案端口并结束查询。 */
        if(g_scan_port_map[index].uart_no == uart_no) {
            *archive_port = g_scan_port_map[index].archive_port;
            return RT_TRUE;
        }
    }

    return RT_FALSE;
}

/* 打印一帧完整Modbus RTU报文，行首时间只读取一次，后续字节属于同一日志行。 */
static void cycle_loop_print_frame(const Cycle_Loop_Uart_Context_t *context,
                                   const char *request_type,
                                   const uint8_t *frame,
                                   uint16_t frame_len)
{
#if CYCLE_LOOP_FRAME_LOG_ENABLE
    char frame_name[64];                 /* 交给show_arr打印的请求报文说明。 */

    /* 将串口、请求类型和从站地址组合成一条可读的报文标题。 */
    rt_snprintf(frame_name, sizeof(frame_name), "uart[%d] %s addr[%d] request", context->uart_no, request_type, context->slave_addr);
    show_arr(frame_name, frame, frame_len); /* 按统一数组格式打印完整请求报文。 */
#else
    RT_UNUSED(context);
    RT_UNUSED(request_type);
    RT_UNUSED(frame);
    RT_UNUSED(frame_len);
#endif
}

/* 解析完成后打印原始响应和解析结果，校验失败时也保留完整报文用于定位问题。 */
static void cycle_loop_print_response(const Cycle_Loop_Uart_Context_t *context,
                                      const char *response_type,
                                      modbus_m_parse_result parse_result,
                                      const uint8_t *frame,
                                      uint16_t frame_len)
{
#if CYCLE_LOOP_FRAME_LOG_ENABLE
    char frame_name[80];                 /* 交给show_arr打印的响应报文说明。 */

    /* 将解析结果写入标题，原始报文和校验结论可以在同一条日志中查看。 */
    rt_snprintf(frame_name, sizeof(frame_name), "uart[%d] %s addr[%d] reply[%s]", context->uart_no, response_type, context->slave_addr, modbus_m_parse_result_text(parse_result));
    show_arr(frame_name, frame, frame_len); /* 解析成功或失败都打印完整响应报文。 */
#else
    RT_UNUSED(context);
    RT_UNUSED(response_type);
    RT_UNUSED(parse_result);
    RT_UNUSED(frame);
    RT_UNUSED(frame_len);
#endif
}

/* 端口已建档时停止识别并进入休眠，档案删除后保持休眠，只有重新上电才按档案占用情况重新判定。 */
static void cycle_loop_sleep_uart(Cycle_Loop_Uart_Context_t *context)
{
    context->state = CYCLE_LOOP_SCAN_SLEEPING;
    context->rx_ready = RT_FALSE;
    context->suspend_logged = RT_FALSE; /* 休眠期间档案再次被删除时需要重新打印一次停扫日志。 */
}

/* 一轮识别结束（未建档或建档失败）后进入10秒空闲期，空闲期内只服务透传。 */
static void cycle_loop_idle_uart(Cycle_Loop_Uart_Context_t *context, rt_tick_t now)
{
    context->phase = CYCLE_LOOP_PHASE_PROBE;
    context->feature_index = 0U;
    context->slave_addr = CYCLE_LOOP_SCAN_ADDR_FIRST;
    context->rx_ready = RT_FALSE;
    context->idle_tick = now;
    context->state = CYCLE_LOOP_SCAN_IDLE;
    // rt_kprintf("%s uart[%d] scan round finished, %d seconds idle before next scan\n", get_char_time(), context->uart_no, (int)(CYCLE_LOOP_IDLE_TICKS / RT_TICK_PER_SECOND));
}

/* 空闲期满后，从地址1开始新一轮识别并开放该端口的抄读调度。 */
static void cycle_loop_restart_uart(Cycle_Loop_Uart_Context_t *context)
{
    context->phase = CYCLE_LOOP_PHASE_PROBE;
    context->feature_index = 0U;
    context->slave_addr = CYCLE_LOOP_SCAN_ADDR_FIRST;
    context->rx_ready = RT_FALSE;
    context->state = CYCLE_LOOP_SCAN_READY;
    Inv_Data_Enable_Port(context->uart_no); /* 识别期间暂停抄读，重新开始识别前开放端口调度。 */
}

/* 只有完整报文写入串口后才进入等待状态，避免发送失败也被误判成接收超时。 */
static void cycle_loop_start_wait(Cycle_Loop_Uart_Context_t *context)
{
    context->request_tick = rt_tick_get();
    context->state = CYCLE_LOOP_SCAN_WAIT_RESPONSE;
}

/* 所有请求统一在这里打印并发送，完整写入后才启动该串口独立的1秒响应计时。 */
static rt_bool_t cycle_loop_send_frame(Cycle_Loop_Uart_Context_t *context,
                                       const char *request_type,
                                       const uint8_t *frame,
                                       uint16_t frame_len)
{
    rt_size_t written_size;              /* uart_mgmt_write实际写入串口的字节数。 */

    cycle_loop_print_frame(context, request_type, frame, frame_len);
    written_size = uart_mgmt_write(context->uart_no, frame, frame_len);

    /* 实际写入长度与报文长度不一致时，当前串口发送失败。 */
    if(written_size != frame_len) {
        rt_kprintf("%s uart[%d] could not send full %s request, expected[%d], sent[%d]\n", get_char_time(), context->uart_no, request_type, frame_len, written_size);
        cycle_loop_idle_uart(context, rt_tick_get()); /* 串口未能写入，本轮结束并进入空闲期后自动重试。 */
        return RT_FALSE;
    }

    cycle_loop_start_wait(context);
    return RT_TRUE;
}

/* 固定探测超时后增加Modbus地址，地址10仍超时则结束本轮识别并进入空闲期。 */
static void cycle_loop_advance_probe_addr(Cycle_Loop_Uart_Context_t *context)
{
    /* 当前地址没有达到10时切换到下一个Modbus地址继续探测。 */
    if(context->slave_addr < CYCLE_LOOP_SCAN_ADDR_LAST) {
        ++context->slave_addr;
        /* READY使下一次10ms调度立即按新地址重新组帧，不在本次超时处理中直接发送。 */
        context->state = CYCLE_LOOP_SCAN_READY;
    }
    /* 地址10仍未收到响应时本轮识别结束，进入空闲期后自动开始下一轮。 */
    else {
        cycle_loop_idle_uart(context, rt_tick_get());
    }
}

/* 当前特征请求未识别到协议时切换特征表下一行，从站地址保持为固定探测响应地址。 */
static void cycle_loop_advance_protocol(Cycle_Loop_Uart_Context_t *context)
{
    ++context->feature_index;
    /* 从站地址保持不变，下一次调度按特征表下一行重新组帧。 */
    context->state = CYCLE_LOOP_SCAN_READY;
}

/* 实际值位于协议配置的上下限闭区间时匹配。 */
static rt_bool_t cycle_loop_feature_value_matches(uint32_t actual_value,
                                                  uint32_t lower_limit,
                                                  uint32_t upper_limit)
{
    /* 上限小于下限表示协议库范围配置无效，禁止误识别。 */
    if(upper_limit < lower_limit) {
        return RT_FALSE;
    }

    return ((actual_value >= lower_limit) &&
            (actual_value <= upper_limit)) ? RT_TRUE : RT_FALSE;
}

/* 按协议字节序把一或两个Modbus寄存器还原为最多4字节无符号特征值。 */
static rt_bool_t cycle_loop_decode_feature_value(const uint16_t *registers,
                                                 uint16_t register_count,
                                                 uint8_t byte_order,
                                                 uint32_t *value)
{
    uint16_t first;  /* 字节序转换后的高位或唯一寄存器。 */
    uint16_t second; /* 字节序转换后的低位寄存器。 */

    if((registers == RT_NULL) || (value == RT_NULL) ||
       (register_count == 0U) || (register_count > 2U)) {
        return RT_FALSE;
    }

    first = registers[0];
    second = (register_count == 2U) ? registers[1] : 0U;

    /* BADC交换每个16位寄存器内部的高低字节。 */
    if(byte_order == Type_Byte_BADC) {
        first = (uint16_t)((first << 8U) | (first >> 8U));
        second = (uint16_t)((second << 8U) | (second >> 8U));
    }
    /* CDAB交换两个16位寄存器；单寄存器时沿用现有定义交换内部字节。 */
    else if(byte_order == Type_Byte_CDAB) {
        if(register_count == 1U) {
            first = (uint16_t)((first << 8U) | (first >> 8U));
        }
        else {
            uint16_t temporary = first;
            first = second;
            second = temporary;
        }
    }
    /* DCBA同时反转寄存器顺序及每个寄存器内部字节。 */
    else if(byte_order == Type_Byte_DCBA) {
        first = (uint16_t)((first << 8U) | (first >> 8U));
        if(register_count == 2U) {
            uint16_t temporary;

            second = (uint16_t)((second << 8U) | (second >> 8U));
            temporary = first;
            first = second;
            second = temporary;
        }
    }

    *value = (register_count == 1U)
                 ? (uint32_t)first
                 : (((uint32_t)first << 16U) | second);
    return RT_TRUE;
}

/* 使用匹配协议的厂家信息、当前从站地址和物理接入端口生成并持久化档案。 */
static rt_bool_t cycle_loop_add_matched_archive(const Cycle_Loop_Uart_Context_t *context)
{
    const Inv_Proto_t *protocol;          /* 当前识别成功的协议库对象。 */
    uint8_t archive_port;                 /* 串口映射得到的档案接入端口。 */
    int8_t archive_index;                 /* 新增设备最终占用的档案槽位下标。 */

    /* 协议下标越界或串口无法映射到档案端口时不能生成档案。 */
    if((context->protocol_index >= INVERTER_PROTOCOL_LIBRARY_COUNT) ||
       (cycle_loop_uart_to_archive_port(context->uart_no, &archive_port) == RT_FALSE)) {
        rt_kprintf("%s uart[%d] archive port was not found\n", get_char_time(), context->uart_no);
        return RT_FALSE;
    }

    protocol = &g_inv_proto_lib.proto[context->protocol_index];
    archive_index = Inv_Archive_Add_Device(context->slave_addr,
                                           archive_port,
                                           &protocol->mfr_info);

    /* 档案库已满或档案参数无效时报告新增失败。 */
    if(archive_index == INVERTER_ARCHIVE_ADD_FAILED) {
        rt_kprintf("%s uart[%d] addr[%d] could not be added to archive\n", get_char_time(), context->uart_no, context->slave_addr);
        return RT_FALSE;
    }

    rt_kprintf("%s uart[%d] addr[%d] added to archive[%d], port[%d]\n", get_char_time(), context->uart_no, context->slave_addr, archive_index + 1, archive_port);
    return RT_TRUE;
}

/* 使用固定参数组成探测请求：03功能码、寄存器地址0、读取寄存器数量1。 */
static void cycle_loop_send_probe_request(Cycle_Loop_Uart_Context_t *context)
{
    uint8_t frame[MODBUS_READ_REQUEST_LEN]; /* 固定探测使用的Modbus读请求报文。 */
    uint16_t frame_len = 0U;                /* 组帧成功后返回的实际请求长度。 */

    /* 固定探测请求组帧失败时停止当前串口，避免持续重复使用错误参数。 */
    if(modbus_m_read_request(context->slave_addr,
                             MODBUS_FUNC_READ_HOLDING,
                             CYCLE_LOOP_PROBE_REG_ADDR,
                             CYCLE_LOOP_PROBE_REG_COUNT,
                             frame,
                             sizeof(frame),
                             &frame_len) != RT_EOK) {
        rt_kprintf("%s uart[%d] addr[%d] could not build address probe request\n", get_char_time(), context->uart_no, context->slave_addr);
        cycle_loop_idle_uart(context, rt_tick_get()); /* 组帧失败按本轮结束处理，空闲期后重试。 */
        return;
    }
    cycle_loop_send_frame(context, "probe", frame, frame_len); /* 统一完成打印、串口写入和超时起点记录。 */
}

/* 按特征表行序取下一行，用该行的特征寄存器配置组成报文并发送。 */
static void cycle_loop_send_feature_request(Cycle_Loop_Uart_Context_t *context)
{
    uint16_t feature_count = 0U;                    /* 特征表的有效行数。 */
    const Inv_Feature_Id_t *feature_table;          /* 只读特征表首地址，行顺序即扫描顺序。 */
    const Inv_Feature_Id_t *row;                    /* 当前准备测试的特征表行。 */
    Inv_Feature_t feature;                          /* 从1字节对齐特征表行复制出的特征配置。 */
    uint8_t frame[MODBUS_READ_REQUEST_LEN];         /* 当前特征行的寄存器读请求报文。 */
    uint16_t frame_len = 0U;                        /* 特征请求组帧后的实际字节长度。 */

    feature_table = Inv_Feature_Get_Table(&feature_count);
    if(feature_table == RT_NULL) {
        cycle_loop_idle_uart(context, rt_tick_get()); /* 特征表不可用时本轮识别结束并进入空闲期。 */
        return;
    }

    /* 从当前特征表行号开始查找下一条可以组成特征请求的行。 */
    while(context->feature_index < feature_count) {
        row = &feature_table[context->feature_index];

        /* 厂家槽位无效时不组帧，直接移动到下一行；uint8_t厂家编号不会超过枚举最大有效值。 */
        if(g_inv_proto_lib.valid[(uint16_t)row->mfr_id] != INVERTER_PROTOCOL_VALID) {
            ++context->feature_index;
            continue;
        }

        /* Inv_Feature_Id_t按1字节对齐，先复制feature再读取其中的16位字段。 */
        rt_memcpy(&feature, &row->feature, sizeof(feature));

        /* 特征寄存器配置无效时跳过当前行，继续检查下一行。 */
        if(modbus_m_read_request(context->slave_addr,
                                 feature.read_func_code,
                                 feature.reg_addr,
                                 feature.reg_cnt,
                                 frame,
                                 sizeof(frame),
                                 &frame_len) != RT_EOK) {
            rt_kprintf("%s uart[%d] feature row[%d] has an invalid feature register\n", get_char_time(), context->uart_no, context->feature_index);
            ++context->feature_index;
            continue;
        }

        /* 记住本条请求对应的协议槽位和特征参数，供响应解析与建档使用。 */
        context->protocol_index = (uint16_t)row->mfr_id; /* mfr_id为uint8_t，值等于厂家枚举编号。 */
        context->feature_reg_addr = feature.reg_addr;
        context->feature_lower_limit = feature.lower_limit;
        context->feature_upper_limit = feature.upper_limit;
        context->feature_reg_cnt = feature.reg_cnt;
        context->feature_func_code = feature.read_func_code;
        context->feature_byte_order = feature.byte_order;

        /* 一次只发送一行特征请求，响应或超时后再切换feature_index。 */
        cycle_loop_send_frame(context, "feature", frame, frame_len);
        return;
    }

    cycle_loop_idle_uart(context, rt_tick_get()); /* 特征表全部行均已测试，本轮识别结束并进入空闲期。 */
}

/* 从接收邮箱安全取出一帧，复制完成后立即释放邮箱供接收线程继续使用。 */
static uint16_t cycle_loop_take_rx_frame(Cycle_Loop_Uart_Context_t *context,
                                         uint8_t *frame)
{
    uint16_t frame_len;                 /* 从接收邮箱取出的有效响应长度。 */
    rt_base_t level;                    /* 复制单帧邮箱时保存的中断状态。 */

    level = rt_hw_interrupt_disable();
    frame_len = context->rx_frame_len;
    rt_memcpy(frame, context->rx_frame, frame_len);
    context->rx_ready = RT_FALSE;
    rt_hw_interrupt_enable(level);
    return frame_len;
}

/* 固定探测收到合法响应后锁定当前地址，并从协议库第一条开始识别协议。 */
static void cycle_loop_handle_probe_response(Cycle_Loop_Uart_Context_t *context,
                                             const uint8_t *frame,
                                             uint16_t frame_len)
{
    uint16_t registers[CYCLE_LOOP_PROBE_REG_COUNT]; /* 固定探测响应解析出的寄存器。 */
    uint16_t register_count = 0U;                   /* 响应实际携带的寄存器数量。 */
    uint8_t exception_code = 0U;                    /* Modbus异常响应中的异常码。 */
    modbus_m_parse_result result;                   /* 固定探测响应的完整解析结果。 */

    result = modbus_m_read_response(context->slave_addr,
                                    MODBUS_FUNC_READ_HOLDING,
                                    CYCLE_LOOP_PROBE_REG_COUNT,
                                    frame,
                                    frame_len,
                                    registers,
                                    CYCLE_LOOP_PROBE_REG_COUNT,
                                    &register_count,
                                    &exception_code);
    cycle_loop_print_response(context, "probe", result, frame, frame_len);

    /* 正常响应通过全部校验时，确认当前Modbus地址存在设备。 */
    if(result == MODBUS_M_PARSE_OK) {
        rt_kprintf("%s uart[%d] addr[%d] replied to address probe\n", get_char_time(), context->uart_no, context->slave_addr);
    }
    /* CRC、地址及异常帧长度均正确的非法数据地址响应同样证明设备在线。 */
    else if((result == MODBUS_M_PARSE_EXCEPTION) &&
            (exception_code == MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS)) {
        rt_kprintf("%s uart[%d] addr[%d] returned exception[%d], communication is working\n", get_char_time(), context->uart_no, context->slave_addr, exception_code);
    }
    /* 其他解析结果不能证明当前地址通信成功，立即切换下一地址。 */
    else {
        rt_kprintf("%s uart[%d] address probe reply rejected: %s, exception[%d]\n", get_char_time(), context->uart_no, modbus_m_parse_result_text(result), exception_code);
        /* 已收到一帧说明本次等待已经结束，解析失败按探测失败处理并立即尝试下一地址。 */
        cycle_loop_advance_probe_addr(context);
        return;
    }

    /* 固定探测只用于确认设备在线，特征识别必须从特征表第0行重新开始。 */
    context->phase = CYCLE_LOOP_PHASE_FEATURE;
    context->feature_index = 0U;
    context->state = CYCLE_LOOP_SCAN_READY;
}

/* 协议特征响应通过Modbus校验后，按字节序还原数值并检查配置的上下限。 */
static void cycle_loop_handle_feature_response(Cycle_Loop_Uart_Context_t *context,
                                               const uint8_t *frame,
                                               uint16_t frame_len)
{
    uint16_t registers[MODBUS_READ_REG_MAX]; /* 特征响应解析出的寄存器数据。 */
    uint16_t register_count = 0U;            /* 特征响应实际包含的寄存器数量。 */
    uint8_t exception_code = 0U;             /* Modbus异常响应中的异常码。 */
    uint32_t feature_value = 0U;              /* 按配置字节序还原的一或两个寄存器特征值。 */
    modbus_m_parse_result result;            /* 当前协议特征响应的解析结果。 */

    result = modbus_m_read_response(context->slave_addr,
                                    context->feature_func_code,
                                    context->feature_reg_cnt,
                                    frame,
                                    frame_len,
                                    registers,
                                    MODBUS_READ_REG_MAX,
                                    &register_count,
                                    &exception_code);
    cycle_loop_print_response(context, "feature", result, frame, frame_len);

    /* 特征响应解析失败时不再等待超时，直接切换特征表下一行。 */
    if(result != MODBUS_M_PARSE_OK) {
        rt_kprintf("%s uart[%d] feature row[%d] reply rejected: %s, exception[%d]\n", get_char_time(), context->uart_no, context->feature_index, modbus_m_parse_result_text(result), exception_code);
        /* 已收到一帧后不再等待当前行超时，解析失败直接查询特征表下一行。 */
        cycle_loop_advance_protocol(context);
        return;
    }

    {
        uint8_t archive_port; /* 当前响应端口对应的档案接入端口。 */

        if((cycle_loop_uart_to_archive_port(context->uart_no, &archive_port) == RT_TRUE) &&
           (Inv_Archive_Port_Is_Occupied(archive_port) != 0U)) { /* 等待响应期间已被手动建档时直接交接，不再自动重复建档。 */
            cycle_loop_sleep_uart(context);
            return;
        }
    }

    /* 特征寄存器成功还原且数值位于配置的闭区间时，协议匹配成功。 */
    if((cycle_loop_decode_feature_value(registers,
                                        register_count,
                                        context->feature_byte_order,
                                        &feature_value) == RT_TRUE) &&
       (cycle_loop_feature_value_matches(feature_value,
                                         context->feature_lower_limit,
                                         context->feature_upper_limit) == RT_TRUE)) {
        rt_kprintf("%s uart[%d] addr[%d] matched protocol[%d] at feature row[%d], feature[%u], range[%u, %u]\n", get_char_time(), context->uart_no, context->slave_addr, context->protocol_index, context->feature_index, (unsigned int)feature_value, (unsigned int)context->feature_lower_limit, (unsigned int)context->feature_upper_limit);
        /* 识别成功后立即写入档案并保存Flash，无论保存结果如何都结束本轮识别。 */
        if(cycle_loop_add_matched_archive(context) == RT_TRUE) {
            cycle_loop_sleep_uart(context); /* 建档成功：端口交由周期抄读，删档后保持休眠，仅重新上电才恢复自动识别。 */
        }
        else {
            rt_kprintf("%s uart[%d] matched device archive creation failed\n", get_char_time(), context->uart_no);
            cycle_loop_idle_uart(context, rt_tick_get()); /* 建档失败：本轮结束，空闲期后继续识别。 */
        }
        return;
    }

    rt_kprintf("%s uart[%d] protocol[%d] at feature row[%d], feature[%u] is outside range[%u, %u]\n", get_char_time(), context->uart_no, context->protocol_index, context->feature_index, (unsigned int)feature_value, (unsigned int)context->feature_lower_limit, (unsigned int)context->feature_upper_limit);
    cycle_loop_advance_protocol(context); /* 合法响应但特征不匹配时立即测试特征表下一行。 */
}

/* 根据当前阶段把邮箱中的响应交给固定探测解析器或协议特征解析器。 */
static void cycle_loop_handle_response(Cycle_Loop_Uart_Context_t *context)
{
    uint8_t frame[CYCLE_LOOP_RX_FRAME_SIZE]; /* 从端口邮箱复制出的完整响应报文。 */
    uint16_t frame_len = cycle_loop_take_rx_frame(context, frame); /* 当前响应报文的有效长度。 */

    /* 固定探测阶段使用固定03功能码响应解析逻辑。 */
    if(context->phase == CYCLE_LOOP_PHASE_PROBE) {
        cycle_loop_handle_probe_response(context, frame, frame_len);
    }
    /* 特征识别阶段使用当前协议的特征响应解析逻辑。 */
    else {
        cycle_loop_handle_feature_response(context, frame, frame_len);
    }
}

/* 每次最多推进一个状态，保证一个串口等待响应时另外两个串口仍能继续打印。 */
static void cycle_loop_process_uart(Cycle_Loop_Uart_Context_t *context,
                                    rt_tick_t now)
{
    /* 根据当前状态只推进状态机的一步，避免单个串口长时间占用线程。 */
    switch(context->state) {
    case CYCLE_LOOP_SCAN_READY:
        /* 固定探测阶段发送地址探测请求。 */
        if(context->phase == CYCLE_LOOP_PHASE_PROBE) {
            cycle_loop_send_probe_request(context);
        }
        /* 特征识别阶段发送当前有效协议的特征寄存器请求。 */
        else {
            cycle_loop_send_feature_request(context);
        }
        break;

    case CYCLE_LOOP_SCAN_WAIT_RESPONSE:
        /* 已收到完整报文时立即解析，不再计算本次请求是否超时。 */
        if(context->rx_ready == RT_TRUE) {
            /* 收到任意完整帧即结束本次超时等待，解析结果负责决定下一地址或下一协议。 */
            cycle_loop_handle_response(context);
        }
        /* 使用无符号tick差值可兼容rt_tick_get()计数自然回绕。 */
        else if((rt_tick_t)(now - context->request_tick) >=
                CYCLE_LOOP_RESPONSE_TIMEOUT_TICKS) {
            /* 固定探测超时后增加Modbus地址，地址10超时后本轮结束进入空闲期。 */
            if(context->phase == CYCLE_LOOP_PHASE_PROBE) {
                cycle_loop_advance_probe_addr(context);
            }
            /* 特征识别超时后保留设备地址，只切换到下一条有效协议。 */
            else {
                cycle_loop_advance_protocol(context);
            }
        }
        break;

    case CYCLE_LOOP_SCAN_IDLE:
        /* 空闲期以进入时刻为起点计算，被透传占用顺延时实际空闲时间会超过10秒。 */
        if((rt_tick_t)(now - context->idle_tick) >= CYCLE_LOOP_IDLE_TICKS) {
            cycle_loop_restart_uart(context); /* 空闲期满，从地址1开始下一轮识别。 */
        }
        break;

    case CYCLE_LOOP_SCAN_SLEEPING:
    default:
        break;
    }
}

/* 只启动空闲端口的识别状态机，已有有效档案占用的端口进入休眠。 */
static uint8_t Inv_Archive_Idle_Uarts(void)
{
    uint8_t index;                     /* 当前正在初始化的物理扫描端口下标。 */
    uint8_t scan_count = 0U;           /* 没有被有效档案占用的端口数量。 */

    rt_memset(g_scan_uarts, 0, sizeof(g_scan_uarts));

    /* 三个物理串口分别判断对应档案端口是否空闲。 */
    for(index = 0U; index < CYCLE_LOOP_SCAN_PORT_COUNT; ++index) {
        /* 扫描上下文只保存串口号，写档案时再通过映射函数查询档案端口。 */
        g_scan_uarts[index].uart_no = g_scan_port_map[index].uart_no;
        g_scan_uarts[index].phase = CYCLE_LOOP_PHASE_PROBE;
        g_scan_uarts[index].slave_addr = CYCLE_LOOP_SCAN_ADDR_FIRST;

        /* 端口已有有效档案时休眠，运行期档案被删除后保持休眠，只有重新上电才重新判定。 */
        if(Inv_Archive_Port_Is_Occupied(g_scan_port_map[index].archive_port) != 0U) {
            g_scan_uarts[index].state = CYCLE_LOOP_SCAN_SLEEPING;
            rt_kprintf("%s uart[%d] port[%d] already has an archive, device scan skipped\n", get_char_time(), g_scan_port_map[index].uart_no, g_scan_port_map[index].archive_port);
        }
        /* 端口没有有效档案时启动独立的自动识别状态机。 */
        else {
            g_scan_uarts[index].state = CYCLE_LOOP_SCAN_READY;
            ++scan_count;
            rt_kprintf("%s uart[%d] port[%d] is free, device scan started\n", get_char_time(), g_scan_port_map[index].uart_no, g_scan_port_map[index].archive_port);
        }
    }

    rt_kprintf("%s scan all inv archive ports, found %d free ports\n", get_char_time(), scan_count);

    return scan_count;
}

rt_err_t cycle_loop_rx_frame(uint16_t uart_no,
                             const uint8_t *frame,
                             uint16_t frame_len)
{
    Cycle_Loop_Uart_Context_t *context; /* 串口编号对应的自动识别上下文。 */
    rt_base_t level;                    /* 写入接收邮箱时保存的中断状态。 */

    /* 报文指针为空、长度为0或超过接收邮箱容量时拒绝接收。 */
    if((frame == RT_NULL) || (frame_len == 0U) ||
       (frame_len > CYCLE_LOOP_RX_FRAME_SIZE)) {
        return -RT_EINVAL;
    }

    context = cycle_loop_find_uart(uart_no);

    /* 非扫描串口或当前没有等待响应时，不允许向状态机提交报文。 */
    if((context == RT_NULL) ||
       (context->state != CYCLE_LOOP_SCAN_WAIT_RESPONSE)) {
        return -RT_EBUSY;               /* 非扫描端口或非等待状态不接收响应。 */
    }

    level = rt_hw_interrupt_disable();

    /* 上一帧尚未处理时禁止覆盖单帧邮箱。 */
    if(context->rx_ready == RT_TRUE) {
        rt_hw_interrupt_enable(level);
        return -RT_EBUSY;               /* 旧响应未处理时禁止覆盖单帧邮箱。 */
    }

    rt_memcpy(context->rx_frame, frame, frame_len);
    context->rx_frame_len = frame_len;
    context->rx_ready = RT_TRUE;
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

/* 长期统一推进三个端口的自动识别与周期抄读，每个端口结束识别后独立交接。 */
void cycle_loop_thread_entry(void *parameter)
{
    uint8_t index;                     /* 每轮正在推进的自动识别端口下标。 */

    RT_UNUSED(parameter);

    /* 无论存档count为何值都重新校验有效槽位，防止协议库变化后档案仍被误用。 */
    Inv_Archive_Validate_Protocols();
    Inv_Data_Init(); /* 上电只初始化一次，端口切换时不能清除其他端口的实时数据和事务。 */
    Inv_Archive_Idle_Uarts(); /* 根据有效档案占用情况启动所有空闲端口的自动识别。 */

    /* 识别端口也开放调度，透传只经Inv_Data_Cycle_Gap_Step推进；无档案时抄读与控制自然不产生请求。 */
    for(index = 0U; index < CYCLE_LOOP_SCAN_PORT_COUNT; ++index) {
        Inv_Data_Enable_Port(g_scan_uarts[index].uart_no);
    }

    /* 识别与抄读统一长期调度，空档案时也不退出，以支持后续手动建档。 */
    while(1) {
        rt_tick_t now = rt_tick_get(); /* 本轮三个端口共用同一个系统tick快照。 */

        /* 顺序推进三个独立状态机，不会等待前一个串口超时后才处理下一个串口。 */
        for(index = 0U; index < CYCLE_LOOP_SCAN_PORT_COUNT; ++index) {
            Cycle_Loop_Uart_Context_t *context = &g_scan_uarts[index]; /* 当前物理端口的识别事务上下文。 */
            rt_bool_t was_waiting_response; /* 本轮进入前是否正在等待一项识别回复。 */
            rt_bool_t port_occupied; /* 当前端口是否已被有效档案占用。 */

            port_occupied = (Inv_Archive_Port_Is_Occupied(g_scan_port_map[index].archive_port) != 0U) ? RT_TRUE : RT_FALSE;

            /* 识别中或空闲期出现人工档案时立即休眠，避免与周期抄读争用同一串口。 */
            if((port_occupied == RT_TRUE) &&
               ((context->state == CYCLE_LOOP_SCAN_READY) || (context->state == CYCLE_LOOP_SCAN_IDLE))) {
                cycle_loop_sleep_uart(context);
            }
            /* 休眠端口档案被删除后保持休眠：端口继续交由周期抄读和透传，本上电周期内不再自动识别。 */
            if((port_occupied == RT_FALSE) && (context->state == CYCLE_LOOP_SCAN_SLEEPING)) {
                if(context->suspend_logged == RT_FALSE) { /* 每只打一次，避免10ms节拍刷屏。 */
                    context->suspend_logged = RT_TRUE;
                    rt_kprintf("%s uart[%d] port[%d] archive removed, device scan suspended until reboot\n", get_char_time(), g_scan_port_map[index].uart_no, g_scan_port_map[index].archive_port);
                }
            }

            /* 休眠端口不推进识别；等待响应时也必须进入，否则收帧和1秒超时会被永久跳过。 */
            if(context->state != CYCLE_LOOP_SCAN_SLEEPING) {
                was_waiting_response = (context->state == CYCLE_LOOP_SCAN_WAIT_RESPONSE) ? RT_TRUE : RT_FALSE;
                /* 仅在识别没有在途事务时允许透传抢线，避免透传把识别超时饿死。 */
                if((was_waiting_response != RT_TRUE) &&
                   (Inv_Data_Cycle_Gap_Step(context->uart_no, now) == RT_TRUE)) {
                    continue;
                }
                if(context->state == CYCLE_LOOP_SCAN_READY) {
                    Inv_Forward_Consume_Allowance(context->uart_no); /* 即将发送下一识别请求，未使用机会到此结束。 */
                }
                cycle_loop_process_uart(context, now);
                /* 识别事务（收帧或超时）在本拍结束时，才向透传发放一次机会。 */
                if((was_waiting_response == RT_TRUE) &&
                   (context->state != CYCLE_LOOP_SCAN_WAIT_RESPONSE)) {
                    Inv_Forward_Allow(context->uart_no);
                }
            }
            if(context->state == CYCLE_LOOP_SCAN_SLEEPING) { /* 休眠端口交由周期抄读，已有档案的端口从首轮开始抄读。 */
                Inv_Data_Enable_Port(context->uart_no);
            }
            /* 识别态（就绪、等待、空闲）独占本端口线路，抄读侧只收尾不发新请求；休眠交接后才放开。 */
            Inv_Data_Set_Scan_Active(context->uart_no,
                                     (context->state == CYCLE_LOOP_SCAN_SLEEPING) ? RT_FALSE : RT_TRUE);
        }

        Inv_Data_Poll_Step(now); /* 只处理已开放端口的周期读写，识别中端口不会发送控制或抄读请求。 */
        rt_thread_mdelay(CYCLE_LOOP_THREAD_POLL_MS); /* 每轮休眠10ms释放CPU，各端口等待均不阻塞调度。 */
    }
}
