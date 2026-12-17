#include "dlt645_data_api.h"

#include <stdint.h>
#include <math.h>
#include <rtthread.h>

#include "ble_link.h"
#include "inv_data.h"
#include "inverter_protocol_library.h"
#include "ctu_cfg.h"
#include "event_deal.h"
#include "sys.h"
#include "time_ctrl.h"
#include "time_ctrl_init.h"
#include "user_iwdg.h"
#include "user_rtc.h"
#include "voltage_acq.h"
#include "event_data_deal.h"

#define DLT645_VARIABLE_ALL_SELECTOR  0xFFU /* DI0等于FF时按档案顺序返回全部12台逆变器。 */
#define DLT645_VOLTAGE_LEN            6U    /* 三相电压各占2字节，单台合计6字节。 */
#define DLT645_CURRENT_LEN            9U    /* 三相电流各占3字节，单台合计9字节。 */
#define DLT645_POWER_LEN              16U   /* 总、A、B、C相功率各占4字节，单台合计16字节。 */
#define DLT645_POWER_FACTOR_LEN       8U    /* 总、A、B、C相功率因数各占2字节，单台合计8字节。 */
#define DLT645_ALL_VARIABLE_LEN       55U   /* 五组变量按规范顺序拼接后的单台总长度。 */
#define DLT645_ARCHIVE_ADDRESS_OFFSET 0U    /* 档案数据块第1字节为Modbus地址。 */
#define DLT645_ARCHIVE_NAME_OFFSET    1U    /* Modbus地址之后为固定32字节厂家名称。 */
#define DLT645_ARCHIVE_VERSION_OFFSET 33U   /* 厂家名称之后为低字节在前的16位规约版本。 */
#define DLT645_ARCHIVE_PORT_OFFSET    35U   /* 档案数据块最后1字节为接入端口号。 */
#define DLT645_CONVERTER_VOLTAGE_DEFAULT 2200U /* 临时A相电压为220.0V，内存单位固定为0.1V。 */
#define DLT645_LOCATION_DATA_LEN       11U      /* 位置信息由4字节经度、4字节纬度和3字节高度组成。 */
#define DLT645_LONGITUDE_MAX           1800000U /* 经度格式XXXX.XXXX，业务有效范围限制为0～180.0000度。 */
#define DLT645_LATITUDE_MAX             900000U /* 纬度格式XXXX.XXXX，业务有效范围限制为0～90.0000度。 */
#define DLT645_ALTITUDE_MAX             999999U /* 高度格式XXXX.XX，三字节BCD最大表示9999.99米。 */
#define DLT645_SERIAL_PARAMETER_LEN          5U /* 串口参数由4字节小端波特率和1字节校验格式组成。 */
#define DLT645_POLL_INTERVAL_LEN             2U /* 0或5～3600秒需要两字节低字节在前BCD才能完整表示。 */
#define DLT645_POLL_INTERVAL_MIN             5U /* 全局周期抄读间隔最小允许5秒。 */
#define DLT645_POLL_INTERVAL_MAX          3600U /* 全局周期抄读间隔最大允许3600秒。 */
#define DLT645_BLE_MONITOR_LEN               1U /* 蓝牙监听状态只占1字节，读回复和写请求长度相同。 */
#define DLT645_BLE_MONITOR_STATE_LEN         1U /* 监听状态只占1字节，取值00或01。 */
#define DLT645_VOLT_LIMIT_LEN                5U /* 电压越限触发限值由2字节限值和3字节持续时间组成。 */
#define DLT645_VOLT_LIMIT_VALUE_LEN          2U /* 越限条件发生限值格式NNN.N，与电压变量同为0.1V单位两字节BCD。 */
#define DLT645_VOLT_LIMIT_VALUE_MIN          1U /* 限值为0时越限比较恒成立且回差恒不满足，因此禁止配置为0。 */
#define DLT645_VOLT_LIMIT_VALUE_MAX       9999U /* NNN.N两字节BCD最大表示999.9V。 */
#define DLT645_VOLT_LIMIT_DELAY_LEN          3U /* 越限条件判定持续时间格式NNNNNN，单位为秒。 */
#define DLT645_VOLT_LIMIT_DELAY_MAX     999999U /* NNNNNN三字节BCD最大表示999999秒。 */
#define DLT645_COMM_LIMIT_LEN                9U /* 通信异常触发限值由2个3字节时间、1个2字节间隔和1个1字节次数组成。 */
#define DLT645_COMM_LIMIT_TIME_LEN           3U /* 监测起始时间和结束时间格式hhmmss，各占3字节BCD。 */
#define DLT645_COMM_LIMIT_INTERVAL_LEN       2U /* 监测间隔格式NNNN，占2字节BCD，单位秒。 */
#define DLT645_COMM_LIMIT_COUNT_LEN          1U /* 日发生最大次数格式NN，占1字节BCD。 */
#define DLT645_COMM_TIME_MAX             235959U /* hhmmss六位BCD最大合法时刻23:59:59。 */
#define DLT645_COMM_START_SECONDS_MAX     86399U /* 监测起始时间在内存中以一天内秒数保存，最大23:59:59。 */
#define DLT645_COMM_END_SECONDS_MAX       86399U /* 监测结束时间在内存中以一天内秒数保存，最大23:59:59。 */
#define DLT645_COMM_INTERVAL_MAX           9999U /* NNNN为两字节BCD，每字节只存两位十进制数，因此上限是9999分钟而不是65535。 */
#define DLT645_COMM_COUNT_MAX                99U /* NN为一字节BCD，每字节只存两位十进制数，因此上限是99次而不是255。 */
#define DLT645_FIRMWARE_VERSION_LEN         32U /* 04800001厂家软件版本号固定占32字节ASCII。 */
#define DLT645_REALTIME_READ_TIMEOUT_MS   55000U /* 为主站60秒超时保留5秒组帧和发送余量。 */
#define DLT645_CONTROL_WAIT_TICKS          4000  /* 单台控制最多等待4秒（前置使能+实际控制两帧），FF逐台执行仍可控制在60秒内。 */
#define DLT645_CONTROL_VALUE_NONE  0xFFU /* 逐台调控值记录中表示本台未参与本次控制或值非法。 */
#define DLT645_CONTROL_VALUE_NONE_S32  INT32_MIN /* 五类调节逐台调控值记录中表示本台未参与本次控制或值非法。 */
#define DLT645_CONTROL_PERCENT_MAX (INV_CONTROL_PERCENT_MAX * 10) /* XXX.X格式下110.0%的定点上限，FF执行目标仍为100%。 */

/* 对单台或DI0=FF的全部档案顺序执行实时读，失败及未完成点保持无效。 */
static void dlt645_refresh_selected(uint32_t id, uint32_t point_mask)
{
    uint8_t selector = (uint8_t)id;
    uint8_t first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U);
    uint8_t archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U;
    rt_tick_t start_tick = rt_tick_get();
    rt_tick_t timeout_ticks = rt_tick_from_millisecond(DLT645_REALTIME_READ_TIMEOUT_MS);
    uint8_t offset;

    /* 整批发送前先排除所有旧缓存，确保截止时尚未执行的档案返回FF。 */
    for(offset = 0U; offset < archive_count; ++offset) {
        Inv_Data_Invalidate(first_archive + offset, point_mask);
    }

    for(offset = 0U; offset < archive_count; ++offset) {
        rt_tick_t elapsed = rt_tick_get() - start_tick;
        if(elapsed >= timeout_ticks) break;
        (void)Inv_Data_Refresh(first_archive + offset, point_mask, (int32_t)(timeout_ticks - elapsed));
    }
}

/* 读取RAM协议库的当前有效数量；协议库数量使用原始整数而不是BCD编码。 */
rt_err_t dlt645_read_protocol_count(const Dlt645PointTypeDef *point, uint32_t id,
                                    uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    RT_UNUSED(id); /* 04E701FE是固定数据标识，不使用DI0作为槽位下标。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) || (point->data_len != 1U) || (capacity < 1U)) /* 入口只执行一次必要的参数检查。 */
    {
        return -RT_EINVAL;
    }
    data[0] = Inv_Proto_Valid_Count(); /* 有效数量随临时协议写入实时变化，范围固定为0～100。 */
    *data_len = 1U;
    return RT_EOK;
}

/* 读取DI0指定的协议槽位，协议模块负责对无效槽位填充268字节FF。 */
rt_err_t dlt645_read_protocol(const Dlt645PointTypeDef *point, uint32_t id,
                              uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint16_t proto_number = (uint8_t)id; /* 分发层已将DI0限制为01～64，可直接作为1起始协议编号。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) || (point->data_len != INV_PROTO_SIZE) || (capacity < INV_PROTO_SIZE)) /* 完整协议必须一次容纳268字节。 */
    {
        return -RT_EINVAL;
    }
    if(Inv_Proto_Read_Wire(proto_number, data, capacity) != RT_EOK) /* 槽位读取失败时由645顶层返回无请求数据异常。 */
    {
        return -RT_ERROR;
    }
    *data_len = INV_PROTO_SIZE;
    return RT_EOK;
}

/* 校验并临时写入DI0指定协议槽位，标准写应答不携带额外业务数据。 */
rt_err_t dlt645_write_protocol(const Dlt645PointTypeDef *point, uint32_t id,
                               const uint8_t *data, uint16_t data_len,
                               uint8_t *response, uint16_t response_capacity,
                               uint16_t *response_len)
{
    RT_UNUSED(response); /* 协议库写入成功使用645标准无数据写应答。 */
    RT_UNUSED(response_capacity);
    if((point == RT_NULL) || (data == RT_NULL) || (response_len == RT_NULL) || (point->data_len != INV_PROTO_SIZE) || (data_len != INV_PROTO_SIZE)) /* 写请求必须完整携带单条协议。 */
    {
        return -RT_EINVAL;
    }
    *response_len = 0U; /* 明确禁止沿用上一次带状态写应答的数据长度。 */
    return Inv_Proto_Write_Wire((uint8_t)id, data, data_len); /* 成功后周期抄读立即使用该槽位的新内容，不执行Flash保存。 */
}

typedef enum Dlt645VariableType
{
    DLT645_VARIABLE_VOLTAGE = 0, /* 三相电压，目标格式XXX.X。 */
    DLT645_VARIABLE_CURRENT,     /* 三相电流，目标格式XXXX.XX。 */
    DLT645_VARIABLE_ACTIVE,      /* 总、A、B、C相有功功率，目标格式XXXX.XXXX。 */
    DLT645_VARIABLE_REACTIVE,    /* 总、A、B、C相无功功率，目标格式XXXX.XXXX。 */
    DLT645_VARIABLE_FACTOR,      /* 总、A、B、C相功率因数，目标格式X.XXX。 */
    DLT645_VARIABLE_ALL          /* 单台逆变器全部变量的组合数据块。 */
} Dlt645VariableTypeDef;

typedef enum Dlt645NominalPowerType
{
    DLT645_NOMINAL_POWER_PN = 0, /* 额定有功功率Pn。 */
    DLT645_NOMINAL_POWER_QN      /* 额定无功功率Qn。 */
} Dlt645NominalPowerTypeDef;

/* 计算10的指定次幂，协议配置小数位超过9时返回0表示配置不可转换。 */
static uint32_t dlt645_decimal_scale(uint8_t decimal_places)
{
    uint8_t index;       /* 当前已经累计的小数位数。 */
    uint32_t scale = 1U; /* 从10的0次幂开始逐位扩大倍率。 */

    if(decimal_places > 9U) /* int32_t定点数据不支持超过9位的小数倍率。 */
    {
        return 0U;
    }
    for(index = 0U; index < decimal_places; ++index)
    {
        scale *= 10U; /* 每增加一位小数，定点整数倍率扩大10倍。 */
    }
    return scale;
}

/* 将协议实时值的小数位统一换算为645点表要求的小数位，缩小时直接舍去最低位。 */
static rt_err_t dlt645_rescale_value(int32_t source, uint8_t source_decimals, uint8_t target_decimals, int32_t *target)
{
    uint32_t scale;       /* 源与目标小数位差对应的10次幂。 */
    int64_t scaled_value; /* 使用64位中间值防止扩大倍率时发生32位溢出。 */

    if(source_decimals == target_decimals) /* 小数位一致时不重复执行乘除运算。 */
    {
        *target = source;
        return RT_EOK;
    }
    scale = dlt645_decimal_scale((source_decimals > target_decimals) ?
                                 (source_decimals - target_decimals) :
                                 (target_decimals - source_decimals)); /* 只计算小数位差所需的倍率。 */
    if(scale == 0U) /* 非法协议小数位不能生成可信的645数据。 */
    {
        return -RT_EINVAL;
    }
    scaled_value = source;
    if(source_decimals > target_decimals) /* 源精度更高时缩小到点表规定的小数位。 */
    {
        scaled_value /= scale;
    }
    else /* 源精度更低时扩大定点整数以补足点表小数位。 */
    {
        scaled_value *= scale;
    }
    if((scaled_value > INT32_MAX) || (scaled_value < INT32_MIN)) /* 换算结果超出实时值表示范围时判定无效。 */
    {
        return -RT_EINVAL;
    }
    *target = (int32_t)scaled_value; /* 完成范围确认后再输出换算结果。 */
    return RT_EOK;
}

/* 将已按目标小数位缩放的整数编码为低字节在前的BCD，signed_value为真时最高位表示负号。 */
static rt_err_t dlt645_encode_bcd(int32_t value, uint8_t *data, uint8_t byte_len, rt_bool_t signed_value)
{
    uint8_t index;       /* 当前写入的BCD字节下标。 */
    uint64_t magnitude;  /* 数值绝对值，使用64位兼容INT32_MIN。 */
    uint64_t limit = 1U; /* 当前BCD字节数能够表达的十进制上限加1。 */

    if((!signed_value) && (value < 0)) /* 电压、电流和功率因数不允许编码负数。 */
    {
        return -RT_EINVAL;
    }
    magnitude = (value < 0) ? (uint64_t)(-(int64_t)value) : (uint64_t)value; /* 避免直接对INT32_MIN取负。 */
    for(index = 0U; index < byte_len; ++index)
    {
        limit *= 100U; /* 每个BCD字节增加两位十进制表示能力。 */
    }
    if((magnitude >= limit) || (signed_value && (magnitude >= (limit * 8U / 10U)))) /* 有符号BCD最高数字只能为0～7。 */
    {
        return -RT_EINVAL;
    }
    for(index = 0U; index < byte_len; ++index)
    {
        data[index] = (uint8_t)((magnitude % 10U) | (((magnitude / 10U) % 10U) << 4)); /* 每字节依次写入低位两位数字。 */
        magnitude /= 100U; /* 移除已经写入的两位十进制数字。 */
    }
    if(signed_value && (value < 0)) /* 负功率使用最高有效字节bit7携带符号。 */
    {
        data[byte_len - 1U] |= 0x80U;
    }
    return RT_EOK;
}

/* 获取协议转换单元A相电压，当前返回0.1V单位的默认值，后续在本函数内接入真实采样接口。 */
uint16_t dlt645_get_converter_phase_a_voltage(void)
{
    return getvoltage_rms();
//    return DLT645_CONVERTER_VOLTAGE_DEFAULT; /* 2200表示220.0V，调用方不需要再执行浮点换算。 */
}

/* 读取协议转换单元A相电压，02010100和06100101共用本接口及同一数据来源。 */
rt_err_t dlt645_read_converter_phase_a_voltage(const Dlt645PointTypeDef *point, uint32_t id,
                                               uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint16_t voltage = dlt645_get_converter_phase_a_voltage(); /* 取得单位为0.1V的协议转换单元A相电压。 */

    RT_UNUSED(id); /* 两个固定数据标识的数据格式相同，不需要在取值接口内区分。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != 2U) || (capacity < point->data_len)) /* 指针、点表长度和输出容量必须满足XXX.X两字节BCD要求。 */
    {
        return -RT_EINVAL;
    }
    if((voltage > 9999U) || (dlt645_encode_bcd(voltage, data, 2U, RT_FALSE) != RT_EOK)) /* XXX.X格式最多表示999.9V，越界值不能截断回复。 */
    {
        return -RT_EINVAL;
    }

    *data_len = point->data_len; /* 02010100和06100101均固定返回两字节业务数据。 */
    return RT_EOK;
}

/* 三相电压块复用单相取数和编码接口，不触发逆变器通信。 */
rt_err_t dlt645_read_converter_voltage_block(const Dlt645PointTypeDef *point, uint32_t id,
                                             uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    Dlt645PointTypeDef phase_a_point;
    uint16_t phase_a_len;

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != 6U) || (capacity < 6U)) {
        return -RT_EINVAL;
    }
    rt_memset(data, 0xFF, 6U); /* 未配置的B、C相保持无效，不以0V代替。 */
    phase_a_point = *point;
    phase_a_point.data_len = 2U;
    if(dlt645_read_converter_phase_a_voltage(&phase_a_point, id, data, capacity,
                                             &phase_a_len) != RT_EOK) {
        return -RT_ERROR;
    }
    *data_len = 6U;
    return RT_EOK;
}

/* 读取标准645变量类数据块：本机仅有总/A相槽位，B、C相按规范以整字段FF表示无效。 */
rt_err_t dlt645_read_converter_single_phase_zero_block(const Dlt645PointTypeDef *point, uint32_t id,
                                                       uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint16_t valid_len; /* 数据块中能够据实回复的总/A相字段总长度。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len == 0U) || (capacity < point->data_len))
    {
        return -RT_EINVAL;
    }

    switch(id)
    {
        case 0x0202FF00U: /* A、B、C相电流各3字节，本机仅A相有效。 */
        case 0x061002FFU: /* 负荷曲线A、B、C相电流数据块，本机仅A相有效。 */
            valid_len = 3U;
            if(point->data_len != 9U)
            {
                return -RT_EINVAL;
            }
            break;
        case 0x0203FF00U: /* 总及A、B、C相有功功率各3字节，本机总/A相有效。 */
        case 0x0204FF00U: /* 总及A、B、C相无功功率各3字节，本机总/A相有效。 */
        case 0x0205FF00U: /* 总及A、B、C相视在功率各3字节，本机总/A相有效。 */
        case 0x061003FFU: /* 负荷曲线总及A、B、C相有功功率数据块。 */
        case 0x061004FFU: /* 负荷曲线总及A、B、C相无功功率数据块。 */
            valid_len = 6U;
            if(point->data_len != 12U)
            {
                return -RT_EINVAL;
            }
            break;
        case 0x0206FF00U: /* 总及A、B、C相功率因数各2字节，本机总/A相有效。 */
        case 0x061005FFU: /* 负荷曲线总及A、B、C相功率因数数据块。 */
            valid_len = 4U;
            if(point->data_len != 8U)
            {
                return -RT_EINVAL;
            }
            break;
        default:
            return -RT_EINVAL;
    }

    rt_memset(data, 0xFF, point->data_len); /* 先将B、C相等未配置字段标记为无效。 */
    rt_memset(data, 0, valid_len); /* 当前没有实际数据源的总/A相字段按现有单项语义回零。 */
    *data_len = point->data_len;
    return RT_EOK;
}

/* 根据点表长度生成全零业务数据，供当前规范中没有实际数据来源的其他类数据标识复用。 */
rt_err_t dlt645_read_zero_data(const Dlt645PointTypeDef *point, uint32_t id,
                               uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    RT_UNUSED(id); /* 回零点不根据数据标识计算数值，长度完全由已经匹配的点表描述决定。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len == 0U) || (capacity < point->data_len)) /* 输出指针有效且缓冲区能够容纳点表规定长度时才允许填零。 */
    {
        return -RT_EINVAL;
    }

    rt_memset(data, 0, point->data_len); /* 这里生成减去0x33后的全零业务数据，顶层组帧时再统一加0x33。 */
    *data_len = point->data_len; /* 返回点表规定的固定业务数据长度，避免不同标识之间长度混用。 */
    return RT_EOK;
}

/* 返回零字节业务数据，顶层组帧后形成L=04H、数据域仅含DI的正常空应答。 */
rt_err_t dlt645_read_empty_data(const Dlt645PointTypeDef *point, uint32_t id,
                                uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    RT_UNUSED(id);       /* 固定数据标识已由点表完成精确匹配。 */
    RT_UNUSED(data);     /* 空应答不产生业务数据字节。 */
    RT_UNUSED(capacity); /* 空应答不占用业务数据缓冲区。 */

    if((point == RT_NULL) || (data_len == RT_NULL) || (point->data_len != 0U))
    {
        return -RT_EINVAL;
    }

    *data_len = 0U;
    return RT_EOK;
}

