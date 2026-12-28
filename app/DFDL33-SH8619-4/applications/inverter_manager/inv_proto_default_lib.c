/*
 * Copyright (c) 2006-2021, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2026-08-06     mutou       the first version
 */
#include "inverter_protocol_library.h"
#include <rtthread.h>

typedef enum Enum_Inv_Mfr_Id
{
    INV_MFR_SUNGROW_1 = 0,
    INV_MFR_HUAWEI_1,
    INV_MFR_HUAWEI_2,
    INV_MFR_GOODWE_1,
    INV_MFR_GOODWE_2,
    INV_MFR_GOODWE_3,
    INV_MFR_GOODWE_4,
    INV_MFR_GROWATT_1,
    INV_MFR_GROWATT_2,
    INV_MFR_SAJ_1,
    INV_MFR_SAJ_2,
    INV_MFR_SAJ_3,
    INV_MFR_JINLONG_1,
    INV_MFR_SOFAR_1,
    INV_MFR_SOFAR_2,
    INV_MFR_SINENG_1,
    INV_MFR_SINENG_2,
    INV_MFR_AUXSOL_1,
    INV_MFR_AUXSOL_2,
    INV_MFR_TEBA_1,
    INV_MFR_AISIWEI_1,
    INV_MFR_HSNV_1,
    INV_MFR_YHNJ_1,
    INV_MFR_YHNJ_2,
    INV_MFR_KSTAR_1,
    INV_MFR_CSI_1,
    INV_MFR_CHNT_1,
    INV_MFR_CHNT_2,
    INV_MFR_AFORE_1,
    INV_MFR_HUAWEIEMMA,
    INV_MFR_GWTIME_1,
    INV_MFR_CWH030_1,
    INV_MFR_MAX
}Enum_Inv_Mfr_Id_t;
// ----------------------------------------------------厂家信息
typedef struct Inv_Mfr_Id{
    Enum_Inv_Mfr_Id_t mfr_id; /* 用于把厂家信息装配到同编号默认协议。 */
    Inv_MfrInfo_t mfr_info;   /* 厂家ASCII名称和规约版本。 */
}Inv_Mfr_Id_t;
// 厂家特征数据表行结构Inv_Feature_Id_t定义在inverter_protocol_library.h中。
// ----------------------------------------------------厂家数据类
typedef struct Inv_ProtoData_Ua_Id{ // A相电压
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前A相电压配置所属厂家编号。 */
    Inv_RegBlk_t Ua;           /* A相电压只读寄存器配置。 */
}Inv_ProtoData_Ua_Id_t;
typedef struct Inv_ProtoData_Ub_Id{ // B相电压
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前B相电压配置所属厂家编号。 */
    Inv_RegBlk_t Ub;           /* B相电压只读寄存器配置。 */
}Inv_ProtoData_Ub_Id_t;
typedef struct Inv_ProtoData_Uc_Id{ // C相电压
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前C相电压配置所属厂家编号。 */
    Inv_RegBlk_t Uc;           /* C相电压只读寄存器配置。 */
}Inv_ProtoData_Uc_Id_t;
typedef struct Inv_ProtoData_Ia_Id{ // A相电流
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前A相电流配置所属厂家编号。 */
    Inv_RegBlk_t Ia;           /* A相电流只读寄存器配置。 */
}Inv_ProtoData_Ia_Id_t;
typedef struct Inv_ProtoData_Ib_Id{ // B相电流
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前B相电流配置所属厂家编号。 */
    Inv_RegBlk_t Ib;           /* B相电流只读寄存器配置。 */
}Inv_ProtoData_Ib_Id_t;
typedef struct Inv_ProtoData_Ic_Id{ // C相电流
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前C相电流配置所属厂家编号。 */
    Inv_RegBlk_t Ic;           /* C相电流只读寄存器配置。 */
}Inv_ProtoData_Ic_Id_t;
typedef struct Inv_ProtoData_Pa_Id{ // A相有功功率
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前A相有功功率配置所属厂家编号。 */
    Inv_RegBlk_t Pa;           /* A相有功功率只读寄存器配置。 */
}Inv_ProtoData_Pa_Id_t;
typedef struct Inv_ProtoData_Pb_Id{ // B相有功功率
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前B相有功功率配置所属厂家编号。 */
    Inv_RegBlk_t Pb;           /* B相有功功率只读寄存器配置。 */
}Inv_ProtoData_Pb_Id_t;
typedef struct Inv_ProtoData_Pc_Id{ // C相有功功率
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前C相有功功率配置所属厂家编号。 */
    Inv_RegBlk_t Pc;           /* C相有功功率只读寄存器配置。 */
}Inv_ProtoData_Pc_Id_t;
typedef struct Inv_ProtoData_Pt_Id{ // 总有功功率
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前总有功功率配置所属厂家编号。 */
    Inv_RegBlk_t Pt;           /* 总有功功率只读寄存器配置。 */
}Inv_ProtoData_Pt_Id_t;

