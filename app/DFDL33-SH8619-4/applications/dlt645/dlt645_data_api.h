#ifndef __DLT645_DATA_API_H__
#define __DLT645_DATA_API_H__

#include <stdint.h>
#include <rtthread.h>

/* 点表权限使用位标志，便于在统一分发入口直接检查读写能力。 */
typedef enum
{
    DLT645_ACCESS_READ  = 1U << 0, /* 该数据标识允许主站使用读数据命令抄读。 */
    DLT645_ACCESS_WRITE = 1U << 1, /* 该数据标识允许主站使用写数据命令设置。 */
} Dlt645AccessTypeDef;

/* 描述点表数据在执行统一加减0x33之外所采用的业务编码格式。 */
typedef enum
{
    DLT645_CODEC_BCD = 0,       /* 无符号压缩BCD，低地址字节表示低位十进制数。 */
    DLT645_CODEC_SBCD,          /* 最高有效字节的最高位携带正负符号的压缩BCD。 */
    DLT645_CODEC_ASCII,         /* 按规范规定长度传输的ASCII字符数据。 */
    DLT645_CODEC_RAW,           /* 不做数值转换、按原始字节组织的数据。 */
    DLT645_CODEC_CUSTOM,        /* 日期、档案或混合数据块等由点处理函数自行编解码。 */
    DLT645_CODEC_BLE_MONITOR,   /* 蓝牙监听开关：读写均为1字节状态，由点处理函数自行编解码。 */
} Dlt645CodecTypeDef;

/* 描述数据标识最低字节DI0的选择器含义，多个能力可通过按位或组合。 */
typedef enum
{
    DLT645_SELECTOR_NONE   = 0,       /* DI0是固定数据标识的一部分，不表示设备编号。 */
    DLT645_SELECTOR_DEVICE = 1U << 0, /* DI0允许取01～0C，分别选择逆变器1～12。 */
    DLT645_SELECTOR_ALL    = 1U << 1, /* DI0允许取FF，表示读取或设置全部逆变器。 */
    DLT645_SELECTOR_PROTOCOL = 1U << 2, /* DI0允许取01～64，分别选择协议库1～100槽位。 */
} Dlt645SelectorTypeDef;

struct Dlt645PointTypeDef; /* 提前声明点描述结构，供下方回调函数类型引用。 */

/* 读取回调把业务数据写入未加0x33的data，并通过data_len返回实际数据字节数。 */
typedef rt_err_t (*Dlt645ReadHandler)(const struct Dlt645PointTypeDef *point,
                                     uint32_t id,
                                     uint8_t *data,
                                     uint16_t capacity,
                                     uint16_t *data_len);
/* 写入回调接收解析层已经减0x33并移除安全字段后的实际写数据。 */
typedef rt_err_t (*Dlt645WriteHandler)(const struct Dlt645PointTypeDef *point,
                                      uint32_t id,
                                      const uint8_t *data,
                                      uint16_t data_len,
                                      uint8_t *response,
                                      uint16_t response_capacity,
                                      uint16_t *response_len);

/* 描述一个645数据标识的匹配方式、权限、编码、范围以及对应业务数据接口。 */
typedef struct Dlt645PointTypeDef
{
    uint32_t id;               /* 点表基准数据标识，动态设备点通常把DI0配置为00。 */
    uint32_t mask;             /* 数据标识匹配掩码，掩码为0的位不参与查表比较。 */
    uint8_t access;            /* Dlt645AccessTypeDef按位组合得到的读写权限。 */
    uint8_t codec;             /* Dlt645CodecTypeDef定义的数据编码方式。 */
    uint8_t selector;          /* Dlt645SelectorTypeDef按位组合得到的DI0取值范围。 */
    uint16_t data_len;         /* 写入数据固定长度，读取时作为该点预期数据长度。 */
    int32_t scale;             /* 定点数倍率，例如XXX.X对应10，当前运行状态对应1。 */
    int32_t write_min;         /* 写入值完成解码并除以倍率后的允许下限。 */
    int32_t write_max;         /* 写入值完成解码并除以倍率后的允许上限。 */
    Dlt645ReadHandler read;    /* 读取处理函数，只生成未加0x33的纯数据域。 */
    Dlt645WriteHandler write;  /* 写入处理函数，负责校验业务值并提交实际控制。 */
    const char *name;          /* 用于运行日志和问题定位的点表英文名称。 */
} Dlt645PointTypeDef;