/* 读取04800001厂家软件版本号，将启动时生成的版本字符串组织为固定32字节零填充ASCII。 */
rt_err_t dlt645_read_firmware_version(const Dlt645PointTypeDef *point, uint32_t id,
                                      uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint16_t index; /* 当前复制的版本字符串字节下标，最大不超过协议规定的32字节。 */

    RT_UNUSED(id); /* 04800001是固定数据标识，不使用DI0选择档案或数据块。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != DLT645_FIRMWARE_VERSION_LEN) || (capacity < point->data_len)) /* 一次检查接口边界和固定32字节输出容量。 */
    {
        return -RT_EINVAL;
    }

    rt_memset(data, 0, point->data_len); /* 字符串有效内容之后统一补0x00，避免把静态缓冲区旧数据带入应答。 */
    for(index = 0U; index < point->data_len; ++index) /* 有界复制避免未来版本格式变化时越过32字节协议字段。 */
    {
        if(app_show_ver_ascll[index] == '\0') /* 遇到C字符串结束符后保留已经填好的零字节尾部。 */
        {
            break;
        }
        data[index] = (uint8_t)app_show_ver_ascll[index]; /* 版本号中的数字、点、空格和日期符号按原始ASCII上送。 */
    }

    *data_len = point->data_len; /* 无论实际字符串多长，04800001都固定返回32字节业务数据。 */
    return RT_EOK;
}

/* 编码一个实时数值，无效、溢出或格式不支持时按点表约定将该字段全部填FF。 */
static void dlt645_append_value(const Inv_RealtimeValue_t *source, uint8_t source_decimals,
                                uint8_t target_decimals, uint8_t byte_len, rt_bool_t signed_value, uint8_t *data)
{
    int32_t scaled_value; /* 完成源协议到645目标精度换算后的定点整数。 */

    if((source->valid == 0U) ||
       (dlt645_rescale_value(source->value, source_decimals, target_decimals, &scaled_value) != RT_EOK) ||
       (dlt645_encode_bcd(scaled_value, data, byte_len, signed_value) != RT_EOK)) /* 任一有效性或编码检查失败都不能返回旧值。 */
    {
        rt_memset(data, 0xFF, byte_len); /* FF明确表示本字段当前无有效数据。 */
    }
}

/* 读取当前有效光伏逆变器档案数量，并按规范编码为一字节低位BCD。 */
rt_err_t dlt645_read_archive_count(const Dlt645PointTypeDef *point, uint32_t id,
                                   uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t archive_count = g_inv_archive_lib.count; /* 档案保存和初始化流程已经根据valid数组维护有效档案数量。 */

    (void)id; /* 本接口仅处理固定数据标识04E62100，不需要解析设备选择器。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (capacity < point->data_len) || (point->data_len != 1U)) /* 首次接收的接口参数和点表长度必须满足单字节输出要求。 */
    {
        return -RT_EINVAL;
    }
    if(archive_count > INVERTER_ARCHIVE_MAX_COUNT) /* 持久化数量异常时禁止向主站返回超出规范范围的数据。 */
    {
        return -RT_EINVAL;
    }
    if(dlt645_encode_bcd(archive_count, data, 1U, RT_FALSE) != RT_EOK) /* 0～12必须能够编码成规范要求的NN格式。 */
    {
        return -RT_EINVAL;
    }

    *data_len = 1U; /* 光伏逆变器档案数量固定占一个BCD字节。 */
    return RT_EOK;
}

/* 判断完整档案数据块是否全部为FF，全FF档案当前不用于删除并应作为非法写入处理。 */
static rt_bool_t dlt645_archive_is_all_ff(const uint8_t *data)
{
    uint16_t index; /* 当前检查的档案数据块字节下标。 */

    for(index = 0U; index < INVERTER_ARCHIVE_WIRE_SIZE; ++index)
    {
        if(data[index] != 0xFFU) /* 任一字节不是FF即表示主站提交了具体档案内容。 */
        {
            return RT_FALSE;
        }
    }
    return RT_TRUE;
}

/* 将主站下发的固定32字节厂家字段规范化为协议库使用的零填充ASCII名称。 */
static rt_err_t dlt645_archive_normalize_name(const uint8_t *source,
                                              char target[INVERTER_ARCHIVE_BRAND_WIRE_SIZE])
{
    uint8_t source_len = INVERTER_ARCHIVE_BRAND_WIRE_SIZE; /* 首个结束符之前的厂家名称长度。 */
    uint8_t index;                                         /* 厂家字段扫描和复制下标。 */

    for(index = 0U; index < INVERTER_ARCHIVE_BRAND_WIRE_SIZE; ++index)
    {
        if((source[index] == 0x00U) || (source[index] == 0xFFU)) /* 00和FF均可作为固定长度厂家字符串的结束填充值。 */
        {
            source_len = index;
            break;
        }
        if((source[index] < 0x20U) || (source[index] > 0x7EU)) /* 厂家名称只接受可打印ASCII字符。 */
        {
            return -RT_EINVAL;
        }
    }
    while((source_len > 0U) && (source[source_len - 1U] == 0x20U)) /* 去除上位机可能补在名称末尾的空格。 */
    {
        --source_len;
    }
    if(source_len == 0U) /* 空厂家名称无法与有效协议库建立明确对应关系。 */
    {
        return -RT_EINVAL;
    }
    for(index = source_len; index < INVERTER_ARCHIVE_BRAND_WIRE_SIZE; ++index)
    {
        if((source[index] != 0x00U) && (source[index] != 0xFFU) && (source[index] != 0x20U)) /* 名称结束后只允许00、FF或空格填充。 */
        {
            return -RT_EINVAL;
        }
    }

    rt_memset(target, 0, INVERTER_ARCHIVE_BRAND_WIRE_SIZE); /* 协议库厂家名称统一使用零填充，保证固定长度比较稳定。 */
    rt_memcpy(target, source, source_len); /* 只复制规范化后的有效ASCII名称，不保留主站填充字节。 */
    return RT_EOK;
}

/* 读取DI0指定的固定档案槽位，有效档案按36字节字段顺序输出，无效档案输出全FF。 */
rt_err_t dlt645_read_archive(const Dlt645PointTypeDef *point, uint32_t id,
                             uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t archive_index = (uint8_t)id - 1U; /* 分发层已确认DI0为01～0C，此处转换为0～11槽位下标。 */
    const Inv_Archive_t *archive;             /* 当前请求档案槽位的只读结构地址。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != INVERTER_ARCHIVE_WIRE_SIZE) || (capacity < point->data_len)) /* 接口参数和点表长度必须能够容纳完整档案。 */
    {
        return -RT_EINVAL;
    }
    if(g_inv_archive_lib.valid[archive_index] != INVERTER_ARCHIVE_VALID) /* 无效槽位按规范返回固定36字节全FF。 */
    {
        rt_memset(data, 0xFF, INVERTER_ARCHIVE_WIRE_SIZE);
        *data_len = INVERTER_ARCHIVE_WIRE_SIZE;
        return RT_EOK;
    }

    archive = &g_inv_archive_lib.archives[archive_index]; /* 有效标志确认后再取得对应档案内容。 */
    data[DLT645_ARCHIVE_ADDRESS_OFFSET] = archive->mb_addr; /* Modbus地址按原始无符号字节传输。 */
    rt_memcpy(&data[DLT645_ARCHIVE_NAME_OFFSET], archive->mfr_info.name, INVERTER_ARCHIVE_BRAND_WIRE_SIZE); /* 厂家名称固定输出32字节ASCII。 */
    data[DLT645_ARCHIVE_VERSION_OFFSET] = (uint8_t)archive->mfr_info.proto_ver; /* 规约版本先发送uint16_t低字节。 */
    data[DLT645_ARCHIVE_VERSION_OFFSET + 1U] = (uint8_t)(archive->mfr_info.proto_ver >> 8U); /* 规约版本随后发送uint16_t高字节。 */
    data[DLT645_ARCHIVE_PORT_OFFSET] = archive->port; /* 端口号按规范定义的01～04原值传输。 */
    *data_len = INVERTER_ARCHIVE_WIRE_SIZE; /* 单条逆变器档案固定返回36字节。 */
    return RT_EOK;
}

/* 解析并写入DI0指定的逆变器档案，只有厂家和规约版本匹配有效协议库时才保存。 */
rt_err_t dlt645_write_archive(const Dlt645PointTypeDef *point, uint32_t id,
                              const uint8_t *data, uint16_t data_len,
                              uint8_t *response, uint16_t response_capacity,
                              uint16_t *response_len)
{
    uint8_t archive_index = (uint8_t)id - 1U; /* 分发层已确认DI0为01～0C，此处定位主站指定的档案槽位。 */
    Inv_Archive_t archive;                    /* 完成全部字段校验后提交给档案模块的临时档案。 */

    RT_UNUSED(response); /* 单档案写入成功使用标准无数据写应答，不生成附加状态数据。 */
    RT_UNUSED(response_capacity); /* 不生成附加状态数据，因此无需占用应答数据缓冲区。 */
    if((point == RT_NULL) || (data == RT_NULL) || (response_len == RT_NULL) ||
       (point->data_len != INVERTER_ARCHIVE_WIRE_SIZE) || (data_len != point->data_len)) /* 指针和业务数据长度必须满足完整36字节档案要求。 */
    {
        return -RT_EINVAL;
    }
    if(dlt645_archive_is_all_ff(data) == RT_TRUE) /* 完整36字节全FF表示删除DI0指定的单个档案槽位。 */
    {
        if(Inv_Archive_Delete(archive_index) == INVERTER_ARCHIVE_ADD_FAILED) /* 槽位删除失败时保持645写错误语义。 */
        {
            return -RT_EINVAL;
        }
        Inv_Data_Clear_Archive(archive_index); /* 档案失效并保存后清除该槽位全部RAM实时值。 */
        *response_len = 0U; /* 删除成功使用不携带额外业务数据的标准645写应答。 */
        return RT_EOK;
    }

    rt_memset(&archive, 0, sizeof(archive)); /* 清除结构体填充内容，厂家名称也以零作为统一填充值。 */
    archive.mb_addr = data[DLT645_ARCHIVE_ADDRESS_OFFSET]; /* Modbus地址按原始1字节读取，合法范围由档案模块统一校验。 */
    if(dlt645_archive_normalize_name(&data[DLT645_ARCHIVE_NAME_OFFSET], archive.mfr_info.name) != RT_EOK) /* 厂家字段必须是非空、可打印并可规范化的ASCII字符串。 */
    {
        return -RT_EINVAL;
    }
    archive.mfr_info.proto_ver = (uint16_t)data[DLT645_ARCHIVE_VERSION_OFFSET] |
                                 ((uint16_t)data[DLT645_ARCHIVE_VERSION_OFFSET + 1U] << 8U); /* 两个线上字节按小端顺序还原为0x0100等规约版本值。 */
    archive.port = data[DLT645_ARCHIVE_PORT_OFFSET]; /* 端口号01～04由档案模块按规范枚举统一校验。 */

    if(Inv_Archive_Set(archive_index, &archive) == INVERTER_ARCHIVE_ADD_FAILED) /* 地址端口非法、设备重复或厂家规约未匹配时保持原档案不变。 */
    {
        return -RT_EINVAL;
    }

    *response_len = 0U; /* 写入成功后返回标准645正常写应答，不携带业务数据。 */
    return RT_EOK;
}

/* 按变量类型生成单台逆变器的数据块，调用前已经确认实时数据和协议配置有效。 */
static uint16_t dlt645_build_device_variables(Dlt645VariableTypeDef type, const Inv_Data_t *inv,
                                               const Inv_Proto_t *protocol, uint8_t *data)
{
    static const uint8_t power_index[4] = {ENUM_PT, ENUM_PA, ENUM_PB, ENUM_PC}; /* 645功率字段固定按总、A、B、C顺序。 */
    static const uint8_t reactive_index[4] = {ENUM_QT, ENUM_QA, ENUM_QB, ENUM_QC}; /* 无功字段固定按总、A、B、C顺序。 */
    static const uint8_t factor_index[4] = {ENUM_PFT, ENUM_PFA, ENUM_PFB, ENUM_PFC}; /* 功率因数字段固定按总、A、B、C顺序。 */
    uint8_t index;   /* 当前相或当前总/分相字段下标。 */
    uint16_t offset = 0U; /* 当前数据块已经写入的字节数。 */

    if((type == DLT645_VARIABLE_VOLTAGE) || (type == DLT645_VARIABLE_ALL)) /* 电压块位于全部变量块首部。 */
    {
        for(index = 0U; index < ENUM_PHASE_MAX; ++index)
        {
            dlt645_append_value(&inv->data.Ux[index], protocol->data.Ux[index].decimal_places, 1U, 2U, RT_FALSE, &data[offset]);
            offset += 2U; /* 每相电压格式XXX.X固定占2字节。 */
        }
        if(type != DLT645_VARIABLE_ALL) return offset; /* 单项读取完成后直接返回，避免继续拼接其他变量。 */
    }
    if((type == DLT645_VARIABLE_CURRENT) || (type == DLT645_VARIABLE_ALL)) /* 电流块紧随电压块。 */
    {
        for(index = 0U; index < ENUM_PHASE_MAX; ++index)
        {
            dlt645_append_value(&inv->data.Ix[index], protocol->data.Ix[index].decimal_places, 2U, 3U, RT_FALSE, &data[offset]);
            offset += 3U; /* 每相电流格式XXXX.XX固定占3字节。 */
        }
        if(type != DLT645_VARIABLE_ALL) return offset; /* 单项读取只生成当前变量块。 */
    }
    if((type == DLT645_VARIABLE_ACTIVE) || (type == DLT645_VARIABLE_ALL)) /* 有功功率块按总、A、B、C排列。 */
    {
        for(index = 0U; index < 4U; ++index)
        {
            uint8_t item = power_index[index]; /* 将645字段顺序转换为实时数据数组下标。 */
            dlt645_append_value(&inv->data.Px[item], protocol->data.Px[item].decimal_places, 4U, 4U, RT_TRUE, &data[offset]);
            offset += 4U; /* 每项有功功率格式XXXX.XXXX固定占4字节。 */
        }
        if(type != DLT645_VARIABLE_ALL) return offset; /* 单项读取只生成当前变量块。 */
    }
    if((type == DLT645_VARIABLE_REACTIVE) || (type == DLT645_VARIABLE_ALL)) /* 无功功率块按总、A、B、C排列。 */
    {
        for(index = 0U; index < 4U; ++index)
        {
            uint8_t item = reactive_index[index]; /* 将645字段顺序转换为实时数据数组下标。 */
            dlt645_append_value(&inv->data.Qx[item], protocol->data.Qx[item].decimal_places, 4U, 4U, RT_TRUE, &data[offset]);
            offset += 4U; /* 每项无功功率格式XXXX.XXXX固定占4字节。 */
        }
        if(type != DLT645_VARIABLE_ALL) return offset; /* 单项读取只生成当前变量块。 */
    }
    for(index = 0U; index < 4U; ++index) /* 功率因数是单项或全部变量块的最后一组。 */
    {
        uint8_t item = factor_index[index]; /* 将645字段顺序转换为实时数据数组下标。 */
        dlt645_append_value(&inv->data.PFx[item], protocol->data.PFx[item].decimal_places, 3U, 2U, RT_FALSE, &data[offset]);
        offset += 2U; /* 每项功率因数格式X.XXX固定占2字节。 */
    }
    return offset;
}

/* 统一处理变量类单台及DI0=FF聚合读取，公共入口只在此处检查一次重要参数。 */
static rt_err_t dlt645_read_variables(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data,
                                      uint16_t capacity, uint16_t *data_len, Dlt645VariableTypeDef type)
{
    uint8_t selector = (uint8_t)id; /* 数据标识最低字节用于选择档案或全部档案。 */
    uint8_t first_archive;          /* 本次读取的首个档案下标。 */
    uint8_t archive_count;          /* 本次需要依次生成的数据块数量。 */
    uint8_t archive_offset;         /* 当前处理相对首档案的偏移。 */
    uint16_t required_len;          /* 当前选择器对应的完整返回长度。 */
    uint16_t offset = 0U;           /* 已经写入输出缓冲区的数据字节数。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL)) /* 公共接口的重要指针必须有效。 */
    {
        return -RT_EINVAL;
    }
    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* DI0已由分发层验证后转换为档案下标。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* FF固定聚合全部档案槽位。 */
    required_len = point->data_len * archive_count; /* 点描述保存单台长度，聚合时按12台计算。 */
    if(capacity < required_len) /* 组帧缓存不足时不能生成截断数据。 */
    {
        return -RT_EINVAL;
    }
    if(ctu_cfg.poll_interval_seconds == 0U) {
        static const uint32_t masks[] = {
            INV_DATA_MASK_VOLTAGE, INV_DATA_MASK_CURRENT, INV_DATA_MASK_ACTIVE_POWER,
            INV_DATA_MASK_REACTIVE_POWER, INV_DATA_MASK_POWER_FACTOR, INV_DATA_MASK_ALL_VARIABLES
        };
        dlt645_refresh_selected(id, masks[type]); /* 关闭周期抄读后，变量类改为随645请求实时读取。 */
    }
    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        uint8_t archive_index = first_archive + archive_offset; /* 当前需要读取的实际档案下标。 */
        Inv_Data_t *inv = Inv_Data_Get(archive_index); /* 通过档案公共接口取得实时数据。 */
        const Inv_Proto_t *protocol = Inv_Archive_Get_Protocol(archive_index); /* 取得源定点值对应的小数位配置。 */

        if((inv == RT_NULL) || (protocol == RT_NULL)) /* 下挂逆变器为空或未匹配协议时，当前逆变器的全部读取数据统一填FF。 */
        {
            rt_memset(&data[offset], 0xFF, point->data_len); /* 单台和聚合读取都返回固定长度，避免空档案触发645异常应答。 */
            offset += point->data_len;
            continue;
        }
        offset += dlt645_build_device_variables(type, inv, protocol, &data[offset]); /* 有效档案按规范字段顺序编码。 */
    }
    *data_len = offset; /* 所有档案处理完成后一次性返回实际长度。 */
    return (offset == required_len) ? RT_EOK : -RT_ERROR; /* 防止点表长度和编码实现不一致时发送错误报文。 */
}

/* 读取三相电压变量数据。 */
rt_err_t dlt645_read_voltage(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    return dlt645_read_variables(point, id, data, capacity, data_len, DLT645_VARIABLE_VOLTAGE);
}

/* 读取三相电流变量数据。 */
rt_err_t dlt645_read_current(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    return dlt645_read_variables(point, id, data, capacity, data_len, DLT645_VARIABLE_CURRENT);
}

/* 读取总、A、B、C相有功功率变量数据。 */
rt_err_t dlt645_read_active_power(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    return dlt645_read_variables(point, id, data, capacity, data_len, DLT645_VARIABLE_ACTIVE);
}

/* 读取总、A、B、C相无功功率变量数据。 */
rt_err_t dlt645_read_reactive_power(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    return dlt645_read_variables(point, id, data, capacity, data_len, DLT645_VARIABLE_REACTIVE);
}

/* 读取总、A、B、C相功率因数变量数据。 */
rt_err_t dlt645_read_power_factor(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    return dlt645_read_variables(point, id, data, capacity, data_len, DLT645_VARIABLE_FACTOR);
}

/* 按规范顺序读取指定逆变器的全部变量数据。 */
rt_err_t dlt645_read_all_variables(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    return dlt645_read_variables(point, id, data, capacity, data_len, DLT645_VARIABLE_ALL);
}