typedef struct Inv_ProtoData_Qa_Id{ // A相无功功率
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前A相无功功率配置所属厂家编号。 */
    Inv_RegBlk_t Qa;           /* A相无功功率只读寄存器配置。 */
}Inv_ProtoData_Qa_Id_t;
typedef struct Inv_ProtoData_Qb_Id{ // B相无功功率
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前B相无功功率配置所属厂家编号。 */
    Inv_RegBlk_t Qb;           /* B相无功功率只读寄存器配置。 */
}Inv_ProtoData_Qb_Id_t;
typedef struct Inv_ProtoData_Qc_Id{ // C相无功功率
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前C相无功功率配置所属厂家编号。 */
    Inv_RegBlk_t Qc;           /* C相无功功率只读寄存器配置。 */
}Inv_ProtoData_Qc_Id_t;
typedef struct Inv_ProtoData_Qt_Id{ // 总无功功率
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前总无功功率配置所属厂家编号。 */
    Inv_RegBlk_t Qt;           /* 总无功功率只读寄存器配置。 */
}Inv_ProtoData_Qt_Id_t;
typedef struct Inv_ProtoData_PFa_Id{ // A相功率因数
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前A相功率因数配置所属厂家编号。 */
    Inv_RegBlk_t PFA;          /* A相功率因数只读寄存器配置。 */
}Inv_ProtoData_PFa_Id_t;
typedef struct Inv_ProtoData_PFb_Id{ // B相功率因数
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前B相功率因数配置所属厂家编号。 */
    Inv_RegBlk_t PFb;          /* B相功率因数只读寄存器配置。 */
}Inv_ProtoData_PFb_Id_t;
typedef struct Inv_ProtoData_PFc_Id{ // C相功率因数
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前C相功率因数配置所属厂家编号。 */
    Inv_RegBlk_t PFc;          /* C相功率因数只读寄存器配置。 */
}Inv_ProtoData_PFc_Id_t;
typedef struct Inv_ProtoData_PFt_Id{ // 总功率因数
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前总功率因数配置所属厂家编号。 */
    Inv_RegBlk_t PFt;          /* 总功率因数只读寄存器配置。 */
}Inv_ProtoData_PFt_Id_t;
// ----------------------------------------------------厂家参数
typedef struct Inv_dev_no_Id{   // 设备编号或序列号
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前设备编号配置所属厂家编号。 */
    Inv_RegBlk_t dev_no;       /* 设备编号或序列号只读寄存器配置。 */
}Inv_dev_no_Id_t;
typedef struct Inv_Pn_Id{ /* PV额定有功功率协议配置项。 */
    Enum_Inv_Mfr_Id_t mfr_id;         /* 当前额定有功功率配置所属厂家编号。 */
    Inv_RegBlk_t Pn;                   /* PV额定有功功率只读寄存器配置。 */
} Inv_Pn_Id_t;
typedef struct Inv_Qn_Id{ /* PV额定无功功率协议配置项。 */
    Enum_Inv_Mfr_Id_t mfr_id;           /* 当前额定无功功率配置所属厂家编号。 */
    Inv_RegBlk_t Qn;                     /* PV额定无功功率只读寄存器配置。 */
} Inv_Qn_Id_t;
typedef struct Inv_set_volt_Id{ // 逆变器设定电压
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前设定电压配置所属厂家编号。 */
    Inv_RegBlk_t set_volt;     /* 逆变器设定电压只读寄存器配置。 */
}Inv_set_volt_Id_t;
typedef struct Inv_output_type_Id{ // 输出类型
    Enum_Inv_Mfr_Id_t mfr_id; /* 当前输出类型配置所属厂家编号。 */
    Inv_RegBlk_t output_type;  /* 单相或三相等输出类型只读寄存器配置。 */
}Inv_output_type_Id_t;
typedef struct Inv_daily_energy_Id{ // 日发电量
    Enum_Inv_Mfr_Id_t mfr_id;       /* 当前日发电量配置所属厂家编号。 */
    Inv_RegBlk_t daily_energy;   /* 日发电量只读寄存器配置。 */
}Inv_daily_energy_Id_t;
// ----------------------------------------------------厂家控制类
typedef struct Inv_pwr_on_pre_Id {                  /* 开机前置 */
    Enum_Inv_Mfr_Id_t mfr_id;                       /* 厂家编号。 */
    Inv_CtrlDefaultRegBlk_t pwr_on_pre;             /* 前置寄存器 + 固定使能值。 */
} Inv_pwr_on_pre_Id_t;
typedef struct Inv_pwr_on_Id{ // 逆变器开机控制寄存器
    Enum_Inv_Mfr_Id_t mfr_id;          /* 当前开机控制配置所属厂家编号。 */
    Inv_CtrlDefaultRegBlk_t pwr_on;     /* 开机寄存器及固定默认写入值。 */
}Inv_pwr_on_Id_t;
typedef struct Inv_pwr_off_pre_Id {                 /* 关机前置 */
    Enum_Inv_Mfr_Id_t mfr_id;                       /* 厂家编号。 */
    Inv_CtrlDefaultRegBlk_t pwr_off_pre;            /* 前置寄存器 + 固定使能值。 */
} Inv_pwr_off_pre_Id_t;
typedef struct Inv_pwr_off_Id{ // 逆变器关机控制寄存器
    Enum_Inv_Mfr_Id_t mfr_id;          /* 当前关机控制配置所属厂家编号。 */
    Inv_CtrlDefaultRegBlk_t pwr_off;    /* 关机寄存器及固定默认写入值。 */
}Inv_pwr_off_Id_t;
typedef struct Inv_active_pwr_pre_Id {              /* 有功功率数值前置 */
    Enum_Inv_Mfr_Id_t mfr_id;                       /* 厂家编号。 */
    Inv_CtrlDefaultRegBlk_t active_pwr_pre;         /* 前置寄存器 + 固定使能值。 */
} Inv_active_pwr_pre_Id_t;
typedef struct Inv_active_pwr_ctrl_Id{ // 有功功率数值控制寄存器
    Enum_Inv_Mfr_Id_t mfr_id;        /* 当前有功数值控制配置所属厂家编号。 */
    Inv_CtrlRegBlk_t active_pwr_ctrl; /* 有功功率数值写寄存器配置。 */
    Inv_ReadRegBlk_t active_pwr_read; /* 有功功率数值读寄存器配置。 */
}Inv_active_pwr_ctrl_Id_t;
typedef struct Inv_reactive_pwr_pre_Id {            /* 无功功率数值前置 */
    Enum_Inv_Mfr_Id_t mfr_id;                       /* 厂家编号。 */
    Inv_CtrlDefaultRegBlk_t reactive_pwr_pre;       /* 前置寄存器 + 固定使能值。 */
} Inv_reactive_pwr_pre_Id_t;
typedef struct Inv_reactive_pwr_ctrl_Id{ // 无功功率数值控制寄存器
    Enum_Inv_Mfr_Id_t mfr_id;          /* 当前无功数值控制配置所属厂家编号。 */
    Inv_CtrlRegBlk_t reactive_pwr_ctrl; /* 无功功率数值写寄存器配置。 */
    Inv_ReadRegBlk_t reactive_pwr_read; /* 无功功率数值读寄存器配置。 */
}Inv_reactive_pwr_ctrl_Id_t;
typedef struct Inv_pwr_factor_pre_Id {              /* 功率因数前置 */
    Enum_Inv_Mfr_Id_t mfr_id;                       /* 厂家编号。 */
    Inv_CtrlDefaultRegBlk_t pwr_factor_pre;         /* 前置寄存器 + 固定使能值。 */
} Inv_pwr_factor_pre_Id_t;
typedef struct Inv_pwr_factor_ctrl_Id{ // 功率因数控制寄存器
    Enum_Inv_Mfr_Id_t mfr_id;       /* 当前功率因数控制配置所属厂家编号。 */
    Inv_CtrlRegBlk_t pwr_factor_ctrl; /* 功率因数写寄存器配置。 */
    Inv_ReadRegBlk_t pwr_factor_read; /* 功率因数读寄存器配置。 */
}Inv_pwr_factor_ctrl_Id_t;
typedef struct Inv_active_pwr_pct_pre_Id {          /* 有功功率百分比前置 */
    Enum_Inv_Mfr_Id_t mfr_id;                       /* 厂家编号。 */
    Inv_CtrlDefaultRegBlk_t active_pwr_pct_pre;     /* 前置寄存器 + 固定使能值。 */
} Inv_active_pwr_pct_pre_Id_t;
typedef struct Inv_active_pwr_pct_ctrl_Id{ // 有功功率百分比控制寄存器
    Enum_Inv_Mfr_Id_t mfr_id;            /* 当前有功百分比控制配置所属厂家编号。 */
    Inv_CtrlRegBlk_t active_pwr_pct_ctrl; /* 有功功率百分比写寄存器配置。 */
    Inv_ReadRegBlk_t active_pwr_pct_read; /* 有功功率百分比读寄存器配置。 */
}Inv_active_pwr_pct_ctrl_Id_t;
typedef struct Inv_reactive_pwr_pct_pre_Id {        /* 无功功率百分比前置 */
    Enum_Inv_Mfr_Id_t mfr_id;                       /* 厂家编号。 */
    Inv_CtrlDefaultRegBlk_t reactive_pwr_pct_pre;   /* 前置寄存器 + 固定使能值。 */
} Inv_reactive_pwr_pct_pre_Id_t;
typedef struct Inv_reactive_pwr_pct_ctrl_Id{ // 无功功率百分比控制寄存器
    Enum_Inv_Mfr_Id_t mfr_id;              /* 当前无功百分比控制配置所属厂家编号。 */
    Inv_CtrlRegBlk_t reactive_pwr_pct_ctrl; /* 无功功率百分比写寄存器配置。 */
    Inv_ReadRegBlk_t reactive_pwr_pct_read; /* 无功功率百分比读寄存器配置。 */
}Inv_reactive_pwr_pct_ctrl_Id_t;


// ---------------------------------------------------------------------------------------------------厂家信息
Inv_Mfr_Id_t g_inv_mfr[] = {    // 厂家信息
      //逆变器ID         厂家品牌                  规约版本
    {INV_MFR_SUNGROW_1, {"SUNGROW",                 0x0100}},   // 阳光电源
    {INV_MFR_HUAWEI_1,  {"HUAWEI",                  0x0300}},   // 华为V3.0
    {INV_MFR_HUAWEI_2,  {"HUAWEI",                  0x0200}},   // 华为V2.0
    {INV_MFR_GOODWE_1,  {"GOODWE_SMT/GT",           0x0100}},   // 固德威SMT60K G2/SMT80K/GT系列
//    {INV_MFR_GOODWE_2,  {"GOODWE_SDT",              0x0100}},   // 固德威XS G3/DNS G3/MS G3/SDT G3/SDT G4系列
    {INV_MFR_GOODWE_3,  {"GOODWE3",                 0x0100}},   // 固德威非MT/SMT G2/SMT/SDT G2/MS/DNS/XS系列
    {INV_MFR_GOODWE_4,  {"GOODWE4",                 0x0100}},   // 固德威MT/SMT G2/SMT/SDT G2/MS/DNS/XS系列
    {INV_MFR_GROWATT_1, {"GROWATT1",                0x0100}},   // 古瑞瓦特 MAX/MID/MAC系列
    {INV_MFR_GROWATT_2, {"GROWATT2",                0x0100}},   // 古热瓦特 SE系列
    {INV_MFR_SAJ_1,     {"SAJ_R5 PLUS",             0x0100}},   // 三晶R5 PLUS系列
    {INV_MFR_SAJ_2,     {"SAJ_R6/C6",               0x0100}},   // 三晶R6 17-50K和C6系列
    {INV_MFR_SAJ_3,     {"SAJ_R6",                  0x0100}},   // 三晶R6 3-15K系列
    {INV_MFR_JINLONG_1, {"JINLONG",                 0x0100}},   // 锦浪
    {INV_MFR_SOFAR_1,   {"SOFAR1",                  0x0100}},   // 首航1
    {INV_MFR_SOFAR_2,   {"SOFAR2",                  0x0100}},   // 首航2 50-70kW
    {INV_MFR_SINENG_1,  {"SINENG1",                 0x0100}},   // 上能 后台 Modbus RTU 对外通信协议  V0.0.9
    {INV_MFR_SINENG_2,  {"SINENG2",                 0x0100}},   // 上能 大功率组串式光伏并网逆变器MODBUS 通信协议 V0.0.4 
    {INV_MFR_AUXSOL_1,  {"AUXSOL",                  0x0100}},   // 奥克斯
    {INV_MFR_TEBA_1,    {"TEBA",                    0x0100}},   // 特变电工
    {INV_MFR_AISIWEI_1, {"AISIWEI",                 0x0100}},   // 爱士惟
    {INV_MFR_HSNV_1,    {"HSNV",                    0x0100}},   // 禾望
    {INV_MFR_YHNJ_1,    {"YHNJ1",                   0x0100}},   // 银河耐吉光伏逆变器
    {INV_MFR_YHNJ_2,    {"YHNJ2",                   0x0100}},   // 银河耐吉光储一体机
    {INV_MFR_KSTAR_1,   {"KSTAR1",                  0x0100}},   // 科士达
    {INV_MFR_CSI_1,     {"CSI1",                    0x0100}},   // 阿特斯
    {INV_MFR_CHNT_1,    {"CHNT1",                   0x0100}},   // 正泰SCAxxKTL-SM&T&T1~T5系列逆变器
    {INV_MFR_CHNT_2,    {"CHNT2",                   0x0100}},   // 正泰SCA100-120-125KTL-DO
    {INV_MFR_AFORE_1,   {"AFORE1",                  0x0100}},   // 艾伏（正泰50-60KW.CPS SCA50-60KTL-F逆变器）
    {INV_MFR_HUAWEIEMMA,{"EMMA",                    0x0100}},   // 华为EMMA
    {INV_MFR_GWTIME_1,  {"GWTIME1",                 0x0100}},   // 吉瓦时代MPPT
    {INV_MFR_CWH030_1,  {"CWH030_1",                0x0100}},   // 创维CWH系列

};


