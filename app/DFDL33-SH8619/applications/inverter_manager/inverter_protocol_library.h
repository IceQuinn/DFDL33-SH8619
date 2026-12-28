/* Copyright (c) 2026 SPDX-License-Identifier: Apache-2.0 */

#ifndef APPLICATIONS_INVERTER_PROTOCOL_LIBRARY_H
#define APPLICATIONS_INVERTER_PROTOCOL_LIBRARY_H

#include <stdint.h>
#include <rtthread.h>

#include "user_comm.h"
#include "inverter_archive.h"
#include "meas_cfg.h"
#include "AB_check.h"

#ifdef __cplusplus
extern "C" {
#endif


/* 逆变器协议库固定提供100条厂家协议配置。 */
#define INVERTER_PROTOCOL_LIBRARY_COUNT             100
#define INVERTER_PROTOCOL_DEFAULT_COUNT             15
#define INVERTER_PROTOCOL_LIBRARY_VERSION           15
#define INVERTER_PROTOCOL_INVALID                   0
#define INVERTER_PROTOCOL_VALID                     1


/* 使用 0xFFFF 表示某个厂家不支持或未配置该寄存器。 */
#define INVERTER_PROTOCOL_REGISTER_UNUSED           UINT16_C(0xFFFF)

/* Modbus寄存器的数据解析类型统一使用user_comm.h中的enum data_type。 */
/* 多字节数据排列方式。
 * 字母表示数据从最高有效字节到最低有效字节的正常顺序。例如32位数值的
 * 标准大端顺序为ABCD；CDAB表示两个16位寄存器交换；BADC表示每个寄存器
 * 内的两个字节交换；DCBA表示所有字节完全反序。 */
typedef enum Type_Byte
{
    /* 16位数据表示AB，32位数据表示ABCD。 */
    Type_Byte_ABCD = 0,

    /* 16位数据表示BA，32位数据表示CDAB。 */
    Type_Byte_CDAB = 1,

    /* 仅用于32位数据，表示BADC。 */
    Type_Byte_BADC = 2,

    /* 仅用于32位数据，表示DCBA。 */
    Type_Byte_DCBA = 3
} Type_Byte_t;

/* 变量类、参数类和控制类共用的Modbus RTU寄存器描述，不保存实时数据。
 * 同一个结构既用于只读抄读点，也用于可写控制点，读写语义由使用位置决定：
 * 变量类/参数类的第4字节为读功能码(0x03读保持/0x04读输入)；
 * 控制类5个调节点的第4字节为写功能码(0x06写单个/0x10写多个)。
 * 读写寄存器个数为1～16，控制类写入时0x06只允许1个寄存器。 */
#pragma pack(1)
typedef struct Inv_RegBlk
{
    /* Modbus RTU请求报文中直接使用的16位寄存器地址，不保存40001等其他表示形式，也不在使用时执行地址转换。 */
    uint16_t reg_addr;

    /* 连续读写的16位Modbus寄存器个数。 */
    uint8_t reg_cnt;

    /* Modbus RTU功能码：只读点表示读功能码0x03/0x04；控制点表示写功能码0x06/0x10；0表示未配置。 */
    uint8_t func_code;

    /* 数据类型占bit0～bit3，使用user_comm.h中的TYPE_*值，取值范围0～15。 */
    uint16_t data_type : 4;

    /* 字节序占bit4～bit7，使用Type_Byte_t，取值范围0～15。 */
    uint16_t byte_order : 4;

    /* 小数位数占bit8～bit11，取值范围0～15。 */
    uint16_t decimal_places : 4;

    /* bit12～bit15预留。 */
    uint16_t reserved : 4;
} Inv_RegBlk_t;

/* 统一寄存器块由地址2字节、寄存器个数1字节、功能码1字节和数据格式2字节组成，共6字节。 */
#define INV_REG_BLK_SIZE                            6
typedef char Inv_RegBlkSizeCheck_t[
    (sizeof(Inv_RegBlk_t) == INV_REG_BLK_SIZE) ? 1 : -1];

/* 控制类5个调节点与变量类使用完全相同的寄存器描述结构，写入值由调用方提供。
 * 保留该别名是为了让控制类代码继续使用控制语义的类型名，布局与Inv_RegBlk_t完全相同。 */
typedef Inv_RegBlk_t Inv_CtrlRegBlk_t;
typedef Inv_RegBlk_t Inv_ReadRegBlk_t;

/* 普通控制寄存器块与统一寄存器块同为6字节，第4字节为写功能码0x06/0x10。 */
#define INV_CTRL_REG_BLK_SIZE                       6
typedef char Inv_CtrlRegBlkSizeCheck_t[
    (sizeof(Inv_CtrlRegBlk_t) == INV_CTRL_REG_BLK_SIZE) ? 1 : -1];

/* 读寄存器配置与统一寄存器块同为6字节，第4字节为读功能码0x03/0x04。 */
#define INV_READ_REG_BLK_SIZE                       6
typedef char Inv_ReadRegBlkSizeCheck_t[
    (sizeof(Inv_ReadRegBlk_t) == INV_READ_REG_BLK_SIZE) ? 1 : -1];

/* 开机、关机固定命令使用的控制寄存器描述，包含协议规定的默认写入值。 */
typedef struct Inv_CtrlDefaultRegBlk
{
    /* 与普通控制寄存器块保持相同的地址、写功能码和数据格式布局。 */
    uint16_t reg_addr;       /* Modbus写请求直接使用的16位控制寄存器起始地址。 */
    uint8_t reg_cnt;         /* 固定命令连续写入的16位寄存器数量。 */
    uint8_t write_func_code; /* 固定命令使用的0x06或0x10写功能码。 */

    uint16_t data_type : 4;
    uint16_t byte_order : 4;
    uint16_t decimal_places : 4;
    uint16_t reserved : 4;

    /* 执行固定命令时使用的2字节原始写入值；发送前按照data_type和byte_order转换。 */
    uint16_t write_default_val;
} Inv_CtrlDefaultRegBlk_t;

/* 带默认值的控制寄存器块由普通控制字段6字节和默认写入值2字节组成，共8字节。 */
#define INV_CTRL_DEFAULT_REG_BLK_SIZE               8
typedef char Inv_CtrlDefaultRegBlkSizeCheck_t[
    (sizeof(Inv_CtrlDefaultRegBlk_t) == INV_CTRL_DEFAULT_REG_BLK_SIZE) ? 1 : -1];

/* 逆变器识别使用的特征数据，描述特征寄存器的读取和解析方式。 */
typedef struct Inv_Feature
{
    /* Modbus RTU请求报文中直接使用的16位特征寄存器起始地址。 */
    uint16_t reg_addr;

    /* 连续读取的16位Modbus寄存器个数。 */
    uint8_t reg_cnt;

    /* Modbus RTU读寄存器功能码，例如0x03表示读保持寄存器、0x04表示读输入寄存器。 */
    uint8_t read_func_code;

    /* 数据类型占bit0～bit3，取值范围0～15。 */
    uint16_t data_type : 4;

    /* 字节序占bit4～bit7，取值范围0～15。 */
    uint16_t byte_order : 4;

    /* 小数位数占bit8～bit11，取值范围0～15。 */
    uint16_t decimal_places : 4;

    /* bit12～bit15预留。 */
    uint16_t reserved : 4;

    /* 自动识别有效范围的4字节下限值，读取值等于下限时也认为有效。 */
    uint32_t lower_limit;

    /* 自动识别有效范围的4字节上限值，读取值等于上限时也认为有效。 */
    uint32_t upper_limit;
} Inv_Feature_t;

/* 特征数据由地址2字节、寄存器个数1字节、读功能码1字节、数据格式2字节及上下限各4字节组成，共14字节。 */
#define INV_FEATURE_SIZE                            14
typedef char Inv_FeatureSizeCheck_t[
    (sizeof(Inv_Feature_t) == INV_FEATURE_SIZE) ? 1 : -1];


/* 数据类：运行过程中周期采集的只读数据。*/
typedef struct Inv_ProtoData
{
    /* A、B、C三相电压寄存器，每相独立配置Modbus RTU寄存器地址和读功能码。 */
    Inv_RegBlk_t Ux[ENUM_PHASE_MAX];

    /* A、B、C三相电流寄存器，每相独立配置Modbus RTU寄存器地址和读功能码。 */
    Inv_RegBlk_t Ix[ENUM_PHASE_MAX];

    /* A、B、C三相及总有功功率寄存器，数组下标使用ENUM_PA/PB/PC/PT。 */
    Inv_RegBlk_t Px[ENUM_PMAX];

    /* A、B、C三相及总无功功率寄存器，数组下标使用ENUM_QA/QB/QC/QT。 */
    Inv_RegBlk_t Qx[ENUM_QMAX];

    /* A、B、C三相及总功率因数寄存器，数组下标使用ENUM_PFA/PFB/PFC/PFT。 */
    Inv_RegBlk_t PFx[ENUM_PFMAX];

} Inv_ProtoData_t;


/* 当前字段布局在1字节对齐下应固定占用108字节：
 * 三相电压、三相电流               3×6×2 = 36字节
 * 三相及总有功、无功、功率因数     4×6×3 = 72字节
 * 合计108字节
 * 使用C99兼容的负数组长度方式执行编译期检查；后续增删字段却没有同步更新
 * 期望大小时，编译器会直接报错。 */
#define INV_PROTO_DATA_SIZE                         108
typedef char Inv_ProtoDataSizeCheck_t[
    (sizeof(Inv_ProtoData_t) == INV_PROTO_DATA_SIZE) ? 1 : -1];

/* 参数类：逆变器的只读基础参数。 本需求将参数类定义为只读。如果某厂家允许修改设定电压，应另外在控制类 中增加对应写入点，不能直接改变参数类的访问语义。 */
typedef struct Inv_ProtoParam
{
    /* 设备编号或序列号，可能是整数、BCD或ASCII字符串。 */
    Inv_RegBlk_t dev_no;

    /* PV额定有功功率。 */
    Inv_RegBlk_t Pn; /* 逆变器额定有功功率寄存器配置。 */

    /* PV额定无功功率。 */
    Inv_RegBlk_t Qn; /* 逆变器额定无功功率寄存器配置。 */

    /* 逆变器设定电压。 */
    Inv_RegBlk_t set_volt;

    /* 输出类型，例如单相、三相三线或三相四线，通常为枚举或位域。 */
    Inv_RegBlk_t output_type;

} Inv_ProtoParam_t;

/* 参数类包含5个只读寄存器块，按1字节对齐后共5×6=30字节。 */
#define INV_PROTO_PARAM_SIZE                        30
typedef char Inv_ProtoParamSizeCheck_t[
    (sizeof(Inv_ProtoParam_t) == INV_PROTO_PARAM_SIZE) ? 1 : -1];

/* 控制类：用于写入控制命令的寄存器，以及回读控制结果使用的读寄存器。
 * 开机和关机可能共用同一个地址但写入值不同，也可能使用不同寄存器，因此
 * 使用两个独立的固定命令控制点。控制百分比及功率值按各自
 * decimal_places 转换。 */
typedef struct Inv_ProtoCtrl
{
    /* 逆变器开机控制寄存器。 */
    Inv_CtrlDefaultRegBlk_t pwr_on;

    /* 逆变器关机控制寄存器。 */
    Inv_CtrlDefaultRegBlk_t pwr_off;

    /* 有功功率数值写寄存器，功能码为0x06或0x10。 */
    Inv_CtrlRegBlk_t active_pwr_ctrl;

    /* 有功功率数值读寄存器，地址与写寄存器相同，功能码为0x03或0x04。 */
    Inv_ReadRegBlk_t active_pwr_read;

    /* 无功功率数值写寄存器，功能码为0x06或0x10。 */
    Inv_CtrlRegBlk_t reactive_pwr_ctrl;

    /* 无功功率数值读寄存器，地址与写寄存器相同，功能码为0x03或0x04。 */
    Inv_ReadRegBlk_t reactive_pwr_read;

    /* 功率因数写寄存器，功能码为0x06或0x10。 */
    Inv_CtrlRegBlk_t pwr_factor_ctrl;

    /* 功率因数读寄存器，地址与写寄存器相同，功能码为0x03或0x04。 */
    Inv_ReadRegBlk_t pwr_factor_read;

    /* 有功功率百分比写寄存器，功能码为0x06或0x10。 */
    Inv_CtrlRegBlk_t active_pwr_pct_ctrl;

    /* 有功功率百分比读寄存器，地址与写寄存器相同，功能码为0x03或0x04。 */
    Inv_ReadRegBlk_t active_pwr_pct_read;

    /* 无功功率百分比写寄存器，功能码为0x06或0x10。 */
    Inv_CtrlRegBlk_t reactive_pwr_pct_ctrl;

    /* 无功功率百分比读寄存器，地址与写寄存器相同，功能码为0x03或0x04。 */
    Inv_ReadRegBlk_t reactive_pwr_pct_read;
} Inv_ProtoCtrl_t;

/* 控制类包含2个带默认值控制点、5个写寄存器配置和5个读寄存器配置，共8×2+6×10=76字节。 */
#define INV_PROTO_CTRL_SIZE                         76
typedef char Inv_ProtoCtrlSizeCheck_t[
    (sizeof(Inv_ProtoCtrl_t) == INV_PROTO_CTRL_SIZE) ? 1 : -1];

/* 控制类需要回读的五类调节量数量：有功/无功数值、功率因数、有功/无功百分比。 */
#define INV_PROTO_CTRL_REG_COUNT                    5

/* 一条完整逆变器协议配置，包含数据类、参数类和控制类。 */
typedef struct Inv_Proto
{
    /* 与逆变器档案共用的厂家名称及规约版本。 */
    Inv_MfrInfo_t mfr_info;

    /* 上电识别逆变器厂家及协议时读取和比较的特征数据。 */
    Inv_Feature_t feature;

    /* 周期采集的只读运行数据。 */
    Inv_ProtoData_t data;

    /* 只读基础参数。 */
    Inv_ProtoParam_t param;

    /* 控制类。 */
    Inv_ProtoCtrl_t ctrl;

    /* 日发电量只读寄存器，按需求独立放在整条协议结构的末尾。 */
    Inv_RegBlk_t daily_energy;
} Inv_Proto_t;

typedef struct Inv_ProtoLib
{
    /* AB区校验头，仅描述整个协议库，不属于某一条厂家协议。 */
    rcd_head head;

    /* 每条协议对应一个有效标志：1表示有效，0表示未配置。 */
    uint8_t valid[INVERTER_PROTOCOL_LIBRARY_COUNT];

    /* 固定100条协议配置。 */
    Inv_Proto_t proto[INVERTER_PROTOCOL_LIBRARY_COUNT];
} Inv_ProtoLib_t;
#pragma pack()

/* 厂家信息34字节、特征数据14字节、数据类108字节、参数类30字节、控制类76字节、日发电量6字节，共268字节。 */
#define INV_PROTO_SIZE                              268
typedef char Inv_ProtoSizeCheck_t[
    (sizeof(Inv_Proto_t) == INV_PROTO_SIZE) ? 1 : -1];

/* AB头6字节、100个有效标志和100条268字节协议，共6+100+268×100=26906字节。 */
#define INV_PROTO_LIB_SIZE                          26906
typedef char Inv_ProtoLibSizeCheck_t[
    (sizeof(Inv_ProtoLib_t) == INV_PROTO_LIB_SIZE) ? 1 : -1];

/* 单个控制点最多支持的前置使能寄存器条数，用于配置数据表定义。 */
#define INV_PROTO_PREREG_MAX_COUNT                  8

/* 前置(使能)寄存器配置：开关机及五类调节控制各自一组。
 * 每组保存“首条配置指针 + 条数 + 步长”，指针指向各前置数据表中该厂家的
 * 首条配置成员。前置数据表的元素结构为{厂家ID, 前置配置}，厂家ID占1字节，
 * 因此相邻两条同名成员的间隔(步长)等于该元素结构的大小，并不恒等于
 * sizeof(Inv_CtrlDefaultRegBlk_t)，必须按步长逐个寻址，不能直接做数组下标。
 * 数据表内同厂家的多条配置必须连续排列。
 * 前置寄存器只保存在独立的前置协议库中，不进入268字节协议结构，
 * 因此协议库读写(04E70100)的报文格式保持不变。
 * 未配置时指针为RT_NULL且个数为0，由inv_proto_default_lib_init()清零后保持。 */
#pragma pack(1)
typedef struct Inv_ProtoPreReg
{
    /* 开机前置使能寄存器首条配置、条数及相邻两条成员之间的步长。 */
    const Inv_CtrlDefaultRegBlk_t *pwr_on_pre;
    uint8_t pwr_on_pre_cnt;
    uint16_t pwr_on_pre_stride;

    /* 关机前置使能寄存器首条配置、条数及相邻两条成员之间的步长。 */
    const Inv_CtrlDefaultRegBlk_t *pwr_off_pre;
    uint8_t pwr_off_pre_cnt;
    uint16_t pwr_off_pre_stride;

    /* 有功功率数值前置使能寄存器首条配置、条数及相邻两条成员之间的步长。 */
    const Inv_CtrlDefaultRegBlk_t *active_pwr_pre;
    uint8_t active_pwr_pre_cnt;
    uint16_t active_pwr_pre_stride;

    /* 无功功率数值前置使能寄存器首条配置、条数及相邻两条成员之间的步长。 */
    const Inv_CtrlDefaultRegBlk_t *reactive_pwr_pre;
    uint8_t reactive_pwr_pre_cnt;
    uint16_t reactive_pwr_pre_stride;

    /* 功率因数前置使能寄存器首条配置、条数及相邻两条成员之间的步长。 */
    const Inv_CtrlDefaultRegBlk_t *pwr_factor_pre;
    uint8_t pwr_factor_pre_cnt;
    uint16_t pwr_factor_pre_stride;

    /* 有功功率百分比前置使能寄存器首条配置、条数及相邻两条成员之间的步长。 */
    const Inv_CtrlDefaultRegBlk_t *active_pwr_pct_pre;
    uint8_t active_pwr_pct_pre_cnt;
    uint16_t active_pwr_pct_pre_stride;

    /* 无功功率百分比前置使能寄存器首条配置、条数及相邻两条成员之间的步长。 */
    const Inv_CtrlDefaultRegBlk_t *reactive_pwr_pct_pre;
    uint8_t reactive_pwr_pct_pre_cnt;
    uint16_t reactive_pwr_pct_pre_stride;
} Inv_ProtoPreReg_t;
#pragma pack()

/* 7组前置配置均为4字节指针加1字节个数加2字节步长，按1字节对齐合计7×7=49字节。 */
#define INV_PROTO_PREREG_SIZE                       49
typedef char Inv_ProtoPreRegSizeCheck_t[
    (sizeof(Inv_ProtoPreReg_t) == INV_PROTO_PREREG_SIZE) ? 1 : -1];

/* 前置协议库与协议库槽位一一对应，下标0～99对应协议槽位1～100。 */
#pragma pack(1)
typedef struct Inv_PreRegLib
{
    /* AB区校验头；首版不持久化时保持全0，不参与运行。 */
    rcd_head head;

    /* 100条协议各自的前置使能配置指针和条数。 */
    Inv_ProtoPreReg_t prereg[INVERTER_PROTOCOL_LIBRARY_COUNT];
} Inv_PreRegLib_t;
#pragma pack()

/* AB头6字节和100条49字节前置配置，共6+100×49=4906字节。 */
#define INV_PREREG_LIB_SIZE                         4906
typedef char Inv_PreRegLibSizeCheck_t[
    (sizeof(Inv_PreRegLib_t) == INV_PREREG_LIB_SIZE) ? 1 : -1];

/* 厂家特征数据表的一行：按厂家编号记录该厂家自动识别使用的特征寄存器与有效范围。
 * 特征表g_inv_feature的行顺序即自动识别的扫描顺序，同一厂家只占一行。
 * 厂家编号在本头文件中只按uint8_t保存，取值仍与inv_proto_default_lib.c中的厂家枚举值一致，
 * 对应RAM协议库槽位下标，由厂家编号枚举约束。 */
typedef struct Inv_Feature_Id
{
    uint8_t mfr_id;           /* 该行特征配置所属厂家编号，对应RAM协议库槽位下标。 */
    Inv_Feature_t feature;    /* 自动识别使用的特征寄存器配置和有效范围。 */
} Inv_Feature_Id_t;

/* 全局逆变器协议库，数组下标范围为0~99，前4项分别对应阳光、华为、固德威和锦浪。 */
extern Inv_ProtoLib_t g_inv_proto_lib;

/* 全局前置协议库，槽位下标与协议库完全一致。每槽只存前置配置指针和条数，不存配置副本，内容不参与协议库读写。 */
extern Inv_PreRegLib_t g_inv_prereg_lib;

/* 统计RAM协议库中有效槽位数量，返回范围为0～100。 */
uint8_t Inv_Proto_Valid_Count(void);

/* 按1～100槽位读取268字节协议；无效槽位以全FF返回，越界或缓冲区不足返回错误。 */
rt_err_t Inv_Proto_Read_Wire(uint16_t proto_number, uint8_t *wire_data, uint16_t capacity);

/* 校验并临时覆盖1～100槽位的268字节协议；全FF、重复厂家版本或非法结构返回错误。 */
rt_err_t Inv_Proto_Write_Wire(uint16_t proto_number, const uint8_t *wire_data, uint16_t data_len);

/* 按厂家枚举轮询各分项配置表，在同一厂家循环内重建RAM中的默认协议库和同槽号前置协议库。 */
void inv_proto_default_lib_init(void);

/* 按1~100的序号获取协议；有效和无效协议均返回对应指针，越界返回NULL。 */
const Inv_Proto_t *Inv_Proto_Get(uint16_t proto_number);

/* 打印前count条协议的全部内容；count为0时默认打印10条，最大打印100条。 */
void Inv_Proto_Print(uint16_t count);

/* 从Flash加载协议库，数据无效或版本不匹配时恢复4条默认协议。 */
void Inv_Proto_Init(void);

/* 按1～100协议序号取得前置配置，越界返回NULL。 */
const Inv_ProtoPreReg_t *Inv_PreReg_Get(uint16_t proto_number);

/* 取得内置厂家特征表的只读首地址，返回的有效行数由行数输出参数给出；
 * 表中每行顺序即自动识别发送特征请求的顺序。指针为空或count为空时返回RT_NULL。 */
const Inv_Feature_Id_t *Inv_Feature_Get_Table(uint16_t *count);

#ifdef __cplusplus
}
#endif

#endif /* APPLICATIONS_INVERTER_PROTOCOL_LIBRARY_H */