/* 统一读取Pn或Qn，支持DI0选择单台及FF聚合全部12个固定档案槽位。 */
static rt_err_t dlt645_read_nominal_power(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data,
                                          uint16_t capacity, uint16_t *data_len, Dlt645NominalPowerTypeDef type)
{
    uint8_t selector = (uint8_t)id; /* 数据标识最低字节用于选择单台逆变器或全部逆变器。 */
    uint8_t first_archive;          /* 本次读取的首个档案槽位下标。 */
    uint8_t archive_count;          /* 本次需要生成的固定长度Pn或Qn数据块数量。 */
    uint8_t archive_offset;         /* 当前处理相对首档案的槽位偏移。 */
    uint16_t required_len;          /* 单台或聚合读取所需的完整输出长度。 */
    uint16_t offset = 0U;           /* 当前已经写入输出缓冲区的字节数。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL)) /* 公共接口的重要指针只在统一入口检查一次。 */
    {
        return -RT_EINVAL;
    }
    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* DI0已由分发层验证后转换为槽位下标。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* FF固定返回12台，单台只返回一个数据块。 */
    required_len = point->data_len * archive_count; /* 点表data_len保存单台Pn或Qn的4字节长度。 */
    if(capacity < required_len) /* 缓冲区不足时禁止生成截断的645应答数据。 */
    {
        return -RT_EINVAL;
    }

    dlt645_refresh_selected(id, (type == DLT645_NOMINAL_POWER_PN) ? INV_DATA_MASK_PN : INV_DATA_MASK_QN);

    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        uint8_t archive_index = first_archive + archive_offset; /* 当前读取的实际档案槽位下标。 */
        Inv_Data_t *inv = Inv_Data_Get(archive_index); /* 取得Pn和Qn的实时数据缓存。 */
        const Inv_Proto_t *protocol = Inv_Archive_Get_Protocol(archive_index); /* 取得Pn和Qn源数据的小数位配置。 */

        if((inv == RT_NULL) || (protocol == RT_NULL)) /* 下挂逆变器为空或未匹配协议时，当前4字节全部填FF。 */
        {
            rt_memset(&data[offset], 0xFF, point->data_len); /* 空档案仍保留固定位置，便于上位机按逻辑编号解析。 */
            offset += point->data_len;
            continue;
        }
        if(type == DLT645_NOMINAL_POWER_PN) /* Pn点使用实时Pn数据及协议Pn小数位。 */
        {
            dlt645_append_value(&inv->param.Pn, protocol->param.Pn.decimal_places, 4U, 4U, RT_FALSE, &data[offset]);
        }
        else /* Qn点使用实时Qn数据及协议Qn小数位。 */
        {
            dlt645_append_value(&inv->param.Qn, protocol->param.Qn.decimal_places, 4U, 4U, RT_FALSE, &data[offset]);
        }
        offset += point->data_len; /* 每台Pn或Qn固定占4字节，无效实时量也保持相同长度。 */
    }

    *data_len = offset; /* 全部槽位处理完成后返回本次实际业务数据长度。 */
    return (offset == required_len) ? RT_EOK : -RT_ERROR; /* 防止点表长度与编码实现意外不一致。 */
}

/* 读取指定逆变器或全部逆变器的额定有功功率Pn。 */
rt_err_t dlt645_read_Pn(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    return dlt645_read_nominal_power(point, id, data, capacity, data_len, DLT645_NOMINAL_POWER_PN);
}

/* 读取指定逆变器或全部逆变器的额定无功功率Qn。 */
rt_err_t dlt645_read_Qn(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    return dlt645_read_nominal_power(point, id, data, capacity, data_len, DLT645_NOMINAL_POWER_QN);
}

/* 读取单台或全部逆变器日发电量，空档案、不支持、数据无效或编码溢出时返回全FF。 */
rt_err_t dlt645_read_daily_energy(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data,
                                  uint16_t capacity, uint16_t *data_len)
{
    uint8_t selector = (uint8_t)id; /* 数据标识最低字节用于选择单台逆变器或全部逆变器。 */
    uint8_t first_archive;          /* 本次读取的首个档案槽位下标。 */
    uint8_t archive_count;          /* 本次需要返回的固定日发电量字段数量。 */
    uint8_t archive_offset;         /* 当前处理相对首档案的槽位偏移。 */
    uint16_t required_len;          /* 单台或聚合读取对应的完整业务数据长度。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL)) /* 公共接口的重要指针只在统一入口检查一次。 */
    {
        return -RT_EINVAL;
    }
    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* DI0已由分发层验证后转换为档案下标。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* FF固定返回全部12个档案槽位。 */
    required_len = point->data_len * archive_count; /* 每台日发电量固定占4字节。 */
    if(capacity < required_len) /* 输出缓冲区不足时禁止生成截断的645应答。 */
    {
        return -RT_EINVAL;
    }

    dlt645_refresh_selected(id, INV_DATA_MASK_DAILY_ENERGY);

    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        uint8_t archive_index = first_archive + archive_offset; /* 当前读取的实际档案槽位下标。 */
        uint8_t *field = &data[archive_offset * point->data_len]; /* 当前档案在固定应答数据块中的字段地址。 */
        Inv_Data_t *inv = Inv_Data_Get(archive_index); /* 取得周期抄读维护的日发电量实时缓存。 */
        const Inv_Proto_t *protocol = Inv_Archive_Get_Protocol(archive_index); /* 取得厂家日发电量寄存器和小数位配置。 */

        if((inv == RT_NULL) || (protocol == RT_NULL) ||
           (protocol->daily_energy.reg_addr == INVERTER_PROTOCOL_REGISTER_UNUSED)) /* 空档案、未匹配协议或未配置寄存器时返回固定长度FF。 */
        {
            rt_memset(field, 0xFF, point->data_len);
            continue;
        }
        dlt645_append_value(&inv->daily_energy, protocol->daily_energy.decimal_places,
                            2U, (uint8_t)point->data_len, RT_FALSE, field); /* 源值统一换算为XXXXXX.XX无符号BCD。 */
    }

    *data_len = required_len; /* 单台返回4字节，全量返回12×4字节。 */
    return RT_EOK;
}

/* 读取逆变器输出类型，协议不支持、档案为空、数据无效或数值超出规范范围时返回FF。 */
rt_err_t dlt645_read_output_type(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data,
                                 uint16_t capacity, uint16_t *data_len)
{
    uint8_t selector = (uint8_t)id; /* 数据标识最低字节用于选择单台逆变器或全部逆变器。 */
    uint8_t first_archive;          /* 本次读取的首个档案槽位下标。 */
    uint8_t archive_count;          /* 本次需要返回的输出类型字节数量。 */
    uint8_t archive_offset;         /* 当前处理相对首档案的槽位偏移。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL)) /* 公共接口的重要指针只在入口检查一次。 */
    {
        return -RT_EINVAL;
    }
    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* DI0已由分发层验证后转换为槽位下标。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* FF读取全部12个槽位，其他选择器读取单台。 */
    if(capacity < archive_count) /* 每台固定占1字节，缓冲区不足时禁止生成截断应答。 */
    {
        return -RT_EINVAL;
    }

    dlt645_refresh_selected(id, INV_DATA_MASK_OUTPUT_TYPE);

    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        uint8_t archive_index = first_archive + archive_offset; /* 当前读取的实际档案槽位下标。 */
        Inv_Data_t *inv = Inv_Data_Get(archive_index); /* 取得输出类型实时数据缓存。 */
        const Inv_Proto_t *protocol = Inv_Archive_Get_Protocol(archive_index); /* 取得输出类型寄存器支持信息。 */

        if((inv == RT_NULL) || (protocol == RT_NULL) ||
           (protocol->param.output_type.reg_addr == INVERTER_PROTOCOL_REGISTER_UNUSED) ||
           (inv->param.output_type.valid == 0U) ||
           ((inv->param.output_type.value != 0) && (inv->param.output_type.value != 1))) /* 仅完整有效且符合00/01定义的数据可以返回。 */
        {
            data[archive_offset] = 0xFFU; /* 不支持或无有效数据时按规范返回FF。 */
            continue;
        }
        data[archive_offset] = (uint8_t)inv->param.output_type.value; /* 00表示单相，01表示三相。 */
    }

    *data_len = archive_count; /* 单台实际长度为1，全部逆变器实际长度为12。 */
    return RT_EOK;
}

/* 检查无符号压缩BCD每个半字节是否位于0～9，发现A～F立即判定数据非法。 */
static rt_bool_t dlt645_bcd_is_valid(const uint8_t *data, uint16_t data_len)
{
    uint16_t index; /* 当前检查的BCD字节下标。 */

    for(index = 0U; index < data_len; ++index)
    {
        if(((data[index] & 0x0FU) > 9U) || (((data[index] >> 4) & 0x0FU) > 9U)) /* 高低半字节都必须是十进制数字。 */
        {
            return RT_FALSE;
        }
    }
    return RT_TRUE;
}

/* 将低字节在前的无符号压缩BCD解码为int32_t，并拒绝非法BCD或超过int32_t的数值。 */
static rt_err_t dlt645_bcd_decode_u32(const uint8_t *data, uint16_t data_len, int32_t *value)
{
    uint16_t index;            /* 当前解码的BCD字节下标。 */
    uint64_t result = 0U;      /* 使用64位中间值，防止累加阶段先发生32位溢出。 */
    uint64_t multiplier = 1U;  /* 每处理一个字节权重乘100，因为每字节包含两位十进制数。 */

    if(!dlt645_bcd_is_valid(data, data_len)) /* 解码前统一确认所有半字节都是有效BCD。 */
    {
        return -RT_EINVAL;
    }

    for(index = 0U; index < data_len; ++index)
    {
        uint64_t pair = (uint64_t)(data[index] & 0x0FU) +
                        (uint64_t)((data[index] >> 4) & 0x0FU) * 10U; /* 当前字节表示00～99。 */
        result += pair * multiplier; /* 按DL/T 645低地址字节在前的顺序累加当前两位数字。 */
        if(result > INT32_MAX) /* 当前控制接口使用int32_t，超范围数据不能继续下发。 */
        {
            return -RT_EINVAL;
        }
        multiplier *= 100U; /* 下一个BCD字节移动两位十进制数量级。 */
    }

    *value = (int32_t)result; /* 所有范围检查通过后才写入调用方结果变量。 */
    return RT_EOK;
}

/* 将040008xx最低字节定义的外部端口号映射到配置结构使用的内部UART编号。 */
static rt_err_t dlt645_serial_port_to_uart(uint8_t port_number, uint16_t *uart_no)
{
    switch(port_number) /* 端口顺序严格对应最新645点表，07无线串口不在支持范围内。 */
    {
        case 0x00U: *uart_no = UART3_NO; break; /* 04000800对应RS485-I。 */
        case 0x01U: *uart_no = UART6_NO; break; /* 04000801对应RS485-II。 */
        case 0x02U: *uart_no = UART4_NO; break; /* 04000802对应RJ45-1-I，与档案逻辑端口1一致。 */
        case 0x03U: *uart_no = UART1_NO; break; /* 04000803对应RJ45-1-II，与端口1转发配对一致。 */
        case 0x04U: *uart_no = UART7_NO; break; /* 04000804对应RJ45-2-I，与档案逻辑端口2一致。 */
        case 0x05U: *uart_no = UART5_NO; break; /* 04000805对应RJ45-2-II，与端口2转发配对一致。 */
        case 0x06U: *uart_no = UART8_NO; break; /* 04000806对应载波口。 */
        default: return -RT_EINVAL; /* 其他编号包括无线口均不允许通过本组数据标识访问。 */
    }
    return RT_EOK;
}

/* 读取04000800～04000806串口参数，返回4字节小端波特率和1字节校验格式。 */
rt_err_t dlt645_read_serial_parameter(const Dlt645PointTypeDef *point, uint32_t id,
                                      uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint16_t uart_no; /* DI0映射得到的内部UART配置数组下标。 */
    uint32_t baud; /* 当前串口波特率，仅允许波特率白名单中的配置值。 */
    uint16_t check_format; /* 当前校验格式，1/2/3依次表示8N1、8O1和8E1。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != DLT645_SERIAL_PARAMETER_LEN) || (capacity < point->data_len)) /* 一次完成处理边界所需的指针、长度和容量检查。 */
    {
        return -RT_EINVAL;
    }
    if(dlt645_serial_port_to_uart((uint8_t)id, &uart_no) != RT_EOK) /* DI0必须对应七个受支持的有线或载波端口之一。 */
    {
        return -RT_EINVAL;
    }

    baud = ctu_cfg.uart_baud[uart_no]; /* 配置值在启动时已由配置模块完成加载和校验。 */
    check_format = ctu_cfg.uart_check[uart_no]; /* 读取保存值，不读取尚未重启的硬件寄存器状态。 */
    if((baud_check(baud) != 0) || (check_format < 1U) || (check_format > 3U)) /* 非法配置不能伪装成正常645参数回复。 */
    {
        return -RT_EINVAL;
    }

    data[0] = (uint8_t)baud; /* 波特率按小端原始整数传输最低字节。 */
    data[1] = (uint8_t)(baud >> 8); /* 波特率第2字节。 */
    data[2] = (uint8_t)(baud >> 16); /* 波特率第3字节。 */
    data[3] = (uint8_t)(baud >> 24); /* 波特率最高字节。 */
    data[4] = (uint8_t)check_format; /* 校验格式占1字节，数值范围固定为1～3。 */
    *data_len = point->data_len; /* 串口参数固定返回5字节业务数据。 */
    return RT_EOK;
}

/* 写入04000800～04000806串口参数，校验全部字段后保存但不立即重配UART。 */
rt_err_t dlt645_write_serial_parameter(const Dlt645PointTypeDef *point, uint32_t id,
                                       const uint8_t *data, uint16_t data_len,
                                       uint8_t *response, uint16_t response_capacity,
                                       uint16_t *response_len)
{
    uint16_t uart_no; /* DI0映射得到的内部UART配置数组下标。 */
    uint32_t baud; /* 从4字节小端原始数据解出的目标波特率。 */
    uint8_t check_format; /* 写请求携带的目标校验格式枚举。 */

    RT_UNUSED(response); /* 标准写成功应答不携带额外业务数据。 */
    RT_UNUSED(response_capacity);
    if((point == RT_NULL) || (data == RT_NULL) || (response_len == RT_NULL) ||
       (point->data_len != DLT645_SERIAL_PARAMETER_LEN) || (data_len != point->data_len)) /* 写数据必须完整包含5字节串口参数。 */
    {
        return -RT_EINVAL;
    }
    if(dlt645_serial_port_to_uart((uint8_t)id, &uart_no) != RT_EOK) /* 禁止通过未定义或无线端口编号修改配置。 */
    {
        return -RT_EINVAL;
    }

    baud = (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24); /* 按点表规定的小端原始整数恢复波特率。 */
    check_format = data[4]; /* 第5字节直接表示1～3校验格式枚举。 */
    if((baud_check(baud) != 0) || (check_format < 1U) || (check_format > 3U)) /* 任一字段非法时不允许部分更新配置。 */
    {
        return -RT_EINVAL;
    }

    ctu_cfg.uart_baud[uart_no] = baud; /* 仅更新配置值，当前UART硬件继续使用旧参数直到人工重启。 */
    ctu_cfg.uart_check[uart_no] = check_format; /* 校验格式与波特率在同一次校验通过后一起提交。 */
    ctu_cfg_save(); /* 串口参数写成功后立即持久化，保证人工重启后生效。 */
    *response_len = 0U; /* 成功时由顶层发送不带额外数据的标准写应答。 */
    return RT_EOK;
}

/* 读取04000900全局周期抄读间隔，按两字节低字节在前BCD返回秒数。 */
rt_err_t dlt645_read_poll_interval(const Dlt645PointTypeDef *point, uint32_t id,
                                   uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint16_t interval_seconds = ctu_cfg.poll_interval_seconds; /* 配置中的当前全局轮询秒数。 */

    RT_UNUSED(id); /* 04000900为固定数据标识，不使用DI0选择端口。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != DLT645_POLL_INTERVAL_LEN) || (capacity < point->data_len)) /* 读取固定需要2字节输出空间。 */
    {
        return -RT_EINVAL;
    }
    if(((interval_seconds != 0U) && (interval_seconds < DLT645_POLL_INTERVAL_MIN)) ||
       (interval_seconds > DLT645_POLL_INTERVAL_MAX) ||
       (dlt645_encode_bcd(interval_seconds, data, DLT645_POLL_INTERVAL_LEN, RT_FALSE) != RT_EOK)) /* 越界或无法编码的配置值不能正常回复。 */
    {
        return -RT_EINVAL;
    }

    *data_len = point->data_len; /* 周期抄读间隔固定返回2字节BCD。 */
    return RT_EOK;
}

/* 写入04000900全局周期抄读间隔，合法值立即用于后续调度并保存到Flash。 */
rt_err_t dlt645_write_poll_interval(const Dlt645PointTypeDef *point, uint32_t id,
                                    const uint8_t *data, uint16_t data_len,
                                    uint8_t *response, uint16_t response_capacity,
                                    uint16_t *response_len)
{
    int32_t interval_seconds; /* 从两字节BCD解码得到的全局轮询秒数。 */

    RT_UNUSED(id); /* 04000900为固定数据标识。 */
    RT_UNUSED(response); /* 标准写成功应答不携带额外业务数据。 */
    RT_UNUSED(response_capacity);
    if((point == RT_NULL) || (data == RT_NULL) || (response_len == RT_NULL) ||
       (point->data_len != DLT645_POLL_INTERVAL_LEN) || (data_len != point->data_len)) /* 写请求必须携带完整2字节BCD秒数。 */
    {
        return -RT_EINVAL;
    }
    if((dlt645_bcd_decode_u32(data, data_len, &interval_seconds) != RT_EOK) ||
       (((interval_seconds != 0U) && (interval_seconds < DLT645_POLL_INTERVAL_MIN)) ||
        (interval_seconds > DLT645_POLL_INTERVAL_MAX))) /* 非法BCD或不属于0、5～3600秒均返回645写错误。 */
    {
        return -RT_EINVAL;
    }

    ctu_cfg.poll_interval_seconds = (uint16_t)interval_seconds; /* 校验成功后更新全局轮询配置，调度器下一次判断即可使用。 */
    ctu_cfg_save(); /* 周期抄读间隔写成功后立即保存。 */
    *response_len = 0U; /* 成功时由顶层发送不带额外数据的标准写应答。 */
    return RT_EOK;
}

/* 读取04000E00蓝牙监听状态，固定返回1字节状态，不保存到Flash。 */
rt_err_t dlt645_read_ble_monitor(const Dlt645PointTypeDef *point, uint32_t id,
                                 uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    RT_UNUSED(id); /* 04000E00为固定数据标识，不使用DI0选择端口。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != DLT645_BLE_MONITOR_LEN) || (capacity < point->data_len)) /* 读取固定需要1字节输出空间。 */
    {
        return -RT_EINVAL;
    }

    data[0] = (uint8_t)ble_link_monitor_get(); /* 监听状态：00关闭、01监听中。 */
    *data_len = point->data_len; /* 固定返回1字节。 */
    return RT_EOK;
}

/* 写入04000E00蓝牙监听状态：01开启监听并重新计时，00立即关闭监听。 */
rt_err_t dlt645_write_ble_monitor(const Dlt645PointTypeDef *point, uint32_t id,
                                  const uint8_t *data, uint16_t data_len,
                                  uint8_t *response, uint16_t response_capacity,
                                  uint16_t *response_len)
{
    uint8_t state; /* 从1字节开关解出的监听状态，仅接受00和01。 */

    RT_UNUSED(id); /* 04000E00为固定数据标识。 */
    RT_UNUSED(response); /* 标准写成功应答不携带额外业务数据。 */
    RT_UNUSED(response_capacity);
    if((point == RT_NULL) || (data == RT_NULL) || (response_len == RT_NULL) ||
       (point->data_len != DLT645_BLE_MONITOR_LEN) || (data_len != DLT645_BLE_MONITOR_STATE_LEN)) /* 写请求只携带1字节开关。 */
    {
        return -RT_EINVAL;
    }

    state = data[0];
    if((state != (uint8_t)BLE_MONITOR_OFF) && (state != (uint8_t)BLE_MONITOR_ON)) /* 全FF或其它取值一律按写值错误处理。 */
    {
        return -RT_EINVAL;
    }

    /* 开启时重新计满一分钟，关闭时立即停止计时；监听状态属于运行态，不写Flash。 */
    ble_link_monitor_set((Ble_Monitor_State_t)state);
    *response_len = 0U; /* 成功时由顶层发送不带额外数据的标准写应答。 */
    return RT_EOK;
}

/* 读取04E63002电压越限事件触发限值，按NNN.N两字节和NNNNNN三字节低字节在前BCD返回。 */
rt_err_t dlt645_read_volt_limit(const Dlt645PointTypeDef *point, uint32_t id,
                                uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint16_t setting = ctu_cfg.overvoltage_setting;        /* 越限条件发生限值，内存单位为0.1V。 */
    uint32_t delay_seconds = ctu_cfg.overvoltage_t_delay;  /* 越限条件判定持续时间，内存单位为秒。 */

    RT_UNUSED(id); /* 04E63002为全局唯一定值，不使用DI0选择逆变器。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != DLT645_VOLT_LIMIT_LEN) || (capacity < point->data_len)) /* 固定需要5字节输出空间。 */
    {
        return -RT_EINVAL;
    }
    if((setting < DLT645_VOLT_LIMIT_VALUE_MIN) || (setting > DLT645_VOLT_LIMIT_VALUE_MAX) ||
       (dlt645_encode_bcd((int32_t)setting, data, DLT645_VOLT_LIMIT_VALUE_LEN, RT_FALSE) != RT_EOK)) /* 越界配置不能截断回复。 */
    {
        return -RT_EINVAL;
    }
    if((delay_seconds > DLT645_VOLT_LIMIT_DELAY_MAX) ||
       (dlt645_encode_bcd((int32_t)delay_seconds, &data[DLT645_VOLT_LIMIT_VALUE_LEN],
                          DLT645_VOLT_LIMIT_DELAY_LEN, RT_FALSE) != RT_EOK)) /* 持续时间上限为三字节BCD可表示范围。 */
    {
        return -RT_EINVAL;
    }

    *data_len = point->data_len; /* 限值两字节加持续时间三字节固定返回5字节业务数据。 */
    return RT_EOK;
}