// ---------------------------------------------------------------------------------------------------厂家特征数据
Inv_Feature_Id_t g_inv_feature[] = {    // 厂家特征数据
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留   特征值下限(报文值)   特征值上限(报文值)
    {INV_MFR_SUNGROW_1,   {5035 ,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0,             495,                505}},      // 电网频率
    {INV_MFR_AISIWEI_1,   {1000,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0,            1970,               2038}},      // 日期年,范围取1970~2038
    {INV_MFR_HUAWEI_1,    {40000,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     0,      0,       946684800,         3155759999}},      // 纪元秒,本地时间
    {INV_MFR_GOODWE_1,    {30124,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0,            4950,               5050}},      // 电网频率,范围取49.5~50.5
//    {INV_MFR_GOODWE_2,    {40313,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0,            3329,              25356}},      // 年月,高字节13~99,低字节1~12,组合范围为0x0D01~0x630C
//    {INV_MFR_GOODWE_3,    {560,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0,            4950,               5050}},      // 电网频率,范围取49.5~50.5
//    {INV_MFR_GOODWE_4,    {827,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0,            3329,              25356}},      // 年月,高字节13~99,低字节1~12,组合范围为0x0D01~0x630C
    {INV_MFR_GROWATT_1,   {37,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0,            4950,               5050}},      // 电网频率,范围取49.5~50.5
    {INV_MFR_GROWATT_2,   {13,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0,            4950,               5050}},      // 电网频率,范围取49.5~50.5
    {INV_MFR_SAJ_1,       {273,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0,            10,                  900}},      // 温度,范围取1~90度
    {INV_MFR_SAJ_2,       {24636,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0,            10,                  900}},      // 温度,范围取1~90度
    {INV_MFR_SAJ_3,       {16384,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0,            1970,               2038}},      // 日期年,范围取1970~2038
    {INV_MFR_JINLONG_1,   {3073,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     0,      0,            1,                    12}},      // 日期月,范围取1~12
    {INV_MFR_SOFAR_1,     {1156,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0,            4950,               5050}},      // 电网频率,范围取49.5~50.5
    {INV_MFR_SINENG_1,    {40201,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0,            1970,               2038}},      // 日期年,范围取1970~2038
    {INV_MFR_SINENG_2,    {1008,         2,            0x04,   TYPE_U32, Type_Byte_ABCD,     3,      0,            49500,             50500}},      // 电网频率,范围取49.5~50.5
    {INV_MFR_AUXSOL_1,    {10004,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0,            4950,               5050}},      // 电网频率,范围取49.5~50.5
    {INV_MFR_TEBA_1,      {4269,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0,            4950,               5050}},      // 电网频率,范围取49.5~50.5
    {INV_MFR_HSNV_1,      {40538,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0,            4950,               5050}},      // 电网频率,范围取49.5~50.5
    {INV_MFR_YHNJ_1,      {4009,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     0,      0,            1,                    12}},      // 日期月,范围取1~12
    {INV_MFR_KSTAR_1,     {3046,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0,            2300,               9600}},      // 电网电压上限,范围取230~960
    {INV_MFR_CSI_1,       {33038,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0,            98,                  102}},      // 三相功率因数,范围取0.98~1.02
    {INV_MFR_CHNT_1,      {12288,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0,            2000,               2099}},      // 日期年，范围取2000~2099
    {INV_MFR_CHNT_2,      {4100,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0,            0x2000,           0x2099}},      // 日期年，范围取2000~2099
    {INV_MFR_CWH030_1,    {271,          1,            0x04,   TYPE_U16, Type_Byte_ABCD,     0,      0,            4950,               5050}},      // 电网频率,范围取49.5~50.5
    {INV_MFR_AFORE_1,     {500,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0,            3329,              25356}},      // 年月,高字节13~99,低字节1~12,组合范围为0x0D01~0x630C
    {INV_MFR_HUAWEI_2,    {32200,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     0,      0,            946684800,    3155759999}},      // 纪元秒,本地时间
    
};


// ---------------------------------------------------------------------------------------------------数据类
Inv_ProtoData_Ua_Id_t g_inv_Ua[] = {    // A相电压寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5018 ,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {32069,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_2,    {32277,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_1,    {30118,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_GOODWE_2,    {30118,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_3,    {554,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_4,    {772,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_1,   {38,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_2,   {14,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_1,       {278,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_2,       {24610,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_3,       {16433,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_JINLONG_1,   {3033,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_1,     {1165,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_2,     {18,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SINENG_1,    {31000,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SINENG_2,    {1005,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AUXSOL_1,    {10012,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_TEBA_1,      {4262,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AISIWEI_1,   {1358,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HSNV_1,      {40532,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_1,      {3024,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_2,      {39,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_KSTAR_1,     {3014,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CSI_1,       {32768,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {4097,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_2,      {31,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {507,          1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEIEMMA,  {32069,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GWTIME_1,    {41106,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CWH030_1,    {262,          1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},

};


Inv_ProtoData_Ub_Id_t g_inv_Ub[] = {    // B相电压寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5019 ,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {32070,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_2,    {32278,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_1,    {30119,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_GOODWE_2,    {30119,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_3,    {555,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_4,    {773,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_1,   {42,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_2,   {18,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_1,       {284,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_2,       {24616,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_3,       {16440,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_JINLONG_1,   {3034,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_1,     {1176,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_2,     {20,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SINENG_1,    {31006,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SINENG_2,    {1006,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AUXSOL_1,    {10014,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_TEBA_1,      {4263,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AISIWEI_1,   {1360,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HSNV_1,      {40533,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_1,      {3025,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_2,      {40,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_KSTAR_1,     {3015,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CSI_1,       {32769,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {4102,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_2,      {32,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {508,          1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEIEMMA,  {32070,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CWH030_1,    {264,          1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},

};


Inv_ProtoData_Uc_Id_t g_inv_Uc[] = {    // C相电压寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5020 ,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {32071,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_2,    {32279,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_1,    {30120,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_GOODWE_2,    {30120,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_3,    {556,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_4,    {774,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_1,   {46,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_2,   {22,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_1,       {290,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_2,       {24622,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_3,       {16447,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_JINLONG_1,   {3035,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_1,     {1187,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_2,     {22,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SINENG_1,    {31012,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SINENG_2,    {1007,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AUXSOL_1,    {10016,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_TEBA_1,      {4264,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AISIWEI_1,   {1362,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HSNV_1,      {40534,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_1,      {3026,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_2,      {41,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_KSTAR_1,     {3016,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CSI_1,       {32770,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {4107,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_2,      {33,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {509,          1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEIEMMA,  {32071,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CWH030_1,    {266,          1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},

};


Inv_ProtoData_Ia_Id_t g_inv_Ia[] = {    // A相电流寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5021 ,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {32072,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEI_2,    {32280,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_1,    {30121,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_GOODWE_2,    {30121,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_3,    {557,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_4,    {775,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_1,   {39,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_2,   {15,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_1,       {279,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SAJ_2,       {24611,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SAJ_3,       {16434,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_JINLONG_1,   {3036,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_1,     {1166,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SOFAR_2,     {19,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_1,    {31001,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_2,    {1010,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AUXSOL_1,    {10013,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_TEBA_1,      {4265,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AISIWEI_1,   {1359,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HSNV_1,      {40535,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_1,      {3030,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_2,      {48,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_KSTAR_1,     {3020,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CSI_1,       {33024,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {4098,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CHNT_2,      {34,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {510,          1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_HUAWEIEMMA,  {32072,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GWTIME_1,    {41107,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CWH030_1,    {263,          1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},

};


Inv_ProtoData_Ib_Id_t g_inv_Ib[] = {    // B相电流寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5022 ,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {32074,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEI_2,    {32281,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_1,    {30122,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_GOODWE_2,    {30122,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_3,    {558,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_4,    {776,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_1,   {43,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_2,   {19,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_1,       {285,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SAJ_2,       {24617,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SAJ_3,       {16441,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_JINLONG_1,   {3037,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_1,     {1177,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SOFAR_2,     {21,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_1,    {31007,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_2,    {1011,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AUXSOL_1,    {10015,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_TEBA_1,      {4266,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AISIWEI_1,   {1361,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HSNV_1,      {40536,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_1,      {3031,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_2,      {49,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_KSTAR_1,     {3021,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CSI_1,       {33025,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {4103,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CHNT_2,      {35,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {511,          1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_HUAWEIEMMA,  {32074,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CWH030_1,    {265,          1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    
};


Inv_ProtoData_Ic_Id_t g_inv_Ic[] = {    // C相电流寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5023 ,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {32076,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEI_2,    {32282,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_1,    {30123,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_GOODWE_2,    {30123,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_3,    {559,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_4,    {777,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_1,   {47,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_2,   {23,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_1,       {291,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SAJ_2,       {24623,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SAJ_3,       {16448,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_JINLONG_1,   {3038,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_1,     {1188,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SOFAR_2,     {23,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_1,    {31013,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_2,    {1012,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AUXSOL_1,    {10017,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_TEBA_1,      {4267,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AISIWEI_1,   {1363,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HSNV_1,      {40537,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_1,      {3032,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_2,      {50,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_KSTAR_1,     {3022,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CSI_1,       {33026,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {4108,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CHNT_2,      {36,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {512,          1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_HUAWEIEMMA,  {32076,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CWH030_1,    {267,          1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},

};


Inv_ProtoData_Pa_Id_t g_inv_Pa[] = {    // A相功率寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
//    {INV_MFR_GOODWE_1,   {32120 ,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GROWATT_1,  {40,            2,            0x04,   TYPE_U32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_GROWATT_2,  {16,            2,            0x04,   TYPE_U32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_SAJ_1,      {282,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_2,      {24614,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_3,      {16437,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SOFAR_1,    {1167,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_2,     {51,            1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,      {33027,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,     {4099,          2,            0x03,   TYPE_I32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_AFORE_1,    {516,           2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},

};