/* 获取协议转换单元A相电压，返回值单位为0.1V，当前使用默认值并预留真实采样接口替换位置。 */
uint16_t dlt645_get_converter_phase_a_voltage(void);

/* 读取04000D00电压校准系数，回复4字节单精度浮点小端数据。 */
rt_err_t dlt645_read_voltage_calibration(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取本机三相电压块，A相为XXX.X BCD，B、C相为全FF无效值。 */
rt_err_t dlt645_read_converter_voltage_block(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取协议转换单元单相测量数据块，已有总/A相字段回零，未配置的B、C相字段返回全FF。 */
rt_err_t dlt645_read_converter_single_phase_zero_block(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取协议转换单元A相电压并编码为规范要求的两字节XXX.X BCD。 */
rt_err_t dlt645_read_converter_phase_a_voltage(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 为规范要求暂时固定回零的数据标识生成点表指定长度的全零业务数据。 */
rt_err_t dlt645_read_zero_data(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 为当前无匹配记录的负荷记录查询生成仅含数据标识的正常空应答。 */
rt_err_t dlt645_read_empty_data(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取04800001厂家软件版本号，使用app_firmware_ver_ascll生成固定32字节零填充ASCII数据。 */
rt_err_t dlt645_read_firmware_version(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取协议转换单元位置信息，依次返回经度、纬度和高度共11字节BCD数据。 */
rt_err_t dlt645_read_location(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 写入协议转换单元位置信息，校验经纬度范围后更新配置并保存到Flash。 */
rt_err_t dlt645_write_location(const Dlt645PointTypeDef *point,
                               uint32_t id,
                               const uint8_t *data,
                               uint16_t data_len,
                               uint8_t *response,
                               uint16_t response_capacity,
                               uint16_t *response_len);

/* 读取04000800～04000806对应有线串口的波特率和校验格式，波特率按四字节小端原始整数返回。 */
rt_err_t dlt645_read_serial_parameter(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 写入04000800～04000806对应有线串口的波特率和校验格式，保存后等待人工重启生效。 */
rt_err_t dlt645_write_serial_parameter(const Dlt645PointTypeDef *point,
                                       uint32_t id,
                                       const uint8_t *data,
                                       uint16_t data_len,
                                       uint8_t *response,
                                       uint16_t response_capacity,
                                       uint16_t *response_len);

/* 读取04000900全局逆变器周期抄读间隔，按两字节低字节在前BCD秒数返回。 */
rt_err_t dlt645_read_poll_interval(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 写入04000900全局逆变器周期抄读间隔，有效范围0或5～3600秒并立即保存。 */
rt_err_t dlt645_write_poll_interval(const Dlt645PointTypeDef *point,
                                    uint32_t id,
                                    const uint8_t *data,
                                    uint16_t data_len,
                                    uint8_t *response,
                                    uint16_t response_capacity,
                                    uint16_t *response_len);

/* 读取04000E00蓝牙监听状态：固定返回1字节监听状态(00关闭/01监听中)。 */
rt_err_t dlt645_read_ble_monitor(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 写入04000E00蓝牙监听状态：01开启监听并重新计时，00关闭监听，其余取值按写值错误处理。 */
rt_err_t dlt645_write_ble_monitor(const Dlt645PointTypeDef *point,
                                  uint32_t id,
                                  const uint8_t *data,
                                  uint16_t data_len,
                                  uint8_t *response,
                                  uint16_t response_capacity,
                                  uint16_t *response_len);

/* 读取04E63002电压越限事件触发限值，返回2字节NNN.N限值和3字节NNNNNN持续时间。 */
rt_err_t dlt645_read_volt_limit(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 写入04E63002电压越限事件触发限值，限值1～9999、持续时间0～999999，保存后立即生效。 */
rt_err_t dlt645_write_volt_limit(const Dlt645PointTypeDef *point,
                                 uint32_t id,
                                 const uint8_t *data,
                                 uint16_t data_len,
                                 uint8_t *response,
                                 uint16_t response_capacity,
                                 uint16_t *response_len);

/* 读取04E63001光伏逆变器通信异常事件触发限值，返回起始/结束hhmmss各3字节、间隔2字节、日最大次数1字节。 */
rt_err_t dlt645_read_comm_err_limit(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 写入04E63001光伏逆变器通信异常事件触发限值，四项参数校验通过后整体更新并保存。 */
rt_err_t dlt645_write_comm_err_limit(const Dlt645PointTypeDef *point,
                                     uint32_t id,
                                     const uint8_t *data,
                                     uint16_t data_len,
                                     uint8_t *response,
                                     uint16_t response_capacity,
                                     uint16_t *response_len);

/* 处理04000A00～04000D00写1命令，分别执行设备重启、清除全部事件、恢复出厂设置和受理电压校准。 */
rt_err_t dlt645_write_device_action(const Dlt645PointTypeDef *point,
                                    uint32_t id,
                                    const uint8_t *data,
                                    uint16_t data_len,
                                    uint8_t *response,
                                    uint16_t response_capacity,
                                    uint16_t *response_len);

/* 五类调节与开关机写请求的逐台处理状态，事件记录通过它判断本次是否真的下发了调控。
 * 取值含义：00已下发成功、01写入全FF未执行调节、02下发或响应失败、03协议未配置该功能、
 * 04数据非法、内部异常或目标槽位没有档案（单控与全控口径一致，都返回本值）。 */
typedef enum Dlt645ControlStatus
{
    DLT645_CONTROL_STATUS_SUCCESS = 0x00U,
    DLT645_CONTROL_STATUS_NOT_CONTROLLED = 0x01U,
    DLT645_CONTROL_STATUS_FAILED = 0x02U,
    DLT645_CONTROL_STATUS_UNSUPPORTED = 0x03U,
    DLT645_CONTROL_STATUS_OTHER = 0x04U
} Dlt645ControlStatusTypeDef;

/* 读取指定逆变器或全部逆变器的三相电压数据块。 */
rt_err_t dlt645_read_voltage(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);
/* 读取指定逆变器或全部逆变器的三相电流数据块。 */
rt_err_t dlt645_read_current(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);
/* 读取指定逆变器或全部逆变器的总、A、B、C相有功功率数据块。 */
rt_err_t dlt645_read_active_power(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);
/* 读取指定逆变器或全部逆变器的总、A、B、C相无功功率数据块。 */
rt_err_t dlt645_read_reactive_power(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);
/* 读取指定逆变器或全部逆变器的总、A、B、C相功率因数数据块。 */
rt_err_t dlt645_read_power_factor(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);
/* 按电压、电流、有功、无功和功率因数顺序读取指定逆变器的全部变量。 */
rt_err_t dlt645_read_all_variables(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取指定逆变器或全部逆变器的额定有功功率Pn。 */
rt_err_t dlt645_read_Pn(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);
/* 读取指定逆变器或全部逆变器的额定无功功率Qn。 */
rt_err_t dlt645_read_Qn(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取指定逆变器或全部逆变器的输出类型，00表示单相、01表示三相。 */
rt_err_t dlt645_read_output_type(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取指定逆变器或全部逆变器的日发电量，数据格式为XXXXXX.XX kWh。 */
rt_err_t dlt645_read_daily_energy(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取当前有效光伏逆变器档案数量，返回范围0～12的一字节BCD。 */
rt_err_t dlt645_read_archive_count(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取DI0指定的光伏逆变器档案，无效档案返回固定36字节全FF。 */
rt_err_t dlt645_read_archive(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 写入或修改DI0指定的光伏逆变器档案，写入成功后需人工重启使全部运行状态重新初始化。 */
rt_err_t dlt645_write_archive(const Dlt645PointTypeDef *point,
                              uint32_t id,
                              const uint8_t *data,
                              uint16_t data_len,
                              uint8_t *response,
                              uint16_t response_capacity,
                              uint16_t *response_len);

/* 读取RAM中有效协议库总数，固定返回一字节无符号整数。 */
rt_err_t dlt645_read_protocol_count(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 读取DI0指定的268字节协议库槽位，无效槽位返回全FF。 */
rt_err_t dlt645_read_protocol(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 临时写入DI0指定的268字节协议库槽位，重启后恢复默认协议库。 */
rt_err_t dlt645_write_protocol(const Dlt645PointTypeDef *point, uint32_t id, const uint8_t *data, uint16_t data_len, uint8_t *response, uint16_t response_capacity, uint16_t *response_len);

/* 从实时数据中心读取指定逆变器运行状态并编码为规范规定的单字节BCD。 */
rt_err_t dlt645_read_run_state(const Dlt645PointTypeDef *point,
                               uint32_t id,
                               uint8_t *data,
                               uint16_t capacity,
                               uint16_t *data_len);

/* 校验运行状态写入值并通过逆变器控制队列同步取得最终执行结果。 */
rt_err_t dlt645_write_run_state(const Dlt645PointTypeDef *point,
                                uint32_t id,
                                const uint8_t *data,
                                uint16_t data_len,
                                uint8_t *response,
                                uint16_t response_capacity,
                                uint16_t *response_len);

/* 读取五类逆变器调节设定值，空档案、不支持或缓存无效时使用全FF占位。 */
rt_err_t dlt645_read_control_value(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 写入五类调节设定值，逐台执行并汇总，标准应答不携带12台结果。 */
rt_err_t dlt645_write_control_value(const Dlt645PointTypeDef *point,
                                    uint32_t id,
                                    const uint8_t *data,
                                    uint16_t data_len,
                                    uint8_t *response,
                                    uint16_t response_capacity,
                                    uint16_t *response_len);

/* 读取有功功率数值或百分比时段控制，单台和全量均保留独立的两个时段。 */
rt_err_t dlt645_read_time_control(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len);

/* 写入接收当天执行一次的有功功率数值或百分比时段控制。 */
rt_err_t dlt645_write_time_control(const Dlt645PointTypeDef *point,
                                   uint32_t id,
                                   const uint8_t *data,
                                   uint16_t data_len,
                                   uint8_t *response,
                                   uint16_t response_capacity,
                                   uint16_t *response_len);

/*开关机次数*/
rt_err_t dlt645_read_switch_event_count(const Dlt645PointTypeDef *point, uint32_t id,
                                        uint8_t *data, uint16_t capacity, uint16_t *data_len);

rt_err_t dlt645_read_switch_event_record(const Dlt645PointTypeDef *point, uint32_t id,
                                         uint8_t *data, uint16_t capacity, uint16_t *data_len);

rt_err_t dlt645_read_p_ctrl_event_count(const Dlt645PointTypeDef *point, uint32_t id,
                                        uint8_t *data, uint16_t capacity, uint16_t *data_len);

rt_err_t dlt645_read_power_ctrl_event_record(const Dlt645PointTypeDef *point, uint32_t id,
                                             uint8_t *data, uint16_t capacity, uint16_t *data_len);

rt_err_t dlt645_read_power_factor_count(const Dlt645PointTypeDef *point, uint32_t id,
                                        uint8_t *data, uint16_t capacity, uint16_t *data_len);

rt_err_t dlt645_read_power_factor_record(const Dlt645PointTypeDef *point, uint32_t id,
                                         uint8_t *data, uint16_t capacity, uint16_t *data_len);

rt_err_t dlt645_read_volt_over_limit_count(const Dlt645PointTypeDef *point, uint32_t id,
                                           uint8_t *data, uint16_t capacity, uint16_t *data_len);

rt_err_t dlt645_read_volt_over_limit_record(const Dlt645PointTypeDef *point, uint32_t id,
                                            uint8_t *data, uint16_t capacity, uint16_t *data_len);

rt_err_t dlt645_read_comm_err_count(const Dlt645PointTypeDef *point, uint32_t id,
                                    uint8_t *data, uint16_t capacity, uint16_t *data_len);

rt_err_t dlt645_read_comm_err_record(const Dlt645PointTypeDef *point, uint32_t id,
                                     uint8_t *data, uint16_t capacity, uint16_t *data_len);

#endif /* __DLT645_DATA_API_H__ */