/* 判断待写入的整段数据是否全为FF，用于把FF认定为写值错误而不是不判断限值。 */
static rt_bool_t dlt645_data_is_all_ff(const uint8_t *data, uint16_t length)
{
    uint16_t index;

    for(index = 0U; index < length; ++index)
    {
        if(data[index] != 0xFFU)
        {
            return RT_FALSE;
        }
    }
    return RT_TRUE;
}

/* 把一天内秒数转换为645使用的hhmmss六位BCD数值，供04E63001两项时间字段编码使用。 */
static uint32_t dlt645_comm_seconds_to_hhmmss(uint32_t seconds)
{
    uint32_t hour = seconds / 3600U;
    uint32_t minute = (seconds % 3600U) / 60U;
    uint32_t second = seconds % 60U;

    return (hour * 10000U) + (minute * 100U) + second;
}

/* 把645的hhmmss六位BCD数值还原为一天内秒数，供04E63001两项时间字段解码使用。 */
static uint32_t dlt645_comm_hhmmss_to_seconds(uint32_t hhmmss)
{
    uint32_t hour = hhmmss / 10000U;
    uint32_t minute = (hhmmss % 10000U) / 100U;
    uint32_t second = hhmmss % 100U;

    return (hour * 3600U) + (minute * 60U) + second;
}

/* 校验hhmmss的时、分、秒三段是否都在合法范围内，非法值不允许写入配置。 */
static rt_bool_t dlt645_comm_hhmmss_valid(uint32_t hhmmss)
{
    uint32_t hour = hhmmss / 10000U;
    uint32_t minute = (hhmmss % 10000U) / 100U;
    uint32_t second = hhmmss % 100U;

    return ((hour < 24U) && (minute < 60U) && (second < 60U)) ? RT_TRUE : RT_FALSE;
}

/* 读取04E63001光伏逆变器通信异常事件触发限值，按3字节时间、3字节时间、2字节间隔和1字节次数低字节在前BCD返回。 */
rt_err_t dlt645_read_comm_err_limit(const Dlt645PointTypeDef *point, uint32_t id,
                                    uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint32_t start_hhmmss;    /* 监测起始时间的hhmmss数值。 */
    uint32_t end_hhmmss;      /* 监测结束时间的hhmmss数值。 */

    RT_UNUSED(id); /* 04E63001为全局唯一定值，不使用DI0选择逆变器。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != DLT645_COMM_LIMIT_LEN) || (capacity < point->data_len)) /* 固定需要9字节输出空间。 */
    {
        return -RT_EINVAL;
    }
    if(ctu_cfg.comm_err_start_seconds > DLT645_COMM_START_SECONDS_MAX) /* 超出一天的秒数无法组成合法hhmmss。 */
    {
        return -RT_EINVAL;
    }
    if(ctu_cfg.comm_err_end_seconds > DLT645_COMM_END_SECONDS_MAX)
    {
        return -RT_EINVAL;
    }
    start_hhmmss = dlt645_comm_seconds_to_hhmmss(ctu_cfg.comm_err_start_seconds);
    end_hhmmss = dlt645_comm_seconds_to_hhmmss(ctu_cfg.comm_err_end_seconds);
    if((dlt645_encode_bcd((int32_t)start_hhmmss, data, DLT645_COMM_LIMIT_TIME_LEN, RT_FALSE) != RT_EOK) ||
       (dlt645_encode_bcd((int32_t)end_hhmmss, &data[DLT645_COMM_LIMIT_TIME_LEN],
                          DLT645_COMM_LIMIT_TIME_LEN, RT_FALSE) != RT_EOK)) /* 六位BCD最大235959，不会越界。 */
    {
        return -RT_EINVAL;
    }
    if((ctu_cfg.comm_err_interval_minutes > DLT645_COMM_INTERVAL_MAX) ||
       (ctu_cfg.comm_err_daily_max_count > DLT645_COMM_COUNT_MAX)) /* 写入口已限制范围，这里防Flash中残留的旧值越过BCD位数。 */
    {
        return -RT_EINVAL;
    }
    if(dlt645_encode_bcd((int32_t)ctu_cfg.comm_err_interval_minutes,
                         &data[2U * DLT645_COMM_LIMIT_TIME_LEN], DLT645_COMM_LIMIT_INTERVAL_LEN, RT_FALSE) != RT_EOK) /* 配置与645侧同为分钟，无需换算。 */
    {
        return -RT_EINVAL;
    }
    if(dlt645_encode_bcd((int32_t)ctu_cfg.comm_err_daily_max_count,
                         &data[(2U * DLT645_COMM_LIMIT_TIME_LEN) + DLT645_COMM_LIMIT_INTERVAL_LEN],
                         DLT645_COMM_LIMIT_COUNT_LEN, RT_FALSE) != RT_EOK)
    {
        return -RT_EINVAL;
    }

    *data_len = point->data_len; /* 两个时间各3字节、间隔2字节、次数1字节，共固定返回9字节业务数据。 */
    return RT_EOK;
}

/* 写入04E63001光伏逆变器通信异常事件触发限值，校验通过后立即更新配置并保存到Flash。 */
rt_err_t dlt645_write_comm_err_limit(const Dlt645PointTypeDef *point, uint32_t id,
                                     const uint8_t *data, uint16_t data_len,
                                     uint8_t *response, uint16_t response_capacity,
                                     uint16_t *response_len)
{
    int32_t start_hhmmss;    /* 监测起始时间的hhmmss数值。 */
    int32_t end_hhmmss;      /* 监测结束时间的hhmmss数值。 */
    int32_t interval_minutes; /* 监测间隔，单位分钟，与配置字段同单位直接保存。 */
    int32_t daily_max_count;  /* 日发生最大次数。 */

    RT_UNUSED(id); /* 04E63001为全局唯一定值。 */
    RT_UNUSED(response); /* 标准写成功应答不携带额外业务数据。 */
    RT_UNUSED(response_capacity);
    if((point == RT_NULL) || (data == RT_NULL) || (response_len == RT_NULL) ||
       (point->data_len != DLT645_COMM_LIMIT_LEN) || (data_len != point->data_len)) /* 写请求必须携带完整9字节。 */
    {
        return -RT_EINVAL;
    }
    if(dlt645_data_is_all_ff(data, data_len) == RT_TRUE) /* 全FF不表示不判断限值，直接按写值错误处理。 */
    {
        return -RT_EINVAL;
    }
    if((dlt645_bcd_decode_u32(data, DLT645_COMM_LIMIT_TIME_LEN, &start_hhmmss) != RT_EOK) ||
       (dlt645_bcd_decode_u32(&data[DLT645_COMM_LIMIT_TIME_LEN], DLT645_COMM_LIMIT_TIME_LEN,
                              &end_hhmmss) != RT_EOK) ||
       (dlt645_bcd_decode_u32(&data[2U * DLT645_COMM_LIMIT_TIME_LEN], DLT645_COMM_LIMIT_INTERVAL_LEN,
                              &interval_minutes) != RT_EOK) ||
       (dlt645_bcd_decode_u32(&data[(2U * DLT645_COMM_LIMIT_TIME_LEN) + DLT645_COMM_LIMIT_INTERVAL_LEN],
                              DLT645_COMM_LIMIT_COUNT_LEN, &daily_max_count) != RT_EOK)) /* 非法BCD按写值错误处理。 */
    {
        return -RT_EINVAL;
    }
    if((start_hhmmss < 0) || (start_hhmmss > (int32_t)DLT645_COMM_TIME_MAX) ||
       (dlt645_comm_hhmmss_valid((uint32_t)start_hhmmss) != RT_TRUE) ||
       (end_hhmmss < 0) || (end_hhmmss > (int32_t)DLT645_COMM_TIME_MAX) ||
       (dlt645_comm_hhmmss_valid((uint32_t)end_hhmmss) != RT_TRUE)) /* 时分秒任一段越界都不允许写入。 */
    {
        return -RT_EINVAL;
    }
    if(start_hhmmss >= end_hhmmss) /* 监测窗口必须非空且不跨零点：起始时刻必须早于结束时刻。 */
    {
        return -RT_EINVAL;
    }
    if((interval_minutes < 0) || (interval_minutes > (int32_t)DLT645_COMM_INTERVAL_MAX) ||
       (daily_max_count < 0) || (daily_max_count > (int32_t)DLT645_COMM_COUNT_MAX)) /* 间隔和次数上限由BCD位数决定，不是字节可表示的全值域。 */
    {
        return -RT_EINVAL;
    }

    ctu_cfg.comm_err_start_seconds = dlt645_comm_hhmmss_to_seconds((uint32_t)start_hhmmss);
    ctu_cfg.comm_err_end_seconds = dlt645_comm_hhmmss_to_seconds((uint32_t)end_hhmmss);
    ctu_cfg.comm_err_interval_minutes = (uint16_t)interval_minutes; /* 配置与645侧同为分钟。 */
    ctu_cfg.comm_err_daily_max_count = (uint8_t)daily_max_count;
    ctu_cfg_save(); /* 触发限值写成功后立即保存。 */
    *response_len = 0U; /* 成功时由顶层发送不带额外数据的标准写应答。 */
    return RT_EOK;
}

/* 写入04E63002电压越限事件触发限值，校验通过后立即更新配置并保存到Flash。 */
rt_err_t dlt645_write_volt_limit(const Dlt645PointTypeDef *point, uint32_t id,
                                 const uint8_t *data, uint16_t data_len,
                                 uint8_t *response, uint16_t response_capacity,
                                 uint16_t *response_len)
{
    int32_t setting;      /* 由两字节BCD解码得到的越限条件发生限值，单位0.1V。 */
    int32_t delay_seconds; /* 由三字节BCD解码得到的越限条件判定持续时间，单位秒。 */

    RT_UNUSED(id); /* 04E63002为全局唯一定值。 */
    RT_UNUSED(response); /* 标准写成功应答不携带额外业务数据。 */
    RT_UNUSED(response_capacity);
    if((point == RT_NULL) || (data == RT_NULL) || (response_len == RT_NULL) ||
       (point->data_len != DLT645_VOLT_LIMIT_LEN) || (data_len != point->data_len)) /* 写请求必须携带完整5字节。 */
    {
        return -RT_EINVAL;
    }
    if(dlt645_data_is_all_ff(data, data_len) == RT_TRUE) /* 规范暂不支持写入FF表示不判断限值。 */
    {
        return -RT_EINVAL;
    }
    if((dlt645_bcd_decode_u32(data, DLT645_VOLT_LIMIT_VALUE_LEN, &setting) != RT_EOK) ||
       (dlt645_bcd_decode_u32(&data[DLT645_VOLT_LIMIT_VALUE_LEN], DLT645_VOLT_LIMIT_DELAY_LEN,
                              &delay_seconds) != RT_EOK)) /* 非法BCD或含非十进制数字都按写值错误处理。 */
    {
        return -RT_EINVAL;
    }
    if((setting < (int32_t)DLT645_VOLT_LIMIT_VALUE_MIN) ||
       (setting > (int32_t)DLT645_VOLT_LIMIT_VALUE_MAX) ||
       (delay_seconds < 0) || (delay_seconds > (int32_t)DLT645_VOLT_LIMIT_DELAY_MAX)) /* 越界值不允许部分更新。 */
    {
        return -RT_EINVAL;
    }

    ctu_cfg.overvoltage_setting = (uint16_t)setting;       /* 校验成功后更新越限定值，越限判定下一轮即使用新值。 */
    ctu_cfg.overvoltage_t_delay = (uint32_t)delay_seconds; /* 持续时间内存单位同为秒，与645写入值一致。 */
    ctu_cfg_save(); /* 触发限值写成功后立即保存。 */
    *response_len = 0U; /* 成功时由顶层发送不带额外数据的标准写应答。 */
    return RT_EOK;
}

/* 读取当前RAM校准系数，按4字节IEEE754单精度小端上送，不触发校准。 */
rt_err_t dlt645_read_voltage_calibration(const Dlt645PointTypeDef *point, uint32_t id,
                                         uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    float coefficient;
    uint32_t bits;
    uint8_t index;

    RT_UNUSED(id);
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (capacity < 4U) || (sizeof(coefficient) != sizeof(bits))) {
        return -RT_EINVAL;
    }
    coefficient = ctu_cfg.g_vol_cal_coef; /* 只读取一次，避免编码期间校准线程更新系数。 */
    if(!isfinite(coefficient)) {
        return -RT_ERROR;
    }
    rt_memcpy(&bits, &coefficient, sizeof(bits));
    for(index = 0U; index < 4U; ++index) {
        data[index] = (uint8_t)(bits >> (8U * index));
    }
    *data_len = 4U; /* 点表长度仍为写动作的1字节，读取长度由回调独立返回。 */
    return RT_EOK;
}

/* 处理04000A00～04000D00设备动作，四个命令都只接受一字节BCD数值1，校准应答仅表示请求已受理。 */
rt_err_t dlt645_write_device_action(const Dlt645PointTypeDef *point, uint32_t id,
                                    const uint8_t *data, uint16_t data_len,
                                    uint8_t *response, uint16_t response_capacity,
                                    uint16_t *response_len)
{
    int32_t action_value; /* 动作值必须解码为1，其他值统一返回645写错误。 */

    RT_UNUSED(response); /* 标准写成功应答不携带额外业务数据。 */
    RT_UNUSED(response_capacity);
    if((point == RT_NULL) || (data == RT_NULL) || (response_len == RT_NULL) ||
       (point->data_len != 1U) || (data_len != point->data_len)) /* 四个动作数据标识均要求恰好1字节写数据。 */
    {
        return -RT_EINVAL;
    }
    if((dlt645_bcd_decode_u32(data, data_len, &action_value) != RT_EOK) || (action_value != 1)) /* 写0或其他数值均不执行任何动作。 */
    {
        return -RT_EINVAL;
    }

    switch(id) /* 使用完整数据标识区分动作，防止相邻DI误触发危险操作。 */
    {
        case 0x04000A00U:
            reboot(); /* 自定义reboot只停止喂狗并返回，约10秒后由看门狗完成设备重启。 */
            break;
        case 0x04000B00U:
            Clear_Events(EVT_CLASS_MAX); /* 按用户确认的统一接口清除所有事件记录。 */
            Clear_All_Event_Data();
            break;
        case 0x04000C00U:
            if(Time_Ctrl_Clear_All() != RT_EOK) /* 旧计划必须先清除并保存成功，失败时不继续恢复或重启。 */
            {
                return -RT_ERROR;
            }
            Inv_Archive_Default_Init(); // 清空逆变器档案
            set_default_data(); /* 恢复默认配置并保存，再请求看门狗重启。 */
            Clear_All_Event_Data();
            reboot();
            break;
        case 0x04000D00U:
            voltage_calibration(); /* 只调用现有校准接口设置请求标志，实际计算及保存仍由电压采集线程完成。 */
            break;
        default:
            return -RT_EINVAL; /* 仅允许点表明确列出的四个动作标识进入执行路径。 */
    }

    *response_len = 0U; /* 动作调用返回后由顶层发送不带额外数据的成功应答，校准不等待异步执行结果。 */
    return RT_EOK;
}

/* 读取0400040F位置信息，按标准顺序编码经度、纬度和高度，数据尚未执行加0x33。 */
rt_err_t dlt645_read_location(const Dlt645PointTypeDef *point, uint32_t id,
                              uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    RT_UNUSED(id); /* 0400040F是固定数据标识，不使用DI0选择档案或数据块。 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) ||
       (point->data_len != DLT645_LOCATION_DATA_LEN) || (capacity < point->data_len)) /* 一次检查点描述、输出指针及11字节容量。 */
    {
        return -RT_EINVAL;
    }
    if((ctu_cfg.longitude > DLT645_LONGITUDE_MAX) ||
       (ctu_cfg.latitude > DLT645_LATITUDE_MAX) ||
       (ctu_cfg.altitude > DLT645_ALTITUDE_MAX)) /* 配置中的越界位置不能截断为看似有效的BCD数据。 */
    {
        return -RT_EINVAL;
    }
    if((dlt645_encode_bcd((int32_t)ctu_cfg.longitude, &data[0], 4U, RT_FALSE) != RT_EOK) ||
       (dlt645_encode_bcd((int32_t)ctu_cfg.latitude, &data[4], 4U, RT_FALSE) != RT_EOK) ||
       (dlt645_encode_bcd((int32_t)ctu_cfg.altitude, &data[8], 3U, RT_FALSE) != RT_EOK)) /* 三个字段必须全部成功编码才允许回复。 */
    {
        return -RT_EINVAL;
    }

    *data_len = point->data_len; /* 标准位置信息固定返回11字节业务数据。 */
    return RT_EOK;
}

/* 写入0400040F位置信息，全部字段校验成功后一次性更新配置并调用ctu_cfg_save持久化。 */
rt_err_t dlt645_write_location(const Dlt645PointTypeDef *point, uint32_t id,
                               const uint8_t *data, uint16_t data_len,
                               uint8_t *response, uint16_t response_capacity,
                               uint16_t *response_len)
{
    int32_t longitude; /* 解码后的经度定点整数，单位0.0001度。 */
    int32_t latitude;  /* 解码后的纬度定点整数，单位0.0001度。 */
    int32_t altitude;  /* 解码后的高度定点整数，单位0.01米。 */

    RT_UNUSED(id); /* 固定数据标识不需要再次判断DI0。 */
    RT_UNUSED(response); /* 标准写数据成功应答不携带业务数据。 */
    RT_UNUSED(response_capacity);
    if((point == RT_NULL) || (data == RT_NULL) || (response_len == RT_NULL) ||
       (point->data_len != DLT645_LOCATION_DATA_LEN) || (data_len != point->data_len)) /* 写入业务区必须完整包含11字节位置信息。 */
    {
        return -RT_EINVAL;
    }
    if((dlt645_bcd_decode_u32(&data[0], 4U, &longitude) != RT_EOK) ||
       (dlt645_bcd_decode_u32(&data[4], 4U, &latitude) != RT_EOK) ||
       (dlt645_bcd_decode_u32(&data[8], 3U, &altitude) != RT_EOK)) /* 任一字段包含非法BCD时整组写入失败。 */
    {
        return -RT_EINVAL;
    }
    if(((uint32_t)longitude > DLT645_LONGITUDE_MAX) ||
       ((uint32_t)latitude > DLT645_LATITUDE_MAX) ||
       ((uint32_t)altitude > DLT645_ALTITUDE_MAX)) /* 经度、纬度和高度必须同时处于允许范围。 */
    {
        return -RT_EINVAL;
    }

    ctu_cfg.longitude = (uint32_t)longitude; /* 完整校验后再提交新经度，避免失败时只更新部分字段。 */
    ctu_cfg.latitude = (uint32_t)latitude; /* 纬度与经度在同一次写请求中原子更新内存值。 */
    ctu_cfg.altitude = (uint32_t)altitude; /* 高度属于同一标准数据标识，随经纬度一起更新。 */
    ctu_cfg_save(); /* 位置信息写入成功后保存到配置A/B区，重新上电后继续有效。 */
    *response_len = 0U; /* 成功时由顶层发送数据域长度为0的0x94标准写应答。 */
    return RT_EOK;
}

/* 判断一个固定长度调节字段是否全部为FF，全FF表示主站明确要求该位置不控制。 */
static rt_bool_t dlt645_field_is_ff(const uint8_t *data, uint16_t data_len)
{
    uint16_t index; /* 当前检查的字段字节下标。 */

    for(index = 0U; index < data_len; ++index)
    {
        if(data[index] != 0xFFU) /* 任意字节不是FF都表示该字段携带了待解析数值。 */
        {
            return RT_FALSE;
        }
    }
    return RT_TRUE;
}