Inv_ProtoData_Pb_Id_t g_inv_Pb[] = {    // B相功率寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
//    {INV_MFR_GOODWE_1,   {32122 ,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GROWATT_1,  {44,            2,            0x04,   TYPE_U32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_GROWATT_2,  {20,            2,            0x04,   TYPE_U32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_SAJ_1,      {288,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_2,      {24620,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_3,      {16444,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SOFAR_1,    {1178,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_2,     {52,            1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,      {33028,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,     {4104,          2,            0x03,   TYPE_I32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_AFORE_1,    {518,           2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},

};


Inv_ProtoData_Pc_Id_t g_inv_Pc[] = {    // C相功率寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
//    {INV_MFR_GOODWE_1,   {32124 ,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GROWATT_1,  {48,            2,            0x04,   TYPE_U32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_GROWATT_2,  {24,            2,            0x04,   TYPE_U32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_SAJ_1,      {294,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_2,      {24626,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_3,      {16451,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SOFAR_1,    {1189,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_2,     {53,            1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,      {33029,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,     {4109,          2,            0x03,   TYPE_I32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_AFORE_1,    {520,           2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},

};


Inv_ProtoData_Pt_Id_t g_inv_Pt[] = {    // 总功率寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5030 ,        2,            0x04,   TYPE_I32, Type_Byte_CDAB,     3,      0}},
    {INV_MFR_HUAWEI_1,    {32080,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEI_2,    {32290,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_1,    {30127,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
//    {INV_MFR_GOODWE_2,    {30127,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_3,    {563,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_4,    {850,          2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GROWATT_1,   {35,           2,            0x04,   TYPE_U32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_GROWATT_2,   {11,           2,            0x04,   TYPE_U32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_SAJ_1,       {275,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_2,       {24605,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_3,       {16551,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_JINLONG_1,   {3004,         2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SOFAR_1,     {1157,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SOFAR_2,     {15,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_1,    {31018,        2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SINENG_2,    {1002,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AUXSOL_1,    {10006,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_TEBA_1,      {4270,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AISIWEI_1,   {1370,         2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HSNV_1,      {40539,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_1,      {3033,         2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_YHNJ_2,      {57,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_KSTAR_1,     {3023,         2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,       {33030,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {4151,         2,            0x03,   TYPE_I32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_CHNT_2,      {29,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {522,          2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEIEMMA,  {32080,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GWTIME_1,    {41101,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CWH030_1,    {274,          2,            0x04,   TYPE_I32, Type_Byte_ABCD,     1,      0}},

};

Inv_ProtoData_Qa_Id_t g_inv_Qa[] = {    // A相无功功率寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SOFAR_1,     {1168,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CSI_1,       {33031,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},

};


Inv_ProtoData_Qb_Id_t g_inv_Qb[] = {    // B相无功功率寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SOFAR_1,     {1179,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CSI_1,       {33032,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},

};


Inv_ProtoData_Qc_Id_t g_inv_Qc[] = {    // C相无功功率寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SOFAR_1,     {1190,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CSI_1,       {33033,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},

};


Inv_ProtoData_Qt_Id_t g_inv_Qt[] = {    // 总无功功率寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5032 ,        2,            0x04,   TYPE_I32, Type_Byte_CDAB,     3,      0}},
    {INV_MFR_HUAWEI_1,    {32082,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEI_2,    {32292,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_1,    {30135,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
//    {INV_MFR_GOODWE_2,    {30135,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_4,    {893,          2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GROWATT_1,   {232,          2,            0x04,   TYPE_I32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_GROWATT_2,   {58,           2,            0x04,   TYPE_I32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_SAJ_1,       {276,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_2,       {24607,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_JINLONG_1,   {3055,         2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SOFAR_1,     {1158,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SOFAR_2,     {16,           1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_1,    {31020,        2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SINENG_2,    {1003,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AUXSOL_1,    {10005,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_TEBA_1,      {4272,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AISIWEI_1,   {1372,         2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HSNV_1,      {40540,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_1,      {3035,         2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_YHNJ_2,      {58,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_KSTAR_1,     {3054,         2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,       {33034,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {4153,         2,            0x03,   TYPE_I32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_CHNT_2,      {59,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {537,          2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEIEMMA,  {32082,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CWH030_1,    {272,          2,            0x04,   TYPE_I32, Type_Byte_ABCD,     1,      0}},

};

Inv_ProtoData_PFa_Id_t g_inv_PFa[] = {    // A相功率因数寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SAJ_1,       {283,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_2,       {24615,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_3,       {16439,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,       {33035,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},

};

Inv_ProtoData_PFb_Id_t g_inv_PFb[] = {    // B相功率因数寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SAJ_1,       {289,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_2,       {24621,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_3,       {16446,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,       {33036,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},

};

Inv_ProtoData_PFc_Id_t g_inv_PFc[] = {    // C相功率因数寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SAJ_1,       {295,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_2,       {24627,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_3,       {16453,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,       {33037,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},

};

Inv_ProtoData_PFt_Id_t g_inv_PFt[] = {    // 总功率因数寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5034,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEI_1,    {32084,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEI_2,    {32084,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_1,    {886,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_2,    {886,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_4,    {886,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_1,       {277,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_2,       {24609,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_3,       {16439,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_JINLONG_1,   {3059,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SOFAR_1,     {1169,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SINENG_1,    {31022,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SINENG_2,    {1004,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_AUXSOL_1,    {10003,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_TEBA_1,      {4273,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_AISIWEI_1,   {1374,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HSNV_1,      {40543,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_YHNJ_1,      {3039,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_YHNJ_2,      {60,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,       {33038,        1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CHNT_1,      {4157,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CHNT_2,      {26,           1,            0x04,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_AFORE_1,     {526,          1,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEIEMMA,  {32084,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CWH030_1,    {278,          1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},

};


Inv_daily_energy_Id_t g_inv_daily_energy[] = {    // 日发电量寄存器
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5002 ,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {32114,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_HUAWEI_2,    {32300,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_GOODWE_1,    {30144,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_GOODWE_2,    {30144,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_3,    {566,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_4,    {800,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_1,   {53,           2,            0x04,   TYPE_U32, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GROWATT_2,   {26,           2,            0x04,   TYPE_U32, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SAJ_1,       {300,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SAJ_2,       {24586,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SAJ_3,       {16599,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_JINLONG_1,   {3014,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_1,     {1668,         2,            0x03,   TYPE_U32, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SOFAR_2,     {28,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SINENG_1,    {34025,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SINENG_2,    {1100,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AUXSOL_1,    {10008,        2,            0x04,   TYPE_U32, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_TEBA_1,      {4278,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AISIWEI_1,   {1302,         2,            0x04,   TYPE_I32, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HSNV_1,      {40548,        2,            0x03,   TYPE_U32, Type_Byte_CDAB,     2,      0}},
    {INV_MFR_YHNJ_1,      {3051,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_YHNJ_2,      {132,          1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_KSTAR_1,     {3042,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CSI_1,       {32786,        2,            0x04,   TYPE_U32, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {4135,         2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CHNT_2,      {24,           1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {1000,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEIEMMA,  {32114,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_GWTIME_1,    {41435,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CWH030_1,    {203,          2,            0x04,   TYPE_I32, Type_Byte_ABCD,     1,      0}},

};

// -----------------------------------------------------------参数类数据-----------------------------
Inv_dev_no_Id_t g_inv_dev_no[] = {    // 设备编号或序列号
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
//    {INV_MFR_SUNGROW_1, {5020, 1, 0x04, TYPE_U16, Type_Byte_ABCD, 1, 0}},
};



Inv_Pn_Id_t g_inv_Pn[] = { /* PV额定有功功率协议配置表。 */
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5000 ,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {30073,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GROWATT_1,   {6,            2,            0x03,   TYPE_U32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_AISIWEI_1,   {1027,         2,            0x04,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HSNV_1,      {40646,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_CSI_1,       {2316,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_CWH030_1,    {60,           2,            0x04,   TYPE_U32, Type_Byte_ABCD,     0,      0}},
};


Inv_Qn_Id_t g_inv_Qn[] = { /* PV额定无功功率协议配置表。 */
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
//    {INV_MFR_SUNGROW_1,   {5000,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
};


Inv_set_volt_Id_t g_inv_set_volt[] = {    // 逆变器设定电压
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
//    {INV_MFR_SUNGROW_1,   {5000,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
};


Inv_output_type_Id_t g_inv_output_type[] = {    // 逆变器输出类型
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5001,        1,            0x04,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
};

/*
Inv_pwr_status_Id_t g_inv_pwr_status[] = {    // 开关机状态
    //逆变器ID           寄存器地址   寄存器个数     读功能码  数据类型    字节序        小数位数  预留
    {INV_MFR_SUNGROW_1,   {5005 ,        1,            0x03,   TYPE_U16, Type_Byte_CDAB,     0,      0}},
    {INV_MFR_HUAWEI_1,    {40200,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_GOODWE_1,    {41330,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_GOODWE_2,    {40330,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_SAJ_1,       {4151,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_SAJ_2,       {4151,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_SAJ_3,       {13324,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},

};
*/

// --------------------------------------控制类数据------------------------------


Inv_pwr_on_pre_Id_t g_inv_pwr_on_pre[] = {    // 逆变器开机前置(使能)寄存器
    //逆变器ID           寄存器地址   寄存器个数     写功能码  数据类型    字节序        小数位数  预留   使能值
    {INV_MFR_SOFAR_2,     {4160,         1,            0x13,   TYPE_U16, Type_Byte_ABCD,     0,      0,   2}},

};

Inv_pwr_on_Id_t g_inv_pwr_on[] = {    // 逆变器开机控制寄存器
    //逆变器ID           寄存器地址   寄存器个数     写功能码  数据类型    字节序        小数位数  预留   默认值
    {INV_MFR_SUNGROW_1,   {5005 ,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      207}},
    {INV_MFR_HUAWEI_1,    {40200,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_HUAWEI_2,    {40200,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_GOODWE_1,    {40330,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
//    {INV_MFR_GOODWE_2,    {40330,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_GOODWE_3,    {288,          1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_GOODWE_4,    {288,          1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_GROWATT_1,   {0,            1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_GROWATT_1,   {0,            1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      257}},
    {INV_MFR_SAJ_1,       {4151,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_SAJ_2,       {4151,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_SAJ_3,       {13324,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_JINLONG_1,   {3006,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      190}},
    {INV_MFR_SOFAR_1,     {4356,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_SOFAR_2,     {4162,         1,            0x13,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0x55}},
    {INV_MFR_SINENG_1,    {42001,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_SINENG_2,    {1927,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0xFF00}},
    {INV_MFR_AUXSOL_1,    {15384,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_TEBA_1,      {4354,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_AISIWEI_1,   {200,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_HSNV_1,      {40200,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_YHNJ_1,      {6001,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_YHNJ_2,      {170,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_KSTAR_1,     {4002,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_CSI_1,       {1792,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     0,      0,      21845}},
    {INV_MFR_CHNT_1,      {24577,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_CHNT_2,      {4096,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      43690}},
    {INV_MFR_AFORE_1,     {206,          1,            0x10,   TYPE_U32, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_HUAWEIEMMA,  {40200,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_GWTIME_1,    {43001,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_CWH030_1,    {500,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0x5A5A}},

};


Inv_pwr_off_pre_Id_t g_inv_pwr_off_pre[] = {    // 逆变器关机前置(使能)寄存器
    //逆变器ID           寄存器地址   寄存器个数     写功能码  数据类型    字节序        小数位数  预留   使能值
    {INV_MFR_SOFAR_2,     {4160,         1,            0x13,   TYPE_U16, Type_Byte_ABCD,     0,      0,   2}},

};

Inv_pwr_off_Id_t g_inv_pwr_off[] = {    // 逆变器关机控制寄存器
    //逆变器ID           寄存器地址   寄存器个数     写功能码  数据类型    字节序        小数位数  预留   默认值
    {INV_MFR_SUNGROW_1,   {5005 ,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      206}},
    {INV_MFR_HUAWEI_1,    {40201,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_HUAWEI_2,    {40201,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_GOODWE_1,    {40331,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
//    {INV_MFR_GOODWE_2,    {40331,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_GOODWE_3,    {289,          1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_GOODWE_4,    {289,          1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_GROWATT_1,   {0,            1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_GROWATT_2,   {0,            1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      256}},
    {INV_MFR_SAJ_1,       {4151,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_SAJ_2,       {4151,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_SAJ_3,       {13324,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_JINLONG_1,   {3006,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      222}},
    {INV_MFR_SOFAR_1,     {4356,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_SOFAR_2,     {4162,         1,            0x13,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0x66}},
    {INV_MFR_SINENG_1,    {42001,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_SINENG_2,    {1927,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_AUXSOL_1,    {15384,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      2}},
    {INV_MFR_TEBA_1,      {4354,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_AISIWEI_1,   {200,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_HSNV_1,      {40201,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_YHNJ_1,      {6000,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_YHNJ_2,      {170,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_KSTAR_1,     {4001,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_CSI_1,       {1792,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     0,      0,      30583}},
    {INV_MFR_CHNT_1,      {24577,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      1}},
    {INV_MFR_CHNT_2,      {4096,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      21845}},
    {INV_MFR_AFORE_1,     {206,          1,            0x10,   TYPE_U32, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_HUAWEIEMMA,  {40201,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_GWTIME_1,    {43001,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0}},
    {INV_MFR_CWH030_1,    {500,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,      0x55AA}},

};


Inv_active_pwr_pre_Id_t g_inv_active_pwr_pre[] = {    // 逆变器有功功率数值前置(使能)寄存器
    //逆变器ID           寄存器地址   寄存器个数     写功能码  数据类型    字节序        小数位数  预留   使能值
    {INV_MFR_SUNGROW_1,   {5006,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xAA}},
    {INV_MFR_JINLONG_1,   {3069,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xAA}},
    {INV_MFR_AUXSOL_1,    {3069,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xAA}},
    {INV_MFR_TEBA_1,      {4359,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_HSNV_1,      {40011,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_AISIWEI_1,   {4000,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_YHNJ_1,      {6002,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CSI_1,       {1538,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x03}},
    {INV_MFR_CHNT_1,      {20528,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x00}},
    {INV_MFR_CWH030_1,    {4800,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CWH030_1,    {476,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},

};

Inv_active_pwr_ctrl_Id_t g_inv_active_pwr_ctrl[] = {    // 逆变器有功功率控制寄存器
    //写寄存器:                                                                                          //读寄存器:
    //逆变器ID             寄存器地址    寄存器个数   写功能码 数据类型  字节序             小数位数 预留 寄存器地址    寄存器个数   读功能码 数据类型  字节序             小数位数 预留
    {INV_MFR_SUNGROW_1,   {5038 ,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {5038 ,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_JINLONG_1,   {3080 ,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {3080 ,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_HUAWEI_1,    {40120,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {40120,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_2,    {40120,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {40120,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_1,    {42404,        2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {42404,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
//    {INV_MFR_GOODWE_2,    {42404,        2,            0x10,   TYPE_U32, Type_Byte_ABCD,     3,      0}, {42404,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SINENG_1,    {46050,        2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {46050,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SINENG_2,    {1481,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {1481,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AUXSOL_1,    {15335,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     2,      0}, {15335,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_TEBA_1,      {4356,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {4356,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AISIWEI_1,   {5456,         2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {5456,         2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HSNV_1,      {40012,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {40012,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_1,      {6004,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {6004,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_KSTAR_1,     {4010,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0}, {3035,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_CSI_1,       {1316,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     1,      0}, {1316,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {24596,        2,            0x10,   TYPE_U32, Type_Byte_ABCD,     3,      0}, {24596,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_AFORE_1,     {1503,         2,            0x10,   TYPE_U32, Type_Byte_ABCD,     3,      0}, {1503,         2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEIEMMA,  {40126,        2,            0x10,   TYPE_U32, Type_Byte_ABCD,     3,      0}, {40126,        2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CWH030_1,    {477,          2,            0x10,   TYPE_U32, Type_Byte_ABCD,     3,      0}, {477,          2,            0x03,   TYPE_U32, Type_Byte_ABCD,     3,      0}},

};


Inv_reactive_pwr_pre_Id_t g_inv_reactive_pwr_pre[] = {    // 逆变器无功功率数值前置(使能)寄存器
    //逆变器ID           寄存器地址   寄存器个数     写功能码  数据类型    字节序        小数位数  预留   使能值
    {INV_MFR_SUNGROW_1,   {5035,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xA2}},
    {INV_MFR_JINLONG_1,   {3070,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xA1}},
    {INV_MFR_SINENG_2,    {1451,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},
    {INV_MFR_TEBA_1,      {4372,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
//    {INV_MFR_AISIWEI_1,   {4005,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
//    {INV_MFR_AISIWEI_1,   {5500,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x03}},
    {INV_MFR_HSNV_1,      {40002,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},
//    {INV_MFR_KSTAR_1,     {4006,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CSI_1,       {1537,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x06}},
    {INV_MFR_AFORE_1,     {1551,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CWH030_1,    {4805,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CWH030_1,    {472,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},

};

Inv_reactive_pwr_ctrl_Id_t g_inv_reactive_pwr_ctrl[] = {    // 逆变器无功功率控制寄存器
    //写寄存器:                                                                                          //读寄存器:
    //逆变器ID             寄存器地址    寄存器个数   写功能码 数据类型  字节序             小数位数 预留 寄存器地址    寄存器个数   读功能码 数据类型  字节序             小数位数 预留
    {INV_MFR_SUNGROW_1,   {5039 ,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     1,      0}, {5039 ,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_JINLONG_1,   {3082 ,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {3082 ,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_GOODWE_1,    {42411,        2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {42411,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
//    {INV_MFR_GOODWE_2,    {42411,        2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {42411,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_3,    {258,          2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {258,          2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_4,    {258,          2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {258,          2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GROWATT_1,   {137,          2,            0x10,   TYPE_I32, Type_Byte_ABCD,     4,      0}, {137,          2,            0x03,   TYPE_I32, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_SINENG_1,    {46052,        2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {46052,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SINENG_2,    {1482,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     1,      0}, {1482,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AUXSOL_1,    {15336,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {15336,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_TEBA_1,      {4366,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {4366,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_HSNV_1,      {40004,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     1,      0}, {40004,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_1,      {6007,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     1,      0}, {6007,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_KSTAR_1,     {3366,         2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {3366,         2,            0x04,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,       {1317,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     1,      0}, {1317,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {24598,        2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {24598,        2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_AFORE_1,     {1553,         2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {1553,         2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CWH030_1,    {473,          2,            0x10,   TYPE_I32, Type_Byte_ABCD,     3,      0}, {473,          2,            0x03,   TYPE_I32, Type_Byte_ABCD,     3,      0}},

};


Inv_pwr_factor_pre_Id_t g_inv_pwr_factor_pre[] = {    // 逆变器功率因数前置(使能)寄存器
    //逆变器ID           寄存器地址   寄存器个数     写功能码  数据类型    字节序        小数位数  预留   使能值
    {INV_MFR_SUNGROW_1,   {5035,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xA1}},
    {INV_MFR_JINLONG_1,   {3070,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xA2}},
    {INV_MFR_SINENG_2,    {1451,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_SOFAR_1,     {4357,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x06}},
    {INV_MFR_SOFAR_2,     {4192,         1,            0x13,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_AUXSOL_1,    {15261,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xA1}},
    {INV_MFR_TEBA_1,      {4364,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_AISIWEI_1,   {4005,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_AISIWEI_1,   {5500,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_HSNV_1,      {40002,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_YHNJ_2,      {95   ,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_KSTAR_1,     {4006,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x00}},
    {INV_MFR_YHNJ_1,      {6005,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CSI_1,       {1537,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x03}},
    {INV_MFR_CHNT_1,      {20528,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_AFORE_1,     {1551,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},
    {INV_MFR_CWH030_1,    {4805,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CWH030_1,    {472,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
};

Inv_pwr_factor_ctrl_Id_t g_inv_pwr_factor_ctrl[] = {    // 逆变器功率因数控制寄存器
    //写寄存器:                                                                                          //读寄存器:
    //逆变器ID             寄存器地址    寄存器个数   写功能码 数据类型  字节序             小数位数 预留 寄存器地址    寄存器个数   读功能码 数据类型  字节序             小数位数 预留
    {INV_MFR_SUNGROW_1,   {5018 ,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {5018 ,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEI_1,    {40122,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {40122,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEI_2,    {40122,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {40122,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_GOODWE_1,    {42413,        1,            0x10,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {42413,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
//    {INV_MFR_GOODWE_2,    {42413,        1,            0x10,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {42413,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SAJ_1,       {4126,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     3,      0}, {4126,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_SAJ_2,       {4126,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     3,      0}, {4126,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_SAJ_3,       {13335,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     3,      0}, {13335,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_JINLONG_1,   {3053,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {3052,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_SOFAR_1,     {4361,         1,            0x10,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {4361,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SOFAR_2,     {4193,         1,            0x13,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {4193,         1,            0x04,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_1,    {46056,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     4,      0}, {46056,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_SINENG_2,    {1480,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {1480,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AUXSOL_1,    {15259,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {15259,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_TEBA_1,      {4360,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     3,      0}, {4360,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_AISIWEI_1,   {5502,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     4,      0}, {5502,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_HSNV_1,      {40003,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     4,      0}, {40003,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     4,      0}},
    {INV_MFR_KSTAR_1,     {4003,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     3,      0}, {3049,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_YHNJ_1,      {6008,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {6008,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_YHNJ_2,      {98,           1,            0x10,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {98,           1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CSI_1,       {512,          1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {512,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CHNT_1,      {24591,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {24591,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CHNT_2,      {4098,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {4098,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_AFORE_1,     {1555,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {1555,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_HUAWEIEMMA,  {40122,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     3,      0}, {40122,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     3,      0}},
    {INV_MFR_CWH030_1,    {5302,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     4,      0}, {5302,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     4,      0}},

};


Inv_active_pwr_pct_pre_Id_t g_inv_active_pwr_pct_pre[] = {    // 逆变器有功功率百分比前置(使能)寄存器
    //逆变器ID           寄存器地址   寄存器个数     写功能码  数据类型    字节序        小数位数  预留   使能值
    {INV_MFR_SUNGROW_1,   {5006,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xAA}},
    {INV_MFR_JINLONG_1,   {3069,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xAA}},
    {INV_MFR_SOFAR_1,     {4357,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_SOFAR_2,     {4160,         1,            0x13,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_TEBA_1,      {4359,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_AISIWEI_1,   {4000,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_HSNV_1,      {40011,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},
    {INV_MFR_YHNJ_1,      {6002,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x00}},
//    {INV_MFR_KSTAR_1,     {4039,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x00}},
    {INV_MFR_CSI_1,       {1538,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},
    {INV_MFR_CHNT_1,      {20528,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x00}},
    {INV_MFR_CHNT_2,      {9730,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CWH030_1,    {4800,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CWH030_1,    {476,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x03}},

};

Inv_active_pwr_pct_ctrl_Id_t g_inv_active_pwr_pct_ctrl[] = {    // 有功功率百分比控制寄存器
    //写寄存器:                                                                                          //读寄存器:
    //逆变器ID             寄存器地址    寄存器个数   写功能码 数据类型  字节序             小数位数 预留 寄存器地址    寄存器个数   读功能码 数据类型  字节序             小数位数 预留
    {INV_MFR_SUNGROW_1,   {5007 ,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {5007 ,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {40125,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {40125,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_2,    {40125,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {40125,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_1,    {42407,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {42407,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_GOODWE_2,    {42407,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {42407,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_3,    {256,          1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0}, {256,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_GOODWE_4,    {256,          1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0}, {256,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_SAJ_1,       {4124,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {4124,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_SAJ_2,       {4124,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {4124,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_SAJ_3,       {13323,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {13323,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},   // 三晶逆变器控制功能码必须是0x10
    {INV_MFR_GROWATT_1,   {3,            1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0}, {3,            1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_GROWATT_2,   {3,            1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0}, {3,            1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_JINLONG_1,   {3051,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     2,      0}, {3051,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SOFAR_1,     {4358,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {4358,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_2,     {4161,         1,            0x13,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {4161,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SINENG_1,    {46054,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {46054,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_2,    {1452,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {1452,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AUXSOL_1,    {15256,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {15256,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_TEBA_1,      {4355,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {4355,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AISIWEI_1,   {5402,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     2,      0}, {5402,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_HSNV_1,      {40013,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {40013,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_1,      {6003,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {6003,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_2,      {96,           1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0}, {96,           1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_KSTAR_1,     {4004,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0}, {3050,         1,            0x04,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_CSI_1,       {1294,         1,            0x06,   TYPE_I16, Type_Byte_ABCD,     1,      0}, {1294,         1,            0x03,   TYPE_I16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {12293,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0}, {12293,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     0,      0}},
    {INV_MFR_CHNT_2,      {4097,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {4097,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {1502,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {1502,         1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEIEMMA,  {40125,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     1,      0}, {40125,        1,            0x03,   TYPE_U16, Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GWTIME_1,    {42010,        1,            0x06,   TYPE_I16, Type_Byte_ABCD,     2,      0}, {42010,        1,            0x03,   TYPE_I16, Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CWH030_1,    {479,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     2,      0}, {479,          1,            0x03,   TYPE_U16, Type_Byte_ABCD,     2,      0}},

};



Inv_reactive_pwr_pct_pre_Id_t g_inv_reactive_pwr_pct_pre[] = {    // 逆变器无功功率百分比前置(使能)寄存器
    //逆变器ID           寄存器地址   寄存器个数     写功能码  数据类型    字节序        小数位数  预留   使能值
    {INV_MFR_SUNGROW_1,   {5035,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xA2}},
    {INV_MFR_JINLONG_1,   {3070,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xA1}},
    {INV_MFR_SOFAR_1,     {4357,         1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},
    {INV_MFR_SOFAR_2,     {4192,         1,            0x13,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x03}},
    {INV_MFR_SINENG_2,    {1451,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},
    {INV_MFR_AUXSOL_1,    {15261,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0xA2}},
    {INV_MFR_TEBA_1,      {4372,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_AISIWEI_1,   {4005,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_AISIWEI_1,   {5500,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x03}},
    {INV_MFR_HSNV_1,      {40002,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x03}},
    {INV_MFR_YHNJ_1,      {6005,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x00}},
    {INV_MFR_YHNJ_2,      {95   ,        1,            0x10,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x04}},
//    {INV_MFR_KSTAR_1,     {4006,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CSI_1,       {1537,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},
    {INV_MFR_CHNT_1,      {20528,        1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x02}},
    {INV_MFR_CHNT_2,      {9729,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_AFORE_1,     {1551,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CWH030_1,    {4805,         1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x01}},
    {INV_MFR_CWH030_1,    {472,          1,            0x06,   TYPE_U16, Type_Byte_ABCD,     0,      0,   0x03}},

};

Inv_reactive_pwr_pct_ctrl_Id_t g_inv_reactive_pwr_pct_ctrl[] = {    // 无功功率百分比控制寄存器
    //写寄存器:                                                                                           //读寄存器:
    //逆变器ID             寄存器地址    寄存器个数   写功能码 数据类型   字节序             小数位数 预留 寄存器地址    寄存器个数   读功能码 数据类型   字节序             小数位数 预留
    {INV_MFR_SUNGROW_1,   {5036 ,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {5036 ,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_1,    {40123,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {40123,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEI_2,    {40123,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {40123,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_1,    {42414,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {42414,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
//    {INV_MFR_GOODWE_2,    {42414,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {42414,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_GOODWE_3,    {265,          1,            0x10,   TYPE_I16, Type_Byte_ABCD,      0,      0}, {265,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,      0,      0}},
    {INV_MFR_GOODWE_4,    {265,          1,            0x10,   TYPE_I16, Type_Byte_ABCD,      0,      0}, {265,          1,            0x03,   TYPE_I16, Type_Byte_ABCD,      0,      0}},
    {INV_MFR_GROWATT_1,   {4,            1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     0,      0}, {4,            1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     0,      0}},
    {INV_MFR_GROWATT_2,   {4,            1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     0,      0}, {4,            1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     0,      0}},
    {INV_MFR_JINLONG_1,   {3050,         1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     2,      0}, {3050,         1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SOFAR_1,     {4360,         1,            0x10,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {4360,         1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_SOFAR_2,     {4194,         1,            0x13,   TYPE_I16,  Type_Byte_ABCD,     0,      0}, {4194,         1,            0x04,   TYPE_I16,  Type_Byte_ABCD,     0,      0}},
    {INV_MFR_SINENG_1,    {46055,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     2,      0}, {46055,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     2,      0}},
    {INV_MFR_SINENG_2,    {1453,         1,            0x06,   TYPE_U16,  Type_Byte_ABCD,     1,      0}, {1453,         1,            0x03,   TYPE_U16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AUXSOL_1,    {15262,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {15262,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_TEBA_1,      {4365,         1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     2,      0}, {4365,         1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     2,      0}},
    {INV_MFR_AISIWEI_1,   {5515,         1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     2,      0}, {5515,         1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     2,      0}},
    {INV_MFR_HSNV_1,      {40005,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     2,      0}, {40005,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     2,      0}},
    {INV_MFR_YHNJ_1,      {6006,         1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {6006,         1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_YHNJ_2,      {97,           1,            0x10,   TYPE_U16,  Type_Byte_ABCD,     0,      0}, {97,           1,            0x03,   TYPE_U16,  Type_Byte_ABCD,     0,      0}},
//    {INV_MFR_KSTAR_1,     {4005,         1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     0,      0}, {3051,         1,            0x04,   TYPE_I16,  Type_Byte_ABCD,     0,      0}},    // 程序不支持TYPE_I8、TYPE_U8的数据类型,无法解析
    {INV_MFR_CSI_1,       {1295,         1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {1295,         1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CHNT_1,      {24592,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     2,      0}, {24592,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     2,      0}},
    {INV_MFR_CHNT_2,      {4099,         1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {4099,         1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_AFORE_1,     {1552,         1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {1552,         1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_HUAWEIEMMA,  {40123,        1,            0x06,   TYPE_I16,  Type_Byte_ABCD,     1,      0}, {40123,        1,            0x03,   TYPE_I16,  Type_Byte_ABCD,     1,      0}},
    {INV_MFR_CWH030_1,    {475,          1,            0x06,   TYPE_U16,  Type_Byte_ABCD,     2,      0}, {475,          1,            0x03,   TYPE_U16,  Type_Byte_ABCD,     1,      0}},

};


#define INV_ARRAY_COUNT(array) (sizeof(array) / sizeof((array)[0]))

/* 在目标厂家对应的分项表中查找配置；没有匹配项时保留初始化的0xFFFF地址。 */
#define INV_COPY_MFR_POINT(target, table, member)                                      \
    do {                                                                               \
        uint16_t table_index;                                                          \
        for(table_index = 0U; table_index < INV_ARRAY_COUNT(table); ++table_index) {   \
            if((table)[table_index].mfr_id == mfr_id) {                                \
                rt_memcpy(&(target), &(table)[table_index].member, sizeof(target));     \
                break;                                                                 \
            }                                                                          \
        }                                                                              \
    } while(0)

/* 在前置数据表中查找目标厂家的首条配置，并统计连续回一厂家的条数。
 * 同厂家的多条前置必须在表内连续排列，否则只统计到第一段连续区域。
 * 没有匹配项时指针保持清零之后的RT_NULL，个数保持 0。 */
#define INV_BIND_MFR_PREREG(ptr_target, cnt_target, stride_target, table, member)        \
    do {                                                                                 \
        uint16_t table_index;                                                            \
        uint16_t run_index;                                                              \
        (ptr_target) = RT_NULL;                                                          \
        (cnt_target) = 0U;                                                               \
        (stride_target) = (uint16_t)sizeof((table)[0]);                                  \
        for(table_index = 0U; table_index < INV_ARRAY_COUNT(table); ++table_index) {     \
            if((table)[table_index].mfr_id == mfr_id) {                                  \
                run_index = table_index;                                                 \
                while((run_index < INV_ARRAY_COUNT(table)) &&                            \
                      ((table)[run_index].mfr_id == mfr_id)) {                           \
                    ++run_index;                                                         \
                }                                                                        \
                (ptr_target) = &(table)[table_index].member;                             \
                (cnt_target) = (uint8_t)(run_index - table_index);                       \
                break;                                                                   \
            }                                                                            \
        }                                                                                \
    } while(0)

/* 取前置数据表第row行记录的厂家编号，按行结构步长定位，避免把字段指针当数组基址。
 * 前置数据表的行结构为{厂家编号, 前置配置}，相邻两行的同一字段间隔等于行结构大小，
 * 并不等于sizeof(Enum_Inv_Mfr_Id_t)，因此必须按步长寻址。 */
static Enum_Inv_Mfr_Id_t inv_prereg_row_mfr(const uint8_t *base, uint16_t step, uint16_t row)
{
    Enum_Inv_Mfr_Id_t mfr;
    rt_memcpy(&mfr, base + ((uint32_t)row * (uint32_t)step), sizeof(mfr));
    return mfr;
}

/* 校验单张前置数据表中同一厂家的配置是否连续排列。
 * 同一厂家一旦被其他厂家隔开，后续再次出现即为不连续，装配时只会绑定第一段。
 * 发现不连续时通过break_row返回重复出现的行号，便于现场快速定位配置错误。 */
static rt_bool_t inv_prereg_table_contiguous(const uint8_t *base, uint16_t step,
                                             uint16_t row_count, uint16_t *break_row)
{
    uint16_t row_index;

    for(row_index = 1U; row_index < row_count; ++row_index) {
        Enum_Inv_Mfr_Id_t current = inv_prereg_row_mfr(base, step, row_index);
        Enum_Inv_Mfr_Id_t previous = inv_prereg_row_mfr(base, step, (uint16_t)(row_index - 1U));
        uint16_t prev_index;

        /* 与上一行同厂家说明仍在连续区域内。 */
        if(current == previous) {
            continue;
        }
        /* 当前厂家在前面已经出现过，说明同厂家的配置被其他厂家隔开了。 */
        for(prev_index = 0U; prev_index < (uint16_t)(row_index - 1U); ++prev_index) {
            if(inv_prereg_row_mfr(base, step, prev_index) == current) {
                *break_row = row_index;
                return RT_FALSE;
            }
        }
    }
    return RT_TRUE;
}

/* 对7张前置数据表依次执行连续性自检。 */
static void inv_prereg_check_tables(void)
{
#define INV_PREREG_CHECK_TABLE(table)                                                        \
    do {                                                                                     \
        uint16_t break_row = 0U;                                                             \
        const uint8_t *base = (const uint8_t *)&(table)[0];                                  \
                                                                                             \
        if(inv_prereg_table_contiguous(base, (uint16_t)sizeof(table[0]),                     \
                                       (uint16_t)INV_ARRAY_COUNT(table),                     \
                                       &break_row) == RT_FALSE) {                            \
            rt_kprintf("[prereg] " #table                                                    \
                       ": mfr[%d] rows are not contiguous after row %d, "                    \
                       "only the first block takes effect\n",                               \
                       (int)inv_prereg_row_mfr(base, (uint16_t)sizeof(table[0]), break_row), \
                       (int)break_row);                                                      \
        }                                                                                    \
    } while(0)

    INV_PREREG_CHECK_TABLE(g_inv_pwr_on_pre);
    INV_PREREG_CHECK_TABLE(g_inv_pwr_off_pre);
    INV_PREREG_CHECK_TABLE(g_inv_active_pwr_pre);
    INV_PREREG_CHECK_TABLE(g_inv_reactive_pwr_pre);
    INV_PREREG_CHECK_TABLE(g_inv_pwr_factor_pre);
    INV_PREREG_CHECK_TABLE(g_inv_active_pwr_pct_pre);
    INV_PREREG_CHECK_TABLE(g_inv_reactive_pwr_pct_pre);

#undef INV_PREREG_CHECK_TABLE
}

/* 将一条协议的全部可选点初始化为不支持。地址字段为16位，因此全0xFF表示为0xFFFF。 */
static void inv_proto_set_all_points_unused(Inv_Proto_t *protocol)
{
    uint8_t index;

    rt_memset(protocol, 0, sizeof(*protocol));
    protocol->feature.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;

    for(index = 0U; index < ENUM_PHASE_MAX; ++index) {
        protocol->data.Ux[index].reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
        protocol->data.Ix[index].reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    }
    for(index = 0U; index < ENUM_PMAX; ++index) {
        protocol->data.Px[index].reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    }
    for(index = 0U; index < ENUM_QMAX; ++index) {
        protocol->data.Qx[index].reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    }
    for(index = 0U; index < ENUM_PFMAX; ++index) {
        protocol->data.PFx[index].reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    }

    protocol->param.dev_no.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->param.Pn.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->param.Qn.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->param.set_volt.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->param.output_type.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;

    protocol->ctrl.pwr_on.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.pwr_off.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.active_pwr_ctrl.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.active_pwr_read.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.reactive_pwr_ctrl.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.reactive_pwr_read.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.pwr_factor_ctrl.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.pwr_factor_read.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.active_pwr_pct_ctrl.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.active_pwr_pct_read.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.reactive_pwr_pct_ctrl.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->ctrl.reactive_pwr_pct_read.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
    protocol->daily_energy.reg_addr = INVERTER_PROTOCOL_REGISTER_UNUSED;
}

/* 按厂家枚举逐项查询各配置表，同时组装RAM协议库和同槽号的前置协议库。
 * 两个库只在装配阶段共用同一个厂家循环，数据结构与存储完全独立：
 * 前置库不进入268字节协议结构；控制类读写配置对随协议库一起下发。 */
void inv_proto_default_lib_init(void)
{
    Enum_Inv_Mfr_Id_t mfr_id;

    rt_memset(&g_inv_proto_lib, 0, sizeof(g_inv_proto_lib));

    /* 前置库先全部清零：未配置厂家的指针保持为空、个数为0。
     * 这里不能填0xFF，否则指针会变成非法地址0xFFFFFFFF，误引用会直接硬重启。 */
    rt_memset(&g_inv_prereg_lib, 0, sizeof(g_inv_prereg_lib));

    for(mfr_id = INV_MFR_SUNGROW_1; mfr_id < INV_MFR_MAX; ++mfr_id) {
        Inv_Proto_t *protocol = &g_inv_proto_lib.proto[(uint16_t)mfr_id];
        uint16_t mfr_index;
        uint8_t mfr_found = 0U;

        inv_proto_set_all_points_unused(protocol);

        /* 厂家信息是协议有效的必要条件；枚举存在但厂家表缺项时该槽位保持无效。 */
        for(mfr_index = 0U; mfr_index < INV_ARRAY_COUNT(g_inv_mfr); ++mfr_index) {
            if(g_inv_mfr[mfr_index].mfr_id == mfr_id) {
                rt_memcpy(&protocol->mfr_info, &g_inv_mfr[mfr_index].mfr_info,
                          sizeof(protocol->mfr_info));
                mfr_found = 1U;
                break;
            }
        }
        if(mfr_found == 0U) {
            continue;
        }

        INV_COPY_MFR_POINT(protocol->feature, g_inv_feature, feature);

        INV_COPY_MFR_POINT(protocol->data.Ux[ENUM_UA], g_inv_Ua, Ua);
        INV_COPY_MFR_POINT(protocol->data.Ux[ENUM_UB], g_inv_Ub, Ub);
        INV_COPY_MFR_POINT(protocol->data.Ux[ENUM_UC], g_inv_Uc, Uc);
        INV_COPY_MFR_POINT(protocol->data.Ix[ENUM_IA], g_inv_Ia, Ia);
        INV_COPY_MFR_POINT(protocol->data.Ix[ENUM_IB], g_inv_Ib, Ib);
        INV_COPY_MFR_POINT(protocol->data.Ix[ENUM_IC], g_inv_Ic, Ic);
        INV_COPY_MFR_POINT(protocol->data.Px[ENUM_PA], g_inv_Pa, Pa);
        INV_COPY_MFR_POINT(protocol->data.Px[ENUM_PB], g_inv_Pb, Pb);
        INV_COPY_MFR_POINT(protocol->data.Px[ENUM_PC], g_inv_Pc, Pc);
        INV_COPY_MFR_POINT(protocol->data.Px[ENUM_PT], g_inv_Pt, Pt);
        INV_COPY_MFR_POINT(protocol->data.Qx[ENUM_QA], g_inv_Qa, Qa);
        INV_COPY_MFR_POINT(protocol->data.Qx[ENUM_QB], g_inv_Qb, Qb);
        INV_COPY_MFR_POINT(protocol->data.Qx[ENUM_QC], g_inv_Qc, Qc);
        INV_COPY_MFR_POINT(protocol->data.Qx[ENUM_QT], g_inv_Qt, Qt);

        /* 按厂家分别查找三相和总功率因数；未配置的厂家保留初始化的0xFFFF不支持标记。 */
        INV_COPY_MFR_POINT(protocol->data.PFx[ENUM_PFA], g_inv_PFa, PFA);
        INV_COPY_MFR_POINT(protocol->data.PFx[ENUM_PFB], g_inv_PFb, PFb);
        INV_COPY_MFR_POINT(protocol->data.PFx[ENUM_PFC], g_inv_PFc, PFc);
        INV_COPY_MFR_POINT(protocol->data.PFx[ENUM_PFT], g_inv_PFt, PFt);
        INV_COPY_MFR_POINT(protocol->daily_energy, g_inv_daily_energy, daily_energy);
        INV_COPY_MFR_POINT(protocol->param.dev_no, g_inv_dev_no, dev_no);
        INV_COPY_MFR_POINT(protocol->param.Pn, g_inv_Pn, Pn);
        INV_COPY_MFR_POINT(protocol->param.Qn, g_inv_Qn, Qn);
        INV_COPY_MFR_POINT(protocol->param.set_volt, g_inv_set_volt, set_volt);
        INV_COPY_MFR_POINT(protocol->param.output_type, g_inv_output_type, output_type);

        INV_COPY_MFR_POINT(protocol->ctrl.pwr_on, g_inv_pwr_on, pwr_on);
        INV_COPY_MFR_POINT(protocol->ctrl.pwr_off, g_inv_pwr_off, pwr_off);
        INV_COPY_MFR_POINT(protocol->ctrl.active_pwr_ctrl, g_inv_active_pwr_ctrl, active_pwr_ctrl);
        INV_COPY_MFR_POINT(protocol->ctrl.active_pwr_read, g_inv_active_pwr_ctrl, active_pwr_read);
        INV_COPY_MFR_POINT(protocol->ctrl.reactive_pwr_ctrl, g_inv_reactive_pwr_ctrl, reactive_pwr_ctrl);
        INV_COPY_MFR_POINT(protocol->ctrl.reactive_pwr_read, g_inv_reactive_pwr_ctrl, reactive_pwr_read);
        INV_COPY_MFR_POINT(protocol->ctrl.pwr_factor_ctrl, g_inv_pwr_factor_ctrl, pwr_factor_ctrl);
        INV_COPY_MFR_POINT(protocol->ctrl.pwr_factor_read, g_inv_pwr_factor_ctrl, pwr_factor_read);
        INV_COPY_MFR_POINT(protocol->ctrl.active_pwr_pct_ctrl, g_inv_active_pwr_pct_ctrl, active_pwr_pct_ctrl);
        INV_COPY_MFR_POINT(protocol->ctrl.active_pwr_pct_read, g_inv_active_pwr_pct_ctrl, active_pwr_pct_read);
        INV_COPY_MFR_POINT(protocol->ctrl.reactive_pwr_pct_ctrl, g_inv_reactive_pwr_pct_ctrl, reactive_pwr_pct_ctrl);
        INV_COPY_MFR_POINT(protocol->ctrl.reactive_pwr_pct_read, g_inv_reactive_pwr_pct_ctrl, reactive_pwr_pct_read);

        /* 同槽号装配7项前置使能寄存器，与上面的控制类在同一轮厂家循环内完成，
         * 保证前置库槽位和协议库槽位始终一一对应；未配置项指针为空、个数为0。 */
        INV_BIND_MFR_PREREG(g_inv_prereg_lib.prereg[(uint16_t)mfr_id].pwr_on_pre,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].pwr_on_pre_cnt,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].pwr_on_pre_stride,
                            g_inv_pwr_on_pre, pwr_on_pre);
        INV_BIND_MFR_PREREG(g_inv_prereg_lib.prereg[(uint16_t)mfr_id].pwr_off_pre,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].pwr_off_pre_cnt,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].pwr_off_pre_stride,
                            g_inv_pwr_off_pre, pwr_off_pre);
        INV_BIND_MFR_PREREG(g_inv_prereg_lib.prereg[(uint16_t)mfr_id].active_pwr_pre,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].active_pwr_pre_cnt,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].active_pwr_pre_stride,
                            g_inv_active_pwr_pre, active_pwr_pre);
        INV_BIND_MFR_PREREG(g_inv_prereg_lib.prereg[(uint16_t)mfr_id].reactive_pwr_pre,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].reactive_pwr_pre_cnt,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].reactive_pwr_pre_stride,
                            g_inv_reactive_pwr_pre, reactive_pwr_pre);
        INV_BIND_MFR_PREREG(g_inv_prereg_lib.prereg[(uint16_t)mfr_id].pwr_factor_pre,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].pwr_factor_pre_cnt,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].pwr_factor_pre_stride,
                            g_inv_pwr_factor_pre, pwr_factor_pre);
        INV_BIND_MFR_PREREG(g_inv_prereg_lib.prereg[(uint16_t)mfr_id].active_pwr_pct_pre,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].active_pwr_pct_pre_cnt,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].active_pwr_pct_pre_stride,
                            g_inv_active_pwr_pct_pre, active_pwr_pct_pre);
        INV_BIND_MFR_PREREG(g_inv_prereg_lib.prereg[(uint16_t)mfr_id].reactive_pwr_pct_pre,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].reactive_pwr_pct_pre_cnt,
                            g_inv_prereg_lib.prereg[(uint16_t)mfr_id].reactive_pwr_pct_pre_stride,
                            g_inv_reactive_pwr_pct_pre, reactive_pwr_pct_pre);

        g_inv_proto_lib.valid[(uint16_t)mfr_id] = INVERTER_PROTOCOL_VALID;
    }

    inv_prereg_check_tables();
}

/* 取得内置厂家特征表的只读首地址及有效行数，供自动识别按表内行序发送特征请求。
 * 行顺序就是扫描顺序，调用方不得修改表内容。 */
const Inv_Feature_Id_t *Inv_Feature_Get_Table(uint16_t *count)
{
    if(count == RT_NULL) {
        return RT_NULL;
    }
    *count = (uint16_t)INV_ARRAY_COUNT(g_inv_feature);
    return g_inv_feature;
}

#undef INV_COPY_MFR_POINT
#undef INV_BIND_MFR_PREREG
#undef INV_ARRAY_COUNT