/* 将最高有效字节bit7为符号位的低字节在前BCD解码为有符号定点整数。 */
static rt_err_t dlt645_bcd_decode_s32(const uint8_t *data, uint16_t data_len, int32_t *value)
{
    uint8_t local_data[4]; /* 当前五类调节字段最长4字节，副本用于清除符号位后复用无符号解码。 */
    rt_bool_t negative;    /* 最高有效字节bit7置位表示负数。 */
    rt_err_t result;       /* 无符号BCD解码结果。 */

    if((data_len == 0U) || (data_len > sizeof(local_data))) /* 长度异常时不能访问最高有效字节。 */
    {
        return -RT_EINVAL;
    }
    rt_memcpy(local_data, data, data_len); /* 不修改解析层提供的原始写数据。 */
    negative = ((local_data[data_len - 1U] & 0x80U) != 0U) ? RT_TRUE : RT_FALSE; /* 提取符号后再检查BCD半字节。 */
    local_data[data_len - 1U] &= 0x7FU; /* bit7不参与最高十进制数字的BCD合法性检查。 */
    result = dlt645_bcd_decode_u32(local_data, data_len, value); /* 绝对值沿用统一的低字节在前BCD解码。 */
    if(result != RT_EOK)
    {
        return result;
    }
    if(negative == RT_TRUE) /* 负零也统一归一化为整数0，避免生成无意义的负零控制。 */
    {
        *value = -*value;
    }
    return RT_EOK;
}

/* 由DI1确定五类调节量对应的下行控制类型，与dlt645_get_control_source内的映射保持一致。 */
static Inv_Control_Type_t dlt645_control_type_by_di1(uint8_t point_type)
{
    switch(point_type)
    {
    case 0x05U:
        return INV_CONTROL_ACTIVE_POWER;
    case 0x06U:
        return INV_CONTROL_REACTIVE_POWER;
    case 0x07U:
        return INV_CONTROL_POWER_FACTOR;
    case 0x08U:
        return INV_CONTROL_ACTIVE_POWER_PERCENT;
    case 0x09U:
        return INV_CONTROL_REACTIVE_POWER_PERCENT;
    default:
        return INV_CONTROL_TYPE_MAX; /* 点表外的数据标识没有对应控制类型。 */
    }
}

/* 根据数据标识取得五类调节量对应的写入寄存器配置、读寄存器配置和实时缓存。 */
static rt_err_t dlt645_get_control_source(uint32_t id,
                                          uint8_t archive_index,
                                          Inv_Control_Type_t *control_type,
                                          const Inv_CtrlRegBlk_t **control_reg,
                                          const Inv_ReadRegBlk_t **read_reg,
                                          Inv_RealtimeValue_t **source)
{
    const Inv_Proto_t *protocol = Inv_Archive_Get_Protocol(archive_index); /* 取得该档案绑定的厂家协议配置。 */
    Inv_Data_t *inv_data = Inv_Data_Get(archive_index); /* 取得与档案槽位对应的控制值缓存。 */
    uint8_t point_type = (uint8_t)(id >> 8); /* DI1的05～09区分五类调节量。 */

    if(inv_data == RT_NULL) /* 空档案由调用方区分FF跳过和数值错误。 */
    {
        return -RT_EEMPTY;
    }
    if(protocol == RT_NULL) /* 有效档案没有匹配协议时按不支持处理。 */
    {
        return -RT_ENOSYS;
    }

    *control_type = dlt645_control_type_by_di1(point_type); /* 控制类型只由DI1决定，与档案无关。 */
    switch(point_type)
    {
    case 0x05U:
        *control_reg = &protocol->ctrl.active_pwr_ctrl;
        *read_reg = &protocol->ctrl.active_pwr_read;
        *source = &inv_data->ctrl.active_pwr_ctrl;
        break;
    case 0x06U:
        *control_reg = &protocol->ctrl.reactive_pwr_ctrl;
        *read_reg = &protocol->ctrl.reactive_pwr_read;
        *source = &inv_data->ctrl.reactive_pwr_ctrl;
        break;
    case 0x07U:
        *control_reg = &protocol->ctrl.pwr_factor_ctrl;
        *read_reg = &protocol->ctrl.pwr_factor_read;
        *source = &inv_data->ctrl.pwr_factor_ctrl;
        break;
    case 0x08U:
        *control_reg = &protocol->ctrl.active_pwr_pct_ctrl;
        *read_reg = &protocol->ctrl.active_pwr_pct_read;
        *source = &inv_data->ctrl.active_pwr_pct_ctrl;
        break;
    case 0x09U:
        *control_reg = &protocol->ctrl.reactive_pwr_pct_ctrl;
        *read_reg = &protocol->ctrl.reactive_pwr_pct_read;
        *source = &inv_data->ctrl.reactive_pwr_pct_ctrl;
        break;
    default:
        return -RT_EINVAL; /* 点表外的数据标识不能映射到逆变器控制配置。 */
    }
    if((*control_reg)->reg_addr == INVERTER_PROTOCOL_REGISTER_UNUSED) /* 未配置寄存器地址表示该厂家协议不支持此功能。 */
    {
        return -RT_ENOSYS;
    }
    return RT_EOK;
}

/* 把点表倍率转换为十进制小数位，五类点仅允许倍率1、10、100、1000或10000。 */
static rt_err_t dlt645_point_decimal_places(const Dlt645PointTypeDef *point, uint8_t *decimal_places)
{
    int32_t scale = point->scale; /* 使用局部变量逐次除10，避免修改静态点表。 */
    uint8_t decimals = 0U;        /* 当前倍率对应的小数位数。 */

    if(scale < 1) /* 非正倍率不能表示十进制定点数。 */
    {
        return -RT_EINVAL;
    }
    while(scale > 1)
    {
        if((scale % 10) != 0) /* 不是10的整数次幂时无法与协议decimal_places精确换算。 */
        {
            return -RT_EINVAL;
        }
        scale /= 10;
        ++decimals;
    }
    *decimal_places = decimals; /* 完整验证倍率后再输出小数位。 */
    return RT_EOK;
}

/* 读取单台或全部逆变器的五类调节设定值，固定槽位无数据时返回全FF。 */
rt_err_t dlt645_read_control_value(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data,
                                   uint16_t capacity, uint16_t *data_len)
{
    uint8_t selector = (uint8_t)id; /* DI0选择单台档案或全部12个档案。 */
    uint8_t first_archive;          /* 本次读取的首个档案槽位下标。 */
    uint8_t archive_count;          /* 本次读取的固定槽位数量。 */
    uint8_t archive_offset;         /* 当前处理的相对槽位下标。 */
    uint8_t target_decimals;        /* 645点表倍率对应的小数位数。 */
    uint16_t required_len;          /* 本次应答需要生成的业务数据长度。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL)) /* 公共接口的重要指针只在入口检查一次。 */
    {
        return -RT_EINVAL;
    }
    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* 选择器已由分发层完成范围检查。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* FF固定返回12个位置。 */
    required_len = point->data_len * archive_count; /* 每台字段长度由当前点表定义。 */
    if((capacity < required_len) || (dlt645_point_decimal_places(point, &target_decimals) != RT_EOK)) /* 缓冲区和倍率必须有效。 */
    {
        return -RT_EINVAL;
    }

    switch((uint8_t)(id >> 8)) {
    case 0x05U: dlt645_refresh_selected(id, INV_DATA_MASK_ACTIVE_CTRL); break;
    case 0x06U: dlt645_refresh_selected(id, INV_DATA_MASK_REACTIVE_CTRL); break;
    case 0x07U: dlt645_refresh_selected(id, INV_DATA_MASK_POWER_FACTOR_CTRL); break;
    case 0x08U: dlt645_refresh_selected(id, INV_DATA_MASK_ACTIVE_PERCENT); break;
    default:    dlt645_refresh_selected(id, INV_DATA_MASK_REACTIVE_PERCENT); break;
    }

    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        Inv_Control_Type_t control_type;       /* 当前数据标识对应的下行控制类型。 */
        const Inv_CtrlRegBlk_t *control_reg;   /* 当前逆变器协议中的写寄存器配置。 */
        const Inv_ReadRegBlk_t *read_reg;      /* 当前逆变器协议中的读寄存器配置，回读值按其小数位换算。 */
        Inv_RealtimeValue_t *source;           /* 当前逆变器最近一次有效控制回读值。 */
        uint8_t *field = &data[archive_offset * point->data_len]; /* 当前档案在应答中的固定字段位置。 */

        if(dlt645_get_control_source(id, first_archive + archive_offset, &control_type, &control_reg, &read_reg, &source) != RT_EOK) /* 空档案或不支持时保留槽位并填FF。 */
        {
            rt_memset(field, 0xFF, point->data_len);
            continue;
        }
        RT_UNUSED(control_type); /* 读取只需要读写配置和缓存，控制类型由公共映射接口同时返回供写入复用。 */
        RT_UNUSED(control_reg);  /* 回读值按读寄存器配置换算，写寄存器配置仅由写入路径使用。 */
        dlt645_append_value(source, read_reg->decimal_places, target_decimals, (uint8_t)point->data_len, RT_TRUE, field); /* 回读值按读寄存器配置的小数位换算，五类调节值统一使用符号位BCD。 */
    }
    *data_len = required_len; /* 单台返回一个字段，全量返回12个固定字段。 */
    return RT_EOK;
}

/* 将逆变器控制模块的执行结果映射为规范定义的逐台645状态。 */
static uint8_t dlt645_control_result_to_status(Inv_Control_Result_t result)
{
    if(result == INV_CONTROL_RESULT_OK) /* 完整收到合法Modbus写响应才表示调控成功。 */
    {
        return DLT645_CONTROL_STATUS_SUCCESS;
    }
    if((result == INV_CONTROL_RESULT_UNSUPPORTED) || (result == INV_CONTROL_RESULT_PROTOCOL_MISSING)) /* 缺少对应厂家控制配置归入不支持。 */
    {
        return DLT645_CONTROL_STATUS_UNSUPPORTED;
    }
    if((result == INV_CONTROL_RESULT_SEND_FAILED) || (result == INV_CONTROL_RESULT_TIMEOUT) ||
       (result == INV_CONTROL_RESULT_RESPONSE_INVALID) || (result == INV_CONTROL_RESULT_DEVICE_EXCEPTION)) /* 已尝试控制但通信或设备响应失败。 */
    {
        return DLT645_CONTROL_STATUS_FAILED;
    }
    return DLT645_CONTROL_STATUS_OTHER; /* 档案变化、转换失败等剩余内部问题统一返回04。 */
}

/* 提交一台数值调节请求并按唯一流水号等待最终结果。 */
static uint8_t dlt645_control_one_value(uint8_t archive_index, Inv_Control_Type_t control_type, int32_t value)
{
    Inv_Control_Request_t request;    /* 即将提交到档案所属端口的数值调节请求。 */
    Inv_Control_Result_Info_t result; /* 与本次唯一流水号对应的异步执行结果。 */
    rt_err_t control_result;          /* 提交或等待公共控制接口的返回码。 */

    request.request_id = Inv_Control_Allocate_Request_Id(); /* 所有控制来源共用唯一流水号，防止取错异步结果。 */
    request.archive_index = archive_index; /* 保存当前固定档案槽位。 */
    request.value = value; /* 数值已经换算为目标逆变器协议的小数位。 */
    request.type = control_type; /* 保存本次需要使用的控制寄存器类型。 */
    control_result = Inv_Control_Submit(&request); /* 将请求放入档案所属下行端口队列。 */
    if(control_result != RT_EOK) /* 队列满或内部状态异常时没有异步结果可等待。 */
    {
        return DLT645_CONTROL_STATUS_OTHER;
    }
    control_result = Inv_Control_Get_Result_By_Id(request.request_id, &result, DLT645_CONTROL_WAIT_TICKS);
    if(control_result != RT_EOK) /* 等待不到对应请求结果属于实际调控失败。 */
    {
        return DLT645_CONTROL_STATUS_FAILED;
    }
    return dlt645_control_result_to_status(result.result); /* 将下行详细结果压缩为00～04状态。 */
}

/* 五类调节逐台执行后汇总，只回复标准645正常/异常应答，不上送逐台状态。 */
rt_err_t dlt645_write_control_value(const Dlt645PointTypeDef *point, uint32_t id, const uint8_t *data,
                                    uint16_t data_len, uint8_t *response,
                                    uint16_t response_capacity, uint16_t *response_len)
{
    uint8_t selector = (uint8_t)id; /* DI0选择单台档案或全部12个档案。 */
    uint8_t first_archive;          /* 本次写入的首个档案槽位下标。 */
    uint8_t archive_count;          /* 本次写入包含的固定槽位数量。 */
    uint8_t archive_offset;         /* 当前处理相对首档案的偏移。 */
    uint8_t source_decimals;        /* 645点表数值对应的小数位数。 */
    uint8_t archived_count = 0U;    /* 全控中有有效档案的槽位数，用于区分全部无档案。 */
    uint8_t success_count = 0U;     /* 实际下发成功的台数，至少一台成功才正常应答。 */
    int32_t values[INVERTER_ARCHIVE_MAX_COUNT]; /* 逐台调控值记录，按645点表精度保存（有功/无功4位小数、功率因数3位、百分比1位），DLT645_CONTROL_VALUE_NONE_S32表示本台未参与本次控制或值非法，供事件记录使用。 */
    rt_bool_t single;               /* DI0为01～0C时为真，表示本次请求只控制一台逆变器。 */
    rt_err_t single_result = RT_EOK; /* 单控最终返回码，无档案优先，循环内累积。 */

    if((point == RT_NULL) || (data == RT_NULL) || (response == RT_NULL) || (response_len == RT_NULL)) /* 写入口的重要指针只检查一次。 */
    {
        return -RT_EINVAL;
    }
    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* 选择器已由上层验证。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* FF写入必须提供12个一一对应的值。 */
    single = (selector != DLT645_VARIABLE_ALL_SELECTOR) ? RT_TRUE : RT_FALSE; /* 单控只有一台目标。 */
    if((data_len != (uint16_t)(point->data_len * archive_count)) ||
       (response_capacity < INVERTER_ARCHIVE_MAX_COUNT) ||
       (dlt645_point_decimal_places(point, &source_decimals) != RT_EOK)) /* 长度、结果缓存和点表倍率必须完整有效。 */
    {
        return -RT_EINVAL;
    }

    uint8_t ctrl_type = 0xff; /* 帧级控制类型，由DI1在入口确定。 */
    EventTime start_time;
    Get_EventTime(&start_time);

    ctrl_type = (uint8_t)dlt645_control_type_by_di1((uint8_t)(id >> 8)); /* 控制类型只由DI1决定，不随各档案的跳过结果变化。 */
    if(ctrl_type >= (uint8_t)INV_CONTROL_TYPE_MAX)
    {
        return -RT_EINVAL; /* 点表外的数据标识不能映射到逆变器控制类型。 */
    }

    rt_memset(response, DLT645_CONTROL_STATUS_NOT_CONTROLLED, INVERTER_ARCHIVE_MAX_COUNT); /* 默认不控制，单控未涉及的槽位也保持此值，避免残留旧状态。 */
    for(archive_offset = 0U; archive_offset < INVERTER_ARCHIVE_MAX_COUNT; ++archive_offset)
    {
        values[archive_offset] = DLT645_CONTROL_VALUE_NONE_S32; /* 12个槽位全部初始化为未参与本次控制。 */
    }

    /* 单控与全控共用同一套逐台判定，只在无档案与FF两处的应答上不同。 */
    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        uint8_t slot = first_archive + archive_offset; /* 当前档案在response中的固定槽位下标。 */
        const uint8_t *field = &data[archive_offset * point->data_len]; /* 当前逆变器对应的完整写字段。 */
        const Inv_CtrlRegBlk_t *control_reg; /* 当前档案对应调节写寄存器的小数位和支持信息。 */
        const Inv_ReadRegBlk_t *write_read_reg; /* 映射接口要求返回的读寄存器配置，本次写不直接使用。 */
        Inv_RealtimeValue_t *source;         /* 映射接口要求返回的缓存指针，本次写不直接使用。 */
        Inv_Control_Type_t type;             /* 当前槽位对应的下行控制类型，与帧级类型相同。 */
        int32_t decoded_value;               /* 从符号位BCD解码得到的645定点整数，按645点表精度表示。 */
        int32_t command_value;               /* 按当前厂家写寄存器小数位换算后的下行值，不覆盖values[slot]中的645原值。 */
        rt_err_t source_result;              /* 档案、协议和控制配置查询结果。 */

        /* 1 事件记录值：只依赖报文和645点表，与档案、协议无关，因此必须先于任何跳过执行。
         * 这样没有档案或协议不支持时，事件记录仍能保留主站实际下发的645调控值。 */
        if((dlt645_bcd_decode_s32(field, point->data_len, &decoded_value) == RT_EOK) &&
           (decoded_value >= point->write_min) && (decoded_value <= point->write_max))
        {
            values[slot] = decoded_value; /* 645原值，保持主站下发的完整精度。 */
        }
        else
        {
            values[slot] = DLT645_CONTROL_VALUE_NONE_S32; /* 值非法或BCD不可解码时按未参与处理。 */
        }

        /* 2 无档案：单控与全控都回04其他问题；已落值的事件记录不受影响。 */
        if(Inv_Data_Get(slot) == RT_NULL)
        {
            response[slot] = DLT645_CONTROL_STATUS_OTHER; /* 逐台状态统一为04，应答帧的无请求数据错误码仍由single_result给出。 */
            if(single == RT_TRUE)
            {
                single_result = -RT_EEMPTY; /* 不提前返回，保证后续事件记录能执行。 */
            }
            continue;
        }
        ++archived_count; /* 本槽位有档案，参与全控成功台数统计。 */

        /* 3 FF：单控视为值不合理回其他错误，全控表示本台不控制。 */
        if(dlt645_field_is_ff(field, point->data_len) == RT_TRUE)
        {
            response[slot] = (single == RT_TRUE) ? DLT645_CONTROL_STATUS_FAILED : DLT645_CONTROL_STATUS_NOT_CONTROLLED;
            if((single == RT_TRUE) && (single_result == RT_EOK))
            {
                single_result = -RT_ERROR;
            }
            continue;
        }

        /* 4 协议不支持：单控回其他错误，全控只记本台不支持且不计入成功台数。 */
        source_result = dlt645_get_control_source(id, slot, &type, &control_reg, &write_read_reg, &source);
        if(source_result == -RT_ENOSYS)
        {
            response[slot] = DLT645_CONTROL_STATUS_UNSUPPORTED;
            if((single == RT_TRUE) && (single_result == RT_EOK))
            {
                single_result = -RT_ERROR;
            }
            continue;
        }

        /* 5 内部映射异常：单控回其他错误，全控只记本台失败。 */
        if(source_result != RT_EOK)
        {
            response[slot] = DLT645_CONTROL_STATUS_FAILED;
            if((single == RT_TRUE) && (single_result == RT_EOK))
            {
                single_result = -RT_ERROR;
            }
            continue;
        }
        RT_UNUSED(source);          /* 写入只使用控制配置，实时缓存由后续645主动读取实际寄存器时更新。 */
        RT_UNUSED(write_read_reg);  /* 下行控制值按写寄存器小数位换算，读寄存器配置仅由读取路径使用。 */

        /* 6 645值非法：单控回其他错误，全控只记本台失败。 */
        if(values[slot] == DLT645_CONTROL_VALUE_NONE_S32) /* 第1步已经完成BCD解码和业务范围校验。 */
        {
            response[slot] = DLT645_CONTROL_STATUS_FAILED;
            if((single == RT_TRUE) && (single_result == RT_EOK))
            {
                single_result = -RT_ERROR;
            }
            continue;
        }

        /* 7 协议定点换算：只把645原值换算为下行值，换算失败不影响已记录的645原值。 */
        if(dlt645_rescale_value(values[slot], source_decimals, control_reg->decimal_places,
                                &command_value) == RT_EOK)
        {
            /* 8 645原值与厂家小数位均可表示：使用换算后的下行值立即下发。 */
            response[slot] = dlt645_control_one_value(slot, type, command_value);
        }
        else
        {
            /* 厂家小数位无法承载该645值：不下发，事件记录保留645原值并计为一次调控。 */
            response[slot] = DLT645_CONTROL_STATUS_FAILED;
        }
        if(response[slot] == DLT645_CONTROL_STATUS_SUCCESS)
        {
            ++success_count; /* 单控和全控都计入下发成功台数。 */
        }
        else if((single == RT_TRUE) && (single_result == RT_EOK))
        {
            single_result = -RT_ERROR; /* 单控下发失败，不提前返回。 */
        }
    }
    *response_len = 0U; /* 逐台状态仅内部使用，不放入645应答数据域。 */

    EventTime end_time;
    Get_EventTime(&end_time);
    Send_PowerEvent_Data(start_time, end_time, ctrl_type, response, values);


    if(single == RT_TRUE) /* 单控只有一台，按循环内累积的结论应答。 */
    {
        return single_result;
    }
    /* 全控全部12个槽位都没有档案时，回复无请求数据。 */
    if(archived_count == 0U)
    {
        return -RT_EEMPTY;
    }
    return (success_count > 0U) ? RT_EOK : -RT_ERROR; /* 至少一台控制成功才正常应答。 */
}

/* 根据04E60B或04E60C取得时段控制方式、单个数值长度和645目标小数位。 */
static rt_err_t dlt645_time_control_format(uint32_t id,
                                           Time_Ctrl_Mode_t *mode,
                                           uint8_t *value_len,
                                           uint8_t *target_decimals)
{
    uint8_t point_type = (uint8_t)(id >> 8); /* DI1区分有功数值时段控和有功百分比时段控。 */

    if(point_type == 0x0BU)
    {
        *mode = TIME_CTRL_ACTIVE_POWER_VALUE;
        *value_len = 4U;       /* 有功功率格式XXXX.XXXX固定占4字节。 */
        *target_decimals = 4U; /* 有功功率645字段固定保留4位小数。 */
        return RT_EOK;
    }
    if(point_type == 0x0CU)
    {
        *mode = TIME_CTRL_ACTIVE_POWER_PERCENT;
        *value_len = 2U;       /* 有功百分比格式XXX.X固定占2字节。 */
        *target_decimals = 1U; /* 有功百分比645字段固定保留1位小数。 */
        return RT_EOK;
    }
    return -RT_EINVAL; /* 其他数据标识不属于本时段控制接口。 */
}

/* 取得指定档案和控制方式对应的厂家控制寄存器配置。 */
static const Inv_CtrlRegBlk_t *dlt645_time_control_reg(uint8_t archive_index, Time_Ctrl_Mode_t mode)
{
    const Inv_Proto_t *protocol = Inv_Archive_Get_Protocol(archive_index); /* 取得档案绑定的厂家协议。 */

    if(protocol == RT_NULL) /* 空档案或协议未匹配时没有可用的小数位和控制能力配置。 */
    {
        return RT_NULL;
    }
    return (mode == TIME_CTRL_ACTIVE_POWER_VALUE) ?
           &protocol->ctrl.active_pwr_ctrl : &protocol->ctrl.active_pwr_pct_ctrl; /* 两类时段控复用已有数值控制寄存器。 */
}

/* 将低字节在前的hhmm压缩BCD解码为小时和分钟。 */
static rt_err_t dlt645_decode_hhmm(const uint8_t *data, uint8_t *hour, uint8_t *minute)
{
    int32_t decoded_hour;   /* BCD小时转换后的整数值。 */
    int32_t decoded_minute; /* BCD分钟转换后的整数值。 */

    if((dlt645_bcd_decode_u32(&data[0], 1U, &decoded_minute) != RT_EOK) ||
       (dlt645_bcd_decode_u32(&data[1], 1U, &decoded_hour) != RT_EOK) ||
       (decoded_hour > 23) || (decoded_minute > 59)) /* 线上顺序为分、时，且两个字段必须符合时钟范围。 */
    {
        return -RT_EINVAL;
    }
    *hour = (uint8_t)decoded_hour;     /* 范围确认后输出小时。 */
    *minute = (uint8_t)decoded_minute; /* 范围确认后输出分钟。 */
    return RT_EOK;
}

/* 将小时和分钟编码成低字节在前的hhmm压缩BCD。 */
static rt_err_t dlt645_encode_hhmm(uint8_t hour, uint8_t minute, uint8_t *data)
{
    if((hour > 23U) || (minute > 59U)) /* 内部时间异常时禁止输出非法BCD时间。 */
    {
        return -RT_EINVAL;
    }
    if((dlt645_encode_bcd(minute, &data[0], 1U, RT_FALSE) != RT_EOK) ||
       (dlt645_encode_bcd(hour, &data[1], 1U, RT_FALSE) != RT_EOK)) /* 645线上低地址字节先发送分钟，再发送小时。 */
    {
        return -RT_EINVAL;
    }
    return RT_EOK;
}

/* 取单台时段块中第一个启用时段的控制值原值，按645点表精度保存，作为事件记录值，与厂家精度换算结果无关。 */
static int32_t dlt645_decode_time_control_first_value(uint32_t id, const uint8_t *block)
{
    Time_Ctrl_Mode_t mode;   /* 当前数据标识对应的时段控制方式。 */
    uint8_t value_len;       /* 单个时段值在645数据块中的字节长度。 */
    uint8_t source_decimals; /* 645时段值的小数位，仅用于数据格式校验。 */
    uint8_t period_index;    /* 当前解析的第1或第2时段下标。 */

    if((block == RT_NULL) ||
       (dlt645_time_control_format(id, &mode, &value_len, &source_decimals) != RT_EOK)) /* 数据标识必须属于两类时段控制之一。 */
    {
        return DLT645_CONTROL_VALUE_NONE_S32;
    }
    RT_UNUSED(source_decimals); /* 645原值本身已按点表精度表示，解码后不再换算。 */
    for(period_index = 0U; period_index < TIME_CTRL_PERIOD_COUNT; ++period_index)
    {
        uint16_t time_offset = period_index * 4U;                    /* 当前时段开始时间在单台块中的偏移。 */
        uint16_t value_offset = 8U + period_index * value_len;       /* 当前时段控制值的偏移。 */
        int32_t decoded_value;                                       /* 按645精度解码得到的定点值。 */

        if((dlt645_field_is_ff(&block[time_offset], 2U) == RT_TRUE) ||
           (dlt645_field_is_ff(&block[time_offset + 2U], 2U) == RT_TRUE) ||
           (dlt645_field_is_ff(&block[value_offset], value_len) == RT_TRUE)) /* 时段禁用或控制值为FF时该时段不记录数值。 */
        {
            continue;
        }
        if((dlt645_bcd_decode_s32(&block[value_offset], value_len, &decoded_value) != RT_EOK) ||
           ((mode == TIME_CTRL_ACTIVE_POWER_PERCENT) &&
            ((decoded_value < 0) || (decoded_value > DLT645_CONTROL_PERCENT_MAX)))) /* BCD不可解码或百分比越界的时段不记录。 */
        {
            continue;
        }
        return decoded_value; /* 返回第一个启用时段的645原值，保留主站下发的完整精度。 */
    }
    return DLT645_CONTROL_VALUE_NONE_S32;
}

/* 把单台645时段数据块解析为绑定接收当天的一次性时段命令。 */
static rt_err_t dlt645_decode_time_control_block(uint32_t id,
                                                 uint8_t archive_index,
                                                 const uint8_t *block,
                                                 Time_Ctrl_Command_t *command)
{
    struct tm current_time = get_local_time_t(); /* 04E60B和04E60C都使用接收当天的本地日期。 */
    Time_Ctrl_Mode_t mode;                       /* 当前数据标识对应的时段控制方式。 */
    const Inv_CtrlRegBlk_t *control_reg;         /* 目标厂家协议对应的数值控制配置。 */
    uint8_t value_len;                           /* 单个控制值在645数据块中的长度。 */
    uint8_t source_decimals;                     /* 645控制值字段的小数位。 */
    uint8_t period_index;                        /* 当前解析的第1或第2时段下标。 */

    if(dlt645_time_control_format(id, &mode, &value_len, &source_decimals) != RT_EOK) /* 数据标识必须属于两类时段控制之一。 */
    {
        return -RT_EINVAL;
    }
    rt_memset(command, 0, sizeof(*command)); /* 禁用时段及秒字段默认保持为0。 */
    command->archive_index = archive_index; /* 命令档案下标与DI0或全量槽位一一对应。 */

    for(period_index = 0U; period_index < TIME_CTRL_PERIOD_COUNT; ++period_index)
    {
        uint16_t time_offset = period_index * 4U; /* 当前时段开始时间在单台块中的偏移。 */
        uint16_t value_offset = 8U + period_index * value_len; /* 当前时段控制值在单台块中的偏移。 */
        rt_bool_t start_ff = dlt645_field_is_ff(&block[time_offset], 2U); /* 开始时间是否全FF。 */
        rt_bool_t end_ff = dlt645_field_is_ff(&block[time_offset + 2U], 2U); /* 结束时间是否全FF。 */
        rt_bool_t value_ff = dlt645_field_is_ff(&block[value_offset], value_len); /* 控制值是否全FF。 */
        int32_t decoded_value; /* 完成符号位BCD解码后的645定点控制值。 */

        if((start_ff == RT_TRUE) || (end_ff == RT_TRUE)) /* 开始或结束时间任一为全FF时，该时段不执行调控。 */
        {
            command->periods[period_index].enabled = RT_FALSE;
            continue; /* 禁用时段不再解析或校验其控制值，允许主站保留原数值。 */
        }
        if((current_time.tm_year < 70) ||
           (dlt645_decode_hhmm(&block[time_offset], &command->periods[period_index].start.hour,
                               &command->periods[period_index].start.minute) != RT_EOK) ||
           (dlt645_decode_hhmm(&block[time_offset + 2U], &command->periods[period_index].end.hour,
                               &command->periods[period_index].end.minute) != RT_EOK)) /* RTC日期和两个hhmm时间必须有效。 */
        {
            return -RT_EINVAL;
        }
        command->periods[period_index].start.year = (uint16_t)(current_time.tm_year + 1900); /* 开始日期绑定接收当天。 */
        command->periods[period_index].start.month = (uint8_t)(current_time.tm_mon + 1);
        command->periods[period_index].start.day = (uint8_t)current_time.tm_mday;
        command->periods[period_index].end.year = command->periods[period_index].start.year; /* 结束日期与开始日期相同，禁止跨天。 */
        command->periods[period_index].end.month = command->periods[period_index].start.month;
        command->periods[period_index].end.day = command->periods[period_index].start.day;
        command->periods[period_index].mode = mode; /* 同一个645数据标识内两个时段使用相同调节方式。 */
        command->periods[period_index].enabled = RT_TRUE;

        /* 时间有效但调控值为FF时保留原645类型，执行阶段再转换成100%有功百分比。 */
        if(value_ff == RT_TRUE)
        {
            command->periods[period_index].value_is_ff = RT_TRUE;
            continue;
        }

        control_reg = dlt645_time_control_reg(archive_index, mode); /* 取得厂家目标小数位用于写值换算。 */
        if((control_reg == RT_NULL) ||
           (control_reg->reg_addr == INVERTER_PROTOCOL_REGISTER_UNUSED)) /* 协议不支持该控制项时保留时间但没有可下发数值。 */
        {
            command->periods[period_index].value_is_ff = RT_TRUE; /* 按不调控处理，避免厂家能力差异导致整帧报错。 */
            continue;
        }
        if((dlt645_bcd_decode_s32(&block[value_offset], value_len, &decoded_value) != RT_EOK) ||
           ((mode == TIME_CTRL_ACTIVE_POWER_PERCENT) &&
            ((decoded_value < 0) || (decoded_value > DLT645_CONTROL_PERCENT_MAX))) ||
           (dlt645_rescale_value(decoded_value, source_decimals, control_reg->decimal_places,
                                 &command->periods[period_index].value) != RT_EOK)) /* BCD或精度换算失败时同样按不调控处理。 */
        {
            command->periods[period_index].value_is_ff = RT_TRUE;
            continue;
        }
    }
    return RT_EOK;
}

/* 将当前保存的一台时段命令编码成04E60B或04E60C单台数据块。 */
static rt_err_t dlt645_encode_time_control_block(uint32_t id,
                                                 uint8_t archive_index,
                                                 const Time_Ctrl_Command_t *command,
                                                 uint8_t *block)
{
    Time_Ctrl_Mode_t requested_mode;             /* 当前读取数据标识要求的时段控制方式。 */
    const Inv_CtrlRegBlk_t *control_reg;          /* 厂家控制值缓存所使用的小数位配置。 */
    uint8_t value_len;                            /* 单个控制值的645字段长度。 */
    uint8_t target_decimals;                      /* 645控制值字段的小数位。 */
    uint8_t period_index;                         /* 当前编码的第1或第2时段下标。 */
    uint16_t block_len;                           /* 当前数据标识对应的单台数据块长度。 */

    if(dlt645_time_control_format(id, &requested_mode, &value_len, &target_decimals) != RT_EOK) /* 先确定目标格式。 */
    {
        return -RT_EINVAL;
    }
    block_len = 8U + TIME_CTRL_PERIOD_COUNT * value_len; /* 四个hhmm共8字节，尾部再放两个控制值。 */
    rt_memset(block, 0xFF, block_len); /* 禁用或属于另一控制方式的时段默认保持全FF。 */
    control_reg = dlt645_time_control_reg(archive_index, requested_mode); /* 读取值需要从厂家小数位换回645精度。 */
    if(control_reg == RT_NULL) /* 当前厂家不支持该控制方式时整个单台块返回FF。 */
    {
        return RT_EOK;
    }

    for(period_index = 0U; period_index < TIME_CTRL_PERIOD_COUNT; ++period_index)
    {
        uint16_t time_offset = period_index * 4U; /* 当前时段开始时间字段偏移。 */
        uint16_t value_offset = 8U + period_index * value_len; /* 当前时段控制值字段偏移。 */
        int32_t scaled_value; /* 从厂家控制精度换算到645目标精度后的定点值。 */
        uint8_t encoded_start[2]; /* 完整编码成功前暂存开始hhmm，避免留下半组有效字段。 */
        uint8_t encoded_end[2];   /* 完整编码成功前暂存结束hhmm。 */
        uint8_t encoded_value[4]; /* 两类控制值最大占4字节。 */

        if((command->periods[period_index].enabled != RT_TRUE) ||
           (command->periods[period_index].mode != requested_mode)) /* 禁用或属于另一数据标识的时段继续使用FF。 */
        {
            continue;
        }
        if((dlt645_encode_hhmm(command->periods[period_index].start.hour,
                               command->periods[period_index].start.minute, encoded_start) != RT_EOK) ||
           (dlt645_encode_hhmm(command->periods[period_index].end.hour,
                               command->periods[period_index].end.minute, encoded_end) != RT_EOK))
        {
            continue;
        }
        /* 原始调控值为FF时只回填有效时间，值字段继续保持初始化后的全FF。 */
        if(command->periods[period_index].value_is_ff == RT_TRUE)
        {
            rt_memcpy(&block[time_offset], encoded_start, sizeof(encoded_start));
            rt_memcpy(&block[time_offset + 2U], encoded_end, sizeof(encoded_end));
            continue;
        }
        if((dlt645_rescale_value(command->periods[period_index].value, control_reg->decimal_places,
                                 target_decimals, &scaled_value) != RT_EOK) ||
           (dlt645_encode_bcd(scaled_value, encoded_value, value_len, RT_TRUE) != RT_EOK))
        {
            continue;
        }
        rt_memcpy(&block[time_offset], encoded_start, sizeof(encoded_start)); /* 全部字段有效后写入当前时段开始时间。 */
        rt_memcpy(&block[time_offset + 2U], encoded_end, sizeof(encoded_end)); /* 写入当前时段结束时间。 */
        rt_memcpy(&block[value_offset], encoded_value, value_len); /* 写入当前时段控制值。 */
    }
    return RT_EOK;
}

/* 读取单台或全部逆变器的有功数值或百分比时段控制配置。 */
rt_err_t dlt645_read_time_control(const Dlt645PointTypeDef *point, uint32_t id, uint8_t *data,
                                  uint16_t capacity, uint16_t *data_len)
{
    uint8_t selector = (uint8_t)id; /* DI0选择单台逆变器或全部12个档案槽位。 */
    uint8_t first_archive;          /* 本次读取的首个档案槽位下标。 */
    uint8_t archive_count;          /* 本次需要返回的固定单台数据块数量。 */
    uint8_t archive_offset;         /* 当前处理的相对档案槽位。 */
    uint16_t required_len;          /* 单台或全量读取的完整业务数据长度。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL)) /* 公共入口的重要指针只检查一次。 */
    {
        return -RT_EINVAL;
    }
    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* 选择器已由分发层校验。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* FF仍为每台独立时间和数值。 */
    required_len = point->data_len * archive_count; /* 04E60B全量192字节，04E60C全量144字节。 */
    if(capacity < required_len) /* 禁止发送被截断的时段控制数据块。 */
    {
        return -RT_EINVAL;
    }
    rt_memset(data, 0xFF, required_len); /* 空档案、未配置和不支持默认返回对应单台块全FF。 */

    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        uint8_t archive_index = first_archive + archive_offset; /* 当前读取的实际档案下标。 */
        Time_Ctrl_Command_t command; /* 从时段线程邮箱取得的完整命令快照。 */
        rt_bool_t enabled;           /* 当前档案是否启用了时段计划。 */

        if((Time_Ctrl_Get(archive_index, &command, &enabled) != TIME_CTRL_RESULT_OK) ||
           (enabled != RT_TRUE)) /* 空档案、未初始化或已停止计划保持全FF。 */
        {
            continue;
        }
        (void)dlt645_encode_time_control_block(id, archive_index, &command,
                                               &data[archive_offset * point->data_len]); /* 单个时段编码失败时对应字段保持FF。 */
    }
    *data_len = required_len; /* 单台和全量都返回固定长度，便于主站按槽位解析。 */
    return RT_EOK;
}

/* 写入单台或全部逆变器的当天一次性时段计划，逐台检查，合法项更新邮箱，异常项跳过并汇总应答。 */
rt_err_t dlt645_write_time_control(const Dlt645PointTypeDef *point, uint32_t id, const uint8_t *data,
                                   uint16_t data_len, uint8_t *response,
                                   uint16_t response_capacity, uint16_t *response_len)
{
    uint8_t selector = (uint8_t)id; /* DI0选择单台或全部12个独立时段数据块。 */
    uint8_t first_archive;          /* 本次写入的首个档案槽位下标。 */
    uint8_t archive_count;          /* 本次写入包含的固定单台块数量。 */
    uint8_t archive_offset;         /* 当前预检查或提交的相对档案槽位。 */
    Time_Ctrl_Command_t commands[INVERTER_ARCHIVE_MAX_COUNT]; /* 预解析完成且绑定接收当天的逐台命令。 */
    int32_t values[INVERTER_ARCHIVE_MAX_COUNT]; /* 逐台时段调控值记录，按645点表精度保存（有功4位小数、百分比1位小数），DLT645_CONTROL_VALUE_NONE_S32表示本台未参与本次控制或值非法，供事件记录使用。 */
    Time_Ctrl_Mode_t frame_mode;    /* 帧级时段控制方式，由DI1唯一确定。 */
    uint8_t frame_value_len;        /* 帧级单个时段值在645数据块中的字节长度。 */
    uint8_t frame_decimals;         /* 帧级645时段值的小数位数。 */
    rt_bool_t single;               /* DI0为01～0C时为真，表示本次请求只控制一台逆变器。 */
    rt_err_t single_result = RT_EOK; /* 单控最终返回码，无档案优先，循环内累积。 */
    rt_bool_t has_error = RT_FALSE; /* 任一槽位出现硬性时间或长度错误时最终返回写异常。 */
    rt_bool_t apply[INVERTER_ARCHIVE_MAX_COUNT]; /* RT_TRUE表示当前档案需要更新或停止时段计划。 */
    rt_err_t plan_result;           /* 当前槽位时段块解码结果。 */
    Time_Ctrl_Result_t check_result; /* 当前槽位时段计划校验结果。 */

    if((point == RT_NULL) || (data == RT_NULL) || (response == RT_NULL) || (response_len == RT_NULL)) /* 公共写入口的重要指针只检查一次。 */
    {
        return -RT_EINVAL;
    }
    RT_UNUSED(response_capacity);
    *response_len = 0U; /* 逐台状态仅内部使用，不放入645应答数据域。 */
    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* 选择器已经由分发层验证。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* 全量仍按12个完整单台块解析。 */
    single = (selector != DLT645_VARIABLE_ALL_SELECTOR) ? RT_TRUE : RT_FALSE; /* 单控只有一台目标。 */
    if((data_len != (uint16_t)(point->data_len * archive_count)) ||
       (response_capacity < INVERTER_ARCHIVE_MAX_COUNT)) /* 单台和全量长度必须与点表完全一致，结果缓存需容纳12个槽位。 */
    {
        return -RT_EINVAL;
    }

    EventTime start_time;
    Get_EventTime(&start_time);

    rt_memset(apply, 0, sizeof(apply)); /* 空档案配全FF允许跳过，不修改任何邮箱。 */
    rt_memset(commands, 0, sizeof(commands)); /* 空档案槽位不解析，清零后事件记录与提交阶段不会读到未初始化的栈内容。 */
    if(dlt645_time_control_format(id, &frame_mode, &frame_value_len, &frame_decimals) != RT_EOK) /* DI1必须属于两类时段控制之一。 */
    {
        return -RT_EINVAL;
    }
    rt_memset(response, DLT645_CONTROL_STATUS_NOT_CONTROLLED, INVERTER_ARCHIVE_MAX_COUNT); /* 默认不控制，单控未涉及的槽位也保持此值。 */
    for(archive_offset = 0U; archive_offset < INVERTER_ARCHIVE_MAX_COUNT; ++archive_offset)
    {
        values[archive_offset] = DLT645_CONTROL_VALUE_NONE_S32; /* 12个槽位全部初始化为未参与本次控制。 */
    }

    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        uint8_t archive_index = first_archive + archive_offset; /* 当前数据块对应的实际档案槽位。 */
        const uint8_t *block = &data[archive_offset * point->data_len]; /* 当前逆变器的完整时段控制数据块。 */

        values[archive_index] = dlt645_decode_time_control_first_value(id, block); /* 事件记录值按645精度在入口准备，只依赖报文，先于任何跳过执行。 */
        if(Inv_Data_Get(archive_index) == RT_NULL) /* 无档案槽位没有可下发的目标设备。 */
        {
            response[archive_index] = DLT645_CONTROL_STATUS_OTHER; /* 单控与全控都回04其他问题，应答帧错误码仍由single_result给出。 */
            if(single == RT_TRUE)
            {
                single_result = -RT_EEMPTY; /* 单控无档案返回02，不提前返回。 */
            }
            rt_kprintf("time control archive[%d] empty archive skipped\n", archive_index + 1U);
            continue;
        }
        plan_result = dlt645_decode_time_control_block(id, archive_index, block, &commands[archive_offset]); /* 解析并校验单台时段块。 */
        if(plan_result != RT_EOK) /* 解码结果为01表示仅时间格式非法，属于必须报错的基础校验。 */
        {
            if(plan_result == -RT_ERROR) /* 调控值或协议换算无法成立：记录日志，不建立计划但回复正常。 */
            {
                response[archive_index] = DLT645_CONTROL_STATUS_UNSUPPORTED;
                rt_kprintf("time control archive[%d] value unavailable, skipped\n", archive_index + 1U);
                continue;
            }
            response[archive_index] = DLT645_CONTROL_STATUS_FAILED;
            has_error = RT_TRUE; /* 报文长度、小时或分钟非法等硬性错误仍回复异常。 */
            if((single == RT_TRUE) && (single_result == RT_EOK))
            {
                single_result = -RT_ERROR;
            }
            rt_kprintf("time control archive[%d] plan check failed, skipped\n", archive_index + 1U);
            continue;
        }
        check_result = Time_Ctrl_Check(&commands[archive_offset]); /* 检查同日时间范围、重叠和控制能力。 */
        if(check_result != TIME_CTRL_RESULT_OK) /* 能力不足或无法恢复时只跳过，不再阻断整帧应答。 */
        {
            response[archive_index] = DLT645_CONTROL_STATUS_FAILED;
            rt_kprintf("time control archive[%d] plan unavailable, skipped\n", archive_index + 1U);
            continue;
        }
        apply[archive_offset] = RT_TRUE; /* 本台校验成功才允许更新，不受其他槽位失败影响。 */
    }

    /* 单台硬性校验失败：保持原有单台写异常语义。 */
    if((archive_count == 1U) && (has_error == RT_TRUE)) {
        single_result = -RT_ERROR;
    }
    if((archive_count > 1U) && (Time_Ctrl_Init_Batch_Begin() != RT_EOK)) {
        rt_kprintf("time control batch begin failed\n");
        return -RT_ERROR; /* 批量初始化失败，无法继续提交，但尚未写入任何计划。 */
    }
    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        if(apply[archive_offset] == RT_TRUE) /* 只有校验通过的槽位才提交计划。 */
        {
            if(Time_Ctrl_Set(commands[archive_offset]) == TIME_CTRL_RESULT_OK) /* 两个时段全FF由Set统一转换为停止计划。 */
            {
                response[first_archive + archive_offset] = DLT645_CONTROL_STATUS_SUCCESS;
            }
            else
            {
                response[first_archive + archive_offset] = DLT645_CONTROL_STATUS_FAILED;
                has_error = RT_TRUE;
                if((single == RT_TRUE) && (single_result == RT_EOK))
                {
                    single_result = -RT_ERROR;
                }
                rt_kprintf("time control archive[%d] plan update failed, skipped\n",
                           first_archive + archive_offset + 1U);
            }
        }
    }

    if((archive_count > 1U) && (Time_Ctrl_Init_Batch_End() != RT_EOK)) {
        has_error = RT_TRUE;
        rt_kprintf("time control batch save failed\n");
    }

    EventTime end_time;
    Get_EventTime(&end_time);
    Send_PowerTimeControlEvent_Data(start_time, end_time, (uint8_t)frame_mode, response, values); /* 事件类型取帧级DI1对应的时段方式，不依赖首档案是否被跳过。 */

    if(single == RT_TRUE) /* 单控只有一台，按循环内累积的结论应答。 */
    {
        return (single_result == RT_EOK) ? RT_EOK : -RT_ERROR; /* 单控失败统一回复其他错误01。 */
    }
    return (has_error == RT_TRUE) ? -RT_ERROR : RT_EOK; /* 全部遍历后汇总，合法项不回滚。 */
}

/* 读取DI0指定逆变器或全部逆变器的推导运行状态，空档案和未知状态使用FF占位。 */
rt_err_t dlt645_read_run_state(const Dlt645PointTypeDef *point,
                               uint32_t id,
                               uint8_t *data,
                               uint16_t capacity,
                               uint16_t *data_len)
{
    uint8_t selector = (uint8_t)id; /* 数据标识最低字节用于选择单台逆变器或全部逆变器。 */
    uint8_t first_archive;          /* 本次读取的首个档案槽位下标。 */
    uint8_t archive_count;          /* 本次需要返回的运行状态字节数量。 */
    uint8_t archive_offset;         /* 当前处理相对首档案的槽位偏移。 */

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL)) /* 公共接口的重要指针只在入口检查一次。 */
    {
        return -RT_EINVAL;
    }
    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* DI0已由分发层验证后转换为槽位下标。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* FF返回全部12台，普通DI0只返回单台。 */
    if(capacity < archive_count) /* 每台运行状态固定占1字节，缓冲区不足时禁止截断返回。 */
    {
        return -RT_EINVAL;
    }

    /* 关闭周期抄读时没有持续更新功率，读取运行状态才实时读取Pt并按5W阈值重算。 */
    if(ctu_cfg.poll_interval_seconds == 0U) {
        dlt645_refresh_selected(id, INV_DATA_MASK_TOTAL_ACTIVE_POWER);
        Inv_Data_Update_Run_States();
    }

    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        Inv_Data_t *inv_data = Inv_Data_Get(first_archive + archive_offset); /* 通过公共接口取得当前档案实时数据。 */

        if((inv_data == RT_NULL) || (inv_data->run_state == INV_RUN_STATE_UNKNOWN)) /* 空档案或无法推导状态时返回FF。 */
        {
            data[archive_offset] = 0xFFU;
        }
        else if(inv_data->run_state == INV_RUN_STATE_ON) /* 规范定义00表示开机。 */
        {
            data[archive_offset] = 0x00U;
        }
        else /* 剩余有效枚举为关机状态，规范编码为01。 */
        {
            data[archive_offset] = 0x01U;
        }
    }
    *data_len = archive_count; /* 单台返回1字节，DI0为FF时返回12字节。 */
    return RT_EOK;
}

/* 提交一台逆变器的开关机请求并按唯一流水号等待其最终结果。 */
static rt_err_t dlt645_control_run_state(uint8_t archive_index, int32_t value)
{
    Inv_Control_Request_t request;    /* 即将提交到目标档案所在端口的控制请求。 */
    Inv_Control_Result_Info_t result; /* 与本次唯一流水号对应的最终控制结果。 */
    rt_err_t control_result;          /* 控制提交或等待结果接口的返回码。 */

    request.request_id = Inv_Control_Allocate_Request_Id(); /* 使用公共分配器避免与其他控制来源发生流水号冲突。 */
    request.archive_index = archive_index; /* 保存当前需要控制的固定档案槽位。 */
    request.value = value; /* 保存645状态值，便于控制结果日志关联。 */
    request.type = (value == 0) ? INV_CONTROL_POWER_ON : INV_CONTROL_POWER_OFF; /* 0执行开机，1执行关机。 */

    control_result = Inv_Control_Submit(&request); /* 将请求提交到档案所属下行端口。 */
    if(control_result != RT_EOK) /* 无效档案、端口未就绪或队列不可用时直接失败。 */
    {
        return control_result;
    }
    control_result = Inv_Control_Get_Result_By_Id(request.request_id, &result, DLT645_CONTROL_WAIT_TICKS);
    if((control_result != RT_EOK) || (result.result != INV_CONTROL_RESULT_OK)) /* 超时或设备最终控制失败均返回错误。 */
    {
        return -RT_ERROR;
    }
    return RT_EOK;
}

/* 开关机逐台检查，FF正常跳过、非法值计错跳过；合法项执行完后汇总应答。 */
rt_err_t dlt645_write_run_state(const Dlt645PointTypeDef *point,
                                uint32_t id,
                                const uint8_t *data,
                                uint16_t data_len,
                                uint8_t *response,
                                uint16_t response_capacity,
                                uint16_t *response_len)
{
    uint8_t selector = (uint8_t)id; /* DI0等于FF时数据内包含12台控制值，否则只包含单台控制值。 */
    uint8_t first_archive;          /* 本次控制的首个档案槽位下标。 */
    uint8_t archive_count;          /* 本次需要逐个执行的控制数量。 */
    uint8_t archive_offset;         /* 当前校验或控制相对首档案的偏移。 */
    uint8_t archived_count = 0U;    /* 全控中有有效档案的槽位数，用于区分全部无档案。 */
    uint8_t success_count = 0U;     /* 实际下发成功的台数，至少一台成功才正常应答。 */
    int32_t value;                  /* 当前槽位解码得到的开关机值，解码接口固定输出int32_t。 */
    uint8_t values[INVERTER_ARCHIVE_MAX_COUNT]; /* 逐台调控值记录，DLT645_CONTROL_VALUE_NONE表示本台未参与本次控制或值非法，供事件记录使用。 */
    rt_bool_t single;               /* DI0为01～0C时为真，表示本次请求只控制一台逆变器。 */
    rt_err_t single_result = RT_EOK; /* 单控最终返回码，无档案优先，循环内累积。 */

    RT_UNUSED(response_capacity);
    *response_len = 0U; /* 逐台状态仅内部使用，不放入645应答数据域。 */

    first_archive = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? 0U : (uint8_t)(selector - 1U); /* DI0已由上层验证后转换为槽位下标。 */
    archive_count = (selector == DLT645_VARIABLE_ALL_SELECTOR) ? INVERTER_ARCHIVE_MAX_COUNT : 1U; /* FF要求逐个控制全部12个档案。 */
    single = (selector != DLT645_VARIABLE_ALL_SELECTOR) ? RT_TRUE : RT_FALSE; /* 单控只有一台目标。 */
    if((data_len != (uint16_t)(point->data_len * archive_count)) ||
       (response == RT_NULL) ||
       (response_capacity < INVERTER_ARCHIVE_MAX_COUNT)) /* 单台1字节/全部12字节，结果缓存需容纳12个槽位。 */
    {
        return -RT_EINVAL;
    }

    EventTime start_time;
    Get_EventTime(&start_time);

    rt_memset(response, DLT645_CONTROL_STATUS_NOT_CONTROLLED, INVERTER_ARCHIVE_MAX_COUNT); /* 默认不控制，单控未涉及的槽位也保持此值，避免残留旧状态。 */
    rt_memset(values, 0xFF, sizeof(values)); /* 12个槽位全部初始化为未参与本次控制。 */

    /* 单控与全控共用同一套逐台判定，只在无档案与FF两处的应答上不同。 */
    for(archive_offset = 0U; archive_offset < archive_count; ++archive_offset)
    {
        uint8_t slot = first_archive + archive_offset; /* 当前档案在response中的固定槽位下标。 */

        /* 1 事件记录值：只依赖报文和645点表，与档案无关，必须先于任何跳过执行。 */
        if((dlt645_bcd_decode_u32(&data[archive_offset], point->data_len, &value) == RT_EOK) &&
           (value >= point->write_min) && (value <= point->write_max))
        {
            values[slot] = (uint8_t)value; /* 开关机645原值，下发失败也保留本次意图值。 */
        }
        else
        {
            values[slot] = DLT645_CONTROL_VALUE_NONE; /* 非法值不保留，事件记录按未参与处理。 */
        }

        /* 2 无档案：单控与全控都回04其他问题；已落值的事件记录不受影响。 */
        if(Inv_Data_Get(slot) == RT_NULL)
        {
            response[slot] = DLT645_CONTROL_STATUS_OTHER; /* 逐台状态统一为04，应答帧的无请求数据错误码仍由single_result给出。 */
            if(single == RT_TRUE)
            {
                single_result = -RT_EEMPTY; /* 不提前返回，保证后续事件记录能执行。 */
            }
            continue;
        }
        ++archived_count; /* 本槽位有档案，参与全控成功台数统计。 */

        /* 3 FF：单控视为值不合理回其他错误，全控表示本台不控制。 */
        if(data[archive_offset] == 0xFFU)
        {
            response[slot] = (single == RT_TRUE) ? DLT645_CONTROL_STATUS_FAILED : DLT645_CONTROL_STATUS_NOT_CONTROLLED;
            if((single == RT_TRUE) && (single_result == RT_EOK))
            {
                single_result = -RT_ERROR;
            }
            continue;
        }

        /* 4 数值非法：第1步已完成判定并置为未参与，这里只更新应答状态。开关机仅允许00开机、01关机。 */
        if(values[slot] == DLT645_CONTROL_VALUE_NONE)
        {
            response[slot] = DLT645_CONTROL_STATUS_FAILED;
            if((single == RT_TRUE) && (single_result == RT_EOK))
            {
                single_result = -RT_ERROR;
            }
            continue;
        }

        /* 5 数值合法：已通过范围校验并已落值，这里只负责下发。 */
        response[slot] = (dlt645_control_run_state(slot, value) == RT_EOK) ?
                        DLT645_CONTROL_STATUS_SUCCESS : DLT645_CONTROL_STATUS_FAILED;
        if(response[slot] == DLT645_CONTROL_STATUS_SUCCESS)
        {
            ++success_count; /* 单控和全控都计入下发成功台数。 */
        }
        else if((single == RT_TRUE) && (single_result == RT_EOK))
        {
            single_result = -RT_ERROR; /* 单控下发失败，不提前返回。 */
        }
    }

    EventTime end_time;
    Get_EventTime(&end_time);
    Send_Inv_OnOff_Event_Data(start_time, end_time, values, response);


    if(single == RT_TRUE) /* 单控只有一台，按循环内累积的结论应答。 */
    {
        return single_result;
    }
    /* 全控全部12个槽位都没有档案时，回复无请求数据。 */
    if(archived_count == 0U)
    {
        return -RT_EEMPTY;
    }
    return (success_count > 0U) ? RT_EOK : -RT_ERROR; /* 至少一台控制成功才正常应答。 */
}

static rt_err_t dlt645_encode_bcd_time(const EventTime *time, uint8_t *buf, uint8_t len)
{
    if ((time == RT_NULL) || (buf == RT_NULL) || (len < 6U)) {
        return -RT_EINVAL;
    }
    buf[5] = (((time->year / 10U) % 10U) << 4) | (time->year % 10U);
    buf[4] = (((time->month / 10U) % 10U) << 4) | (time->month % 10U);
    buf[3] = (((time->day / 10U) % 10U) << 4) | (time->day % 10U);
    buf[2] = (((time->hour / 10U) % 10U) << 4) | (time->hour % 10U);
    buf[1] = (((time->minute / 10U) % 10U) << 4) | (time->minute % 10U);
    buf[0] = (((time->second / 10U) % 10U) << 4) | (time->second % 10U);
    return RT_EOK;
}

extern struct Event_Management_Str Event_Management[EVT_CLASS_MAX_];

/**
 * @brief 读取开关机控制事件总次数（数据标识 03E60001~03E6000C, 03E600FF）
 */
rt_err_t dlt645_read_switch_event_count(const Dlt645PointTypeDef *point, uint32_t id,
                                        uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t inv_idx;
    uint16_t *event_data_cnt;
    uint32_t count;
    uint8_t i;

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) || (capacity < 3U))
    {
        return -RT_EINVAL;
    }

    /* 获取计数数组指针（buf[24] 开始） */
    event_data_cnt = (uint16_t *)&Event_Management[ETP_PV_INV_ONOFF_CTRL].buf[
                        sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str)];

    inv_idx = id & 0xFF; /* DI0 */

    if(inv_idx == 0xFF)
    {
        /* 全部逆变器：返回12台×3字节BCD */
        if(capacity < 36U)
        {
            return -RT_EINVAL;
        }
        for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++)
        {
            count = event_data_cnt[i];
            if (count > 999999U) count = 999999U;
            dlt645_encode_bcd(count, &data[i * 3], 3U, RT_FALSE);
        }
        *data_len = 36U;
    }
    else if((inv_idx >= 0x01) && (inv_idx <= 0x0C))
    {
        /* 单台逆变器 */
        count = event_data_cnt[inv_idx - 1];
        if (count > 999999U) count = 999999U;
        dlt645_encode_bcd(count, data, 3U, RT_FALSE);
        *data_len = 3U;
    }
    else
    {
        return -RT_EINVAL;
    }

    return RT_EOK;
}

/**
 * @brief 读取开关机控制事件记录（数据标识 03E60101~03E60132）
 */
rt_err_t dlt645_read_switch_event_record(const Dlt645PointTypeDef *point, uint32_t id,
                                         uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t req_seq;      /* 请求序号：1=上1次(最近), 2=上2次... */
    uint16_t actual_idx;  /* 环形缓冲区中的实际索引 */
    struct Event_Digest_Str *p_digest;
    SwitchEvent_t *p_record;
    uint8_t *p_base;
    uint8_t *p;
    uint8_t i;

    /* 参数检查 */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) || (capacity < 36U))
    {
        return -RT_EINVAL;
    }

    req_seq = (uint8_t)(id & 0xFF);
    if((req_seq < 0x01U) || (req_seq > 0x32U))
    {
        return -RT_EINVAL;
    }

    /* 解析环形队列 */
    p_digest = (struct Event_Digest_Str *)Event_Management[ETP_PV_INV_ONOFF_CTRL].buf;

    if(p_digest->eventCnt == 0)
    {
        /* 无事件记录，全填 0xFF */
        rt_memset(data, 0xFF, 36U);
        *data_len = 36U;
        return RT_EOK;
    }

    if(req_seq > p_digest->eventCnt)
    {
        /* 请求序号超出已有记录数，填 0xFF */
        rt_memset(data, 0xFF, 36U);
        *data_len = 36U;
        return RT_EOK;
    }

    uint16_t max_cnt = Event_Management[ETP_PV_INV_ONOFF_CTRL].Event_Max_Cnt;
    /* 计算环形缓冲区索引 */
    actual_idx = (p_digest->tailIdx + max_cnt - req_seq) % max_cnt;

    /* 定位记录数据 */
    /* 记录存储起始于 buf[48] (24字节digest/desc + 24字节count) */
    p_base = &Event_Management[ETP_PV_INV_ONOFF_CTRL].buf[
                sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str) + 24];
    p_record = (SwitchEvent_t *)(p_base + actual_idx * sizeof(SwitchEvent_t));

    /* 编码数据（36字节） */
    p = data;
    rt_memset(p, 0x00, 36U);

    /* 发生时刻 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->start_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6;

    /* 结束时刻 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->end_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6;

    /* 事件类型 (12字节) */
    for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++)
    {
        p[i] = p_record->event_type[i];
    }
    p += 12;

    /* 调控结果 (12字节) */
    for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++)
    {
        p[i] = p_record->control_result[i];
    }

    *data_len = 36U;
    return RT_EOK;
}

/**
 * @brief 通用：从 Event_Management 中获取指定事件类的摘要指针
 */
static inline struct Event_Digest_Str *_get_evt_digest(uint16_t event_class)
{
    if(event_class >= EVT_CLASS_MAX_)
    {
        return RT_NULL;
    }
    return (struct Event_Digest_Str *)Event_Management[event_class].buf;
}


/**
 * @brief 通用：检查请求序号合法性，无记录/超序号时填FF并返回RT_EOK
 * @param digest    事件摘要
 * @param req_seq   请求序号（1-based，1=最近一次）
 * @param max_cnt   该类事件的最大存储条数
 * @param data      输出缓冲区
 * @param capacity  输出缓冲区大小（填FF时用）
 * @param data_len  输出数据长度
 */
static rt_err_t _check_req_seq(struct Event_Digest_Str *digest, uint8_t req_seq,
                               uint16_t max_cnt,
                               uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    /* 范围检查：1 ~ max_cnt */
    if((req_seq < 0x01U) || (req_seq > max_cnt))
    {
        return -RT_EINVAL;
    }

    /* 无记录 或 序号超过当前已存条数 → 填FF，正常应答 */
    if((digest->eventCnt == 0) || (req_seq > digest->eventCnt))
    {
        rt_memset(data, 0xFF, capacity);
        *data_len = capacity;
        return RT_EOK;
    }

    return RT_EOK;  /* 检查通过，调用者继续处理 */
}

/* 功率控制事件总次数（DI1=02，DI0=01~0C/FF） */
rt_err_t dlt645_read_p_ctrl_event_count(const Dlt645PointTypeDef *point, uint32_t id,
                                        uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t  inv_idx;
    uint8_t  evt_class;
    uint8_t *p_cnt_base;
    uint16_t cnt;
    uint8_t  i;

    (void)point;  /* 当前未使用 */

    /* ---------- 参数检查 ---------- */
    inv_idx = id & 0xFF;
    if((data == RT_NULL) || (data_len == RT_NULL))
    {
        return -RT_EINVAL;
    }
    if(inv_idx == 0xFF)
    {
        if(capacity < (EVENT_MAX_INVERTER_NUM * 3U)) return -RT_EINVAL;
    }
    else
    {
        if(capacity < 3U) return -RT_EINVAL;
    }

    /* ---------- 确定事件类型 ---------- */

    uint8_t di1 = (id >> 8) & 0xFF;

    rt_kprintf("[%s] id=0x%08X di1=0x%02X", __func__, id, (id >> 8) & 0xFF);
    switch (di1) {
        case 0x02:  /* 有功控制次数 */
            evt_class = ETP_PV_INV_P_CTRL;
            break;
        case 0x04:  /* 无功控制次数 */
            evt_class = ETP_PV_INV_Q_CTRL;
            break;
        case 0x08:  /* 有功时段控制次数 */
            evt_class = ETP_PV_INV_P_PERIOD_CTRL;
            break;
        default:
            return -RT_EINVAL;  /* 非法 DI1，直接报错 */
    }

    /* ---------- 取计数器基址 ---------- */
    p_cnt_base = &Event_Management[evt_class].buf[
                   sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str)];

    if(inv_idx == 0xFF)
    {
        /* 读所有逆变器计数 */
        for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++){
            cnt = (uint16_t)(p_cnt_base[i * 2] | (p_cnt_base[i * 2 + 1] << 8));
            dlt645_encode_bcd(cnt, &data[i * 3], 3U, RT_FALSE);
        }
        *data_len = EVENT_MAX_INVERTER_NUM * 3U;
    }
    else if((inv_idx >= 0x01) && (inv_idx <= EVENT_MAX_INVERTER_NUM))
    {
        /* 读单个逆变器计数 */
        uint8_t offset = (inv_idx - 1) * 2;
        cnt = (uint16_t)(p_cnt_base[offset] | (p_cnt_base[offset + 1] << 8));
        dlt645_encode_bcd(cnt, data, 3U, RT_FALSE);
        *data_len = 3U;
    }
    else
    {
        return -RT_EINVAL;
    }

    return RT_EOK;
}

//功率控制事件
rt_err_t dlt645_read_power_ctrl_event_record(const Dlt645PointTypeDef *point, uint32_t id,
                                             uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t  req_seq;
    uint8_t  di1;
    uint8_t  evt_class;
    uint16_t actual_idx;
    uint16_t max_cnt;
    struct Event_Digest_Str *p_digest;
    PowerControlEvent_t *p_record;
    uint8_t *p_base;
    uint8_t *p;
    uint8_t  i;
    rt_err_t ret;

    /* ---------- 参数检查 ---------- */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) || (capacity < 73U))
    {
        return -RT_EINVAL;
    }

    /* ---------- 解析请求序号和事件子类 ---------- */
    req_seq = (uint8_t)(id & 0xFF);
    di1     = (id >> 8) & 0xFF;

    switch (di1) {
        case 0x03:  /* 有功控制记录 */
            evt_class = ETP_PV_INV_P_CTRL;
            break;
        case 0x05:  /* 无功控制记录 */
            evt_class = ETP_PV_INV_Q_CTRL;
            break;
        case 0x09:  /* 有功时段控制记录 */
            evt_class = ETP_PV_INV_P_PERIOD_CTRL;
            break;
        default:
            return -RT_EINVAL;  /* 非法 DI1，直接报错（之前是静默走默认，坑就在这） */
    }

    /* ---------- 获取摘要指针 ---------- */
    p_digest = _get_evt_digest(evt_class);
    if(p_digest == RT_NULL)
    {
        return -RT_EINVAL;
    }

    /* ---------- 序号合法性检查 ---------- */
    max_cnt = Event_Management[evt_class].Event_Max_Cnt;

    ret = _check_req_seq(p_digest, req_seq, max_cnt, data, 73U, data_len);
    if(ret != RT_EOK)
    {
        return ret;  /* 范围非法，返回错误 */
    }
    /* 无记录或超序号：_check_req_seq 已填全 FF，直接返回成功 */
    if((p_digest->eventCnt == 0) || (req_seq > p_digest->eventCnt))
    {
        return RT_EOK;
    }

    /* ---------- 计算环形索引 ---------- */
    actual_idx = (p_digest->tailIdx + max_cnt - req_seq) % max_cnt;

    /* ---------- 定位记录数据基址 ---------- */
    p_base = &Event_Management[evt_class].buf[
                sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str) + 24];

    p_record = (PowerControlEvent_t *)(p_base + actual_idx * sizeof(PowerControlEvent_t));

    /* ---------- 组包应答数据（73字节） ---------- */
    p = data;
    rt_memset(p, 0x00, 73U);

    /* 发生时刻 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->start_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6;

    /* 结束时刻 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->end_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6;

    /* 事件类型 (1字节) */
    *p++ = p_record->event_type;

    /* 调控结果 (12字节) */
    for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++)
    {
        p[i] = p_record->control_result[i];
    }
    p += 12;

    /* 调控值 (12×4=48字节，int32_t 小端) */
    for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++)
    {
        uint8_t *vp = p + i * 4;
        if(dlt645_encode_bcd(p_record->control_value[i], vp, 4U, RT_TRUE) != RT_EOK)
        {
            rt_memset(vp, 0xFF, 4U);
        }
    }
    p += 48;

    *data_len = 73U;
    return RT_EOK;
}

/**
 * @brief 功率因数越限事件总次数读取
 * @note  数据标识: 0x03E61301, 掩码 0xFFFFFF00
 *        DI0=0x01~0x0C: 指定逆变器次数 (3字节BCD)
 *        DI0=0xFF:       所有逆变器次数 (36字节BCD)
 */
rt_err_t dlt645_read_power_factor_count(const Dlt645PointTypeDef *point, uint32_t id,
                                        uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t  sub_idx;
    uint8_t  evt_class;
    uint8_t *p_cnt_base;
    uint16_t cnt;
    uint8_t  i;

    (void)point;

    /* ---------- 参数检查 ---------- */
    sub_idx = id & 0xFF;
    if((data == RT_NULL) || (data_len == RT_NULL))
    {
        return -RT_EINVAL;
    }

    if(sub_idx == 0xFF)
    {
        if(capacity < (EVENT_MAX_INVERTER_NUM * 3U)) return -RT_EINVAL;
    }
    else
    {
        if(capacity < 3U) return -RT_EINVAL;
    }

    /* ---------- 取计数器基址 ---------- */
    evt_class = ETP_PV_INV_PF_CTRL;
    p_cnt_base = &Event_Management[evt_class].buf[
                   sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str)];

    if(sub_idx == 0xFF)
    {
        /* 读所有逆变器 */
        for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++)
        {
            /* uint8_t* 逐字节拼 uint16_t */
            cnt = (uint16_t)(p_cnt_base[i * 2] | (p_cnt_base[i * 2 + 1] << 8));
            dlt645_encode_bcd(cnt, &data[i * 3], 3U, RT_FALSE);
        }
        *data_len = EVENT_MAX_INVERTER_NUM * 3U;  /* 12×3 = 36字节 */
    }
    else if((sub_idx >= 0x01) && (sub_idx <= EVENT_MAX_INVERTER_NUM))
    {
        /* 读指定逆变器 */
        uint8_t offset = (sub_idx - 1) * 2;
        cnt = (uint16_t)(p_cnt_base[offset] | (p_cnt_base[offset + 1] << 8));
        dlt645_encode_bcd(cnt, data, 3U, RT_FALSE);
        *data_len = 3U;
    }
    else
    {
        return -RT_EINVAL;
    }

    return RT_EOK;
}

/**
 * @brief 功率因数越限事件第N条记录读取
 * @note  数据标识: 0x03E61302, 掩码 0xFFFFFF00, DI0=seq(1~50)
 *        输出48字节: 起始时间(6) + 结束时间(6) + 调控结果(12) + 调控值(24)
 */
rt_err_t dlt645_read_power_factor_record(const Dlt645PointTypeDef *point, uint32_t id,
                                         uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t  req_seq;
    uint16_t actual_idx;
    uint16_t max_cnt;
    uint8_t  evt_class;
    struct Event_Digest_Str *p_digest;
    PowerFactorEvent_t *p_record;
    uint8_t *p_base;
    uint8_t *p;
    uint8_t  i;
    rt_err_t ret;

    /* ---------- 参数检查 ---------- */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) || (capacity < 48U))
    {
        return -RT_EINVAL;
    }

    /* ---------- 解析请求序号 ---------- */
    req_seq = (uint8_t)(id & 0xFF);
    evt_class = ETP_PV_INV_PF_CTRL;

    /* ---------- 获取摘要指针 ---------- */
    p_digest = _get_evt_digest(evt_class);
    if(p_digest == RT_NULL)
    {
        return -RT_EINVAL;
    }

    /* ---------- 序号合法性检查 ---------- */
    max_cnt = Event_Management[evt_class].Event_Max_Cnt;

    ret = _check_req_seq(p_digest, req_seq, max_cnt, data, 48U, data_len);
    if(ret != RT_EOK)
    {
        return ret;
    }
    if((p_digest->eventCnt == 0) || (req_seq > p_digest->eventCnt))
    {
        return RT_EOK;
    }

    /* ---------- 计算环形索引 ---------- */
    actual_idx = (p_digest->tailIdx + max_cnt - req_seq) % max_cnt;

    /* ---------- 定位记录数据基址 ---------- */
    /* buf布局: Event_Digest_Str + Event_Desc_Str + pf_event_cnt[12](24字节) + 记录数组 */
    p_base = &Event_Management[evt_class].buf[
                sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str) + 24];

    p_record = (PowerFactorEvent_t *)(p_base + actual_idx * sizeof(PowerFactorEvent_t));

    /* ---------- 组包应答数据（48字节） ---------- */
    p = data;
    rt_memset(p, 0x00, 48U);

    /* 起始时间 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->start_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6;

    /* 结束时间 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->end_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6;

    /* 调控结果 (12字节, 逐台逆变器) */
    for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++)
    {
        p[i] = p_record->control_result[i];
    }
    p += 12;

    /* 调控值 (12×2=24字节, int16_t 小端) */
    for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++)
    {
        uint8_t *vp = p + i * 2;
        if(dlt645_encode_bcd((int32_t)p_record->inv_values[i], vp, 2U, RT_TRUE) != RT_EOK)
        {
            vp[0] = 0xFF; vp[1] = 0xFF;
        }
    }
    p += 24;

    *data_len = 48U;
    return RT_EOK;
}


/**
 * @brief 读取电压越限事件总次数（数据标识 03E61100）
 * @note  计数为 uint16_t，转成 3 字节 BCD（XXXXXX 格式，高位补0）
 */
rt_err_t dlt645_read_volt_over_limit_count(const Dlt645PointTypeDef *point, uint32_t id,
                                           uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint16_t *p_cnt;
    uint32_t count;

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) || (capacity < 3U))
    {
        return -RT_EINVAL;
    }

    /* 获取计数指针：buf[24] 处，uint16_t */
    p_cnt = (uint16_t *)&Event_Management[ETP_VOLT_OVER_LIMIT].buf[
                sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str)];

    count = *p_cnt;
    if(count > 999999U)
    {
        count = 999999U;   /* BCD 最大 999999 */
    }

    /* 编码为 3 字节压缩 BCD */
    if(dlt645_encode_bcd(count, data, 3U, RT_FALSE) != RT_EOK)
    {
        return -RT_EINVAL;
    }

    *data_len = 3U;
    return RT_EOK;
}

/**
 * @brief 读取电压越限事件记录（数据标识 03E61101~03E61132）
 * @note  每条记录固定 24 字节：时间(6+6) + 越限电压A/B/C(2 * 3) + 恢复电压A/B/C(2 * 3)
 */
rt_err_t dlt645_read_volt_over_limit_record(const Dlt645PointTypeDef *point, uint32_t id,
                                            uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t req_seq;      /* 请求序号：1=上1次(最近), 2=上2次... */
    uint16_t actual_idx;  /* 环形缓冲区中的实际索引 */
    struct Event_Digest_Str *p_digest;
    VoltageOverLimit_t *p_record;
    uint8_t *p_base;
    uint8_t *p;

    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) || (capacity < 24U))
    {
        return -RT_EINVAL;
    }

    req_seq = (uint8_t)(id & 0xFF);
    if((req_seq < 0x01U) || (req_seq > 0x32U))
    {
        return -RT_EINVAL;
    }

    /* 解析环形队列摘要 */
    p_digest = (struct Event_Digest_Str *)Event_Management[ETP_VOLT_OVER_LIMIT].buf;

    if(p_digest->eventCnt == 0)
    {
        rt_memset(data, 0xFF, 24U);
        *data_len = 24U;
        return RT_EOK;
    }

    if(req_seq > p_digest->eventCnt)
    {
        rt_memset(data, 0xFF, 24U);
        *data_len = 24U;
        return RT_EOK;
    }

    uint16_t max_cnt = Event_Management[ETP_VOLT_OVER_LIMIT].Event_Max_Cnt;

    /* 计算环形缓冲区索引 */
    actual_idx = (p_digest->tailIdx + max_cnt - req_seq) % max_cnt;

    /* 定位记录数据 */
    p_base = &Event_Management[ETP_VOLT_OVER_LIMIT].buf[
                sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str) + 2];
    p_record = (VoltageOverLimit_t *)(p_base + actual_idx * sizeof(VoltageOverLimit_t));

    /* 编码24字节数据 */
    p = data;
    rt_memset(p, 0x00, 24U);

    /* 发生时刻 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->start_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6U;

    /* 结束时刻 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->end_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6U;

    /* 越限电压 A/B/C (A相正常，B/C相填0xFF) */
    /* A相：2字节 */
    if(dlt645_encode_bcd(p_record->over_limit_vol_a, p, 2U, RT_FALSE) != RT_EOK)
    {
        p[0] = 0xFF; p[1] = 0xFF;
    }
    /* B相：未配置，2字节全FF */
    p[2] = 0xFF;
    p[3] = 0xFF;
    /* C相：未配置，2字节全FF */
    p[4] = 0xFF;
    p[5] = 0xFF;
    p += 6U;

    /* 恢复电压 A/B/C (A相正常，B/C相填0xFF) */
    /* A相：2字节 */
    if(dlt645_encode_bcd(p_record->recover_vol_a, p, 2U, RT_FALSE) != RT_EOK)
    {
        p[0] = 0xFF; p[1] = 0xFF;
    }
    /* B相：未配置，2字节全FF */
    p[2] = 0xFF;
    p[3] = 0xFF;
    /* C相：未配置，2字节全FF */
    p[4] = 0xFF;
    p[5] = 0xFF;

    *data_len = 24U;
    return RT_EOK;
}

/**
 * @brief 通信异常事件总次数读取
 * @note  数据标识: 0x03E61501, 掩码 0xFFFFFF00
 *        DI0=0x01~0x0C: 指定逆变器次数 (3字节BCD)
 *        DI0=0xFF:       所有逆变器次数 (36字节BCD)
 */
rt_err_t dlt645_read_comm_err_count(const Dlt645PointTypeDef *point, uint32_t id,
                                    uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t  sub_idx;
    uint8_t  evt_class;
    uint8_t *p_cnt_base;
    uint16_t cnt;
    uint8_t  i;

    (void)point;

    /* ---------- 参数检查 ---------- */
    sub_idx = id & 0xFF;
    if((data == RT_NULL) || (data_len == RT_NULL))
    {
        return -RT_EINVAL;
    }

    if(sub_idx == 0xFF)
    {
        if(capacity < (EVENT_MAX_INVERTER_NUM * 3U)) return -RT_EINVAL;
    }
    else
    {
        if(capacity < 3U) return -RT_EINVAL;
    }

    /* ---------- 取计数器基址 ---------- */
    evt_class = ETP_PV_INV_COMM_ERR;
    p_cnt_base = &Event_Management[evt_class].buf[sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str)];

    if(sub_idx == 0xFF)
    {
        /* 读所有逆变器 */
        for(i = 0; i < EVENT_MAX_INVERTER_NUM; i++)
        {
            cnt = (uint16_t)(p_cnt_base[i * 2] | (p_cnt_base[i * 2 + 1] << 8));
            dlt645_encode_bcd(cnt, &data[i * 3], 3U, RT_FALSE);
        }
        *data_len = EVENT_MAX_INVERTER_NUM * 3U;  /* 12×3 = 36字节 */
    }
    else if((sub_idx >= 0x01) && (sub_idx <= EVENT_MAX_INVERTER_NUM))
    {
        /* 读指定逆变器 */
        uint8_t offset = (sub_idx - 1) * 2;
        cnt = (uint16_t)(p_cnt_base[offset] | (p_cnt_base[offset + 1] << 8));
        dlt645_encode_bcd(cnt, data, 3U, RT_FALSE);
        *data_len = 3U;
    }
    else
    {
        return -RT_EINVAL;
    }

    return RT_EOK;
}

/**
 * @brief 通信异常事件第N条记录读取
 * @note  数据标识: 0x03E61502, 掩码 0xFFFFFF00, DI0=seq(1~50)
 *        输出13字节: 起始时间(6) + 结束时间(6) + 逆变器ID(1)
 */
rt_err_t dlt645_read_comm_err_record(const Dlt645PointTypeDef *point, uint32_t id,
                                     uint8_t *data, uint16_t capacity, uint16_t *data_len)
{
    uint8_t  req_seq;
    uint16_t actual_idx;
    uint16_t max_cnt;
    uint8_t  evt_class;
    struct Event_Digest_Str *p_digest;
    CommErrEvent_t *p_record;
    uint8_t *p_base;
    uint8_t *p;
    rt_err_t ret;

    /* ---------- 参数检查 ---------- */
    if((point == RT_NULL) || (data == RT_NULL) || (data_len == RT_NULL) || (capacity < 13U))
    {
        return -RT_EINVAL;
    }

    /* ---------- 解析请求序号 ---------- */
    req_seq = (uint8_t)(id & 0xFF);
    evt_class = ETP_PV_INV_COMM_ERR;

    /* ---------- 获取摘要指针 ---------- */
    p_digest = _get_evt_digest(evt_class);
    if(p_digest == RT_NULL)
    {
        return -RT_EINVAL;
    }

    /* ---------- 序号合法性检查 ---------- */
    max_cnt = Event_Management[evt_class].Event_Max_Cnt;

    ret = _check_req_seq(p_digest, req_seq, max_cnt, data, 13U, data_len);
    if(ret != RT_EOK)
    {
        return ret;
    }
    if((p_digest->eventCnt == 0) || (req_seq > p_digest->eventCnt))
    {
        return RT_EOK;
    }

    /* ---------- 计算环形索引 ---------- */
    actual_idx = (p_digest->tailIdx + max_cnt - req_seq) % max_cnt;

    /* ---------- 定位记录数据基址 ---------- */
    /* buf布局: Event_Digest_Str + Event_Desc_Str + comm_err_event_cnt[12](24字节) + 记录数组 */
    p_base = &Event_Management[evt_class].buf[sizeof(struct Event_Digest_Str) + sizeof(struct Event_Desc_Str) + 24];

    p_record = (CommErrEvent_t *)(p_base + actual_idx * sizeof(CommErrEvent_t));

    /* ---------- 组包应答数据（13字节） ---------- */
    p = data;
    rt_memset(p, 0x00, 13U);

    /* 起始时间 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->start_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6;

    /* 结束时间 (6字节 BCD) */
    if(dlt645_encode_bcd_time(&p_record->end_time, p, 6U) != RT_EOK)
    {
        rt_memset(p, 0xFF, 6U);
    }
    p += 6;

    /* 逆变器ID (1字节) */
    *p++ = p_record->inv_id;

    *data_len = 13U;
    return RT_EOK;
}


