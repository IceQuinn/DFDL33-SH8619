#include "HJ02C.h"
#include "dlt645_deal.h"
#include "drv_hj02c.h"
#include <string.h>
#include <stdio.h>
#include "ctu_cfg.h"

#include "led.h"

static void *memmem(const void *haystack, size_t hlen,
                    const void *needle, size_t nlen)
{
    if (nlen == 0 || hlen < nlen) return RT_NULL;

    const uint8_t *h = (const uint8_t *)haystack;
    const uint8_t *n = (const uint8_t *)needle;

    for (size_t i = 0; i <= hlen - nlen; i++)
    {
        if (memcmp(h + i, n, nlen) == 0)
            return (void *)(h + i);
    }
    return RT_NULL;
}

/* 蓝牙SPI互斥：hj02c_send会被645线程、升级线程和监听上报线程并发调用，
 * hj02c_spi_recv由蓝牙接收线程调用，两者共用SPI4和软件CS，必须同一把锁串行化。 */
static rt_mutex_t hj02c_spi_lock = RT_NULL;


/* 获取蓝牙SPI互斥：接收和发送共用SPI4与软件CS，任何一次SPI操作前都必须先拿到它。
 * 互斥尚未创建时返回错误，调用方据此跳过本次SPI操作，避免CS被两边同时拉低。 */
void hj02c_spi_lock_take(void)
{
    rt_mutex_take(hj02c_spi_lock, RT_WAITING_FOREVER);
}

/* 释放蓝牙SPI互斥，必须与hj02c_spi_lock_take成对调用。 */
void hj02c_spi_lock_release(void)
{
    rt_mutex_release(hj02c_spi_lock);
}

rt_err_t hj02c_send(const void *buf, rt_size_t len)
{
    rt_err_t result;

    /* 模块单次最多搬运1024字节，超长数据必须由调用者自行拆分。 */
    if((buf == RT_NULL) || (len == 0U) || (len > 1024U))
    {
        return -RT_EINVAL;
    }

    /* SPI是独占资源，645应答、升级应答和监听上报都会用到，必须先拿到互斥再发。 */
    hj02c_spi_lock_take();

    if(-1 == hj02c_spi_send(&g_hj02c_dev, buf, len))
    {
        rt_kprintf("hj02c send failed\n");
        result = -RT_ERROR;
    }
    else
    {
        result = RT_EOK;
    }

    hj02c_spi_lock_release();

    return result;
}



rt_size_t hj02c_spi_send_Test(struct rt_spi_device *device, const void *buf, rt_size_t len)
{
    rt_size_t sent;

    sent = rt_spi_send(device, buf, len);
    return sent;
}

void HJ02C_Test(uint8_t argc, char **argv)
{
    if(wait_irq_high(2000) != RT_EOK)
    {
        rt_kprintf("wait_irq_high(2000)\n");
        return ;
    }

    rt_pin_write(HJ02C_CS_PIN, PIN_LOW);
    rt_hw_us_delay(2);

    uint32_t len = strlen(argv[1]);

    hj02c_spi_send_Test(&g_hj02c_dev, argv[1], len);

    rt_hw_us_delay(2);
    rt_pin_write(HJ02C_CS_PIN, PIN_HIGH);

    if(wait_irq_low(2000) != RT_EOK)
    {
        rt_kprintf("wait_irq_low(2000)\n");
        return ;
    }

    uint8_t dummy = 0xFF;
    uint8_t resp[256] = {0};

    rt_pin_write(HJ02C_CS_PIN, PIN_LOW);
    rt_hw_us_delay(2);

    rt_spi_transfer(&g_hj02c_dev, &dummy, &len, 2);

    rt_spi_transfer(&g_hj02c_dev, &dummy, resp, len);

    if (len == 0) {
        rt_pin_write(HJ02C_CS_PIN, PIN_HIGH);
        rt_kprintf("len == 0\n");
        return ;
    }
    rt_kprintf("len == %d\n", len);

    rt_hw_us_delay(1);

    rt_pin_write(HJ02C_CS_PIN, PIN_HIGH);

    rt_kprintf("%s\n", resp);
}
MSH_CMD_EXPORT(HJ02C_Test, HJ02C_Test);

/* 发送指令 + 读取应答 */
rt_err_t hj02c_send_cmd_and_get_resp(const char *cmd, char *resp,
                                         uint16_t max_len, uint16_t *out_len)
{
    uint8_t cmd_len = strlen(cmd);
    uint16_t len = 0;
    uint8_t dummy = 0xFF;

    if(wait_irq_high(2000) != RT_EOK)
    {
        rt_kprintf("wait_irq_high(2000)\n");
        return -1;
    }

    rt_pin_write(HJ02C_CS_PIN, PIN_LOW);
    rt_hw_us_delay(2);

    rt_spi_send(&g_hj02c_dev, cmd, cmd_len);

    rt_hw_us_delay(2);
    rt_pin_write(HJ02C_CS_PIN, PIN_HIGH);

    if(wait_irq_low(2000) != RT_EOK)
    {
        rt_kprintf("wait_irq_low(2000)\n");
        return -1;
    }

    rt_pin_write(HJ02C_CS_PIN, PIN_LOW);
    rt_hw_us_delay(2);

    rt_spi_transfer(&g_hj02c_dev, &dummy, &len, 2);

    if (len == 0 || len > max_len) {
        rt_pin_write(HJ02C_CS_PIN, PIN_HIGH);
        return RT_ERROR;
    }

    rt_spi_transfer(&g_hj02c_dev, &dummy, resp, len);

    rt_hw_us_delay(1);

    rt_pin_write(HJ02C_CS_PIN, PIN_HIGH);

    wait_irq_high(500);

    *out_len = len;
    return RT_EOK;
}

rt_err_t hj02c_read_cmd(const char *cmd, char *ver, uint16_t max_len)
{
    if(!cmd) return RT_ERROR;
    rt_pin_irq_enable(HJ02C_IRQ_PIN, PIN_IRQ_DISABLE);

    char resp[64]; uint16_t len;
    rt_err_t err = hj02c_send_cmd_and_get_resp(cmd, resp, sizeof(resp), &len);
    if(err)
    {
        rt_pin_irq_enable(HJ02C_IRQ_PIN, PIN_IRQ_ENABLE);
        return err;
    }
    char *p = memchr(resp, '<', len);
    if(!p)
    {
        rt_pin_irq_enable(HJ02C_IRQ_PIN, PIN_IRQ_ENABLE);
        return RT_ERROR;
    }
//    uint16_t vlen = len - (p - resp + 1) - 1;
    uint16_t vlen = len;
    if (vlen >= max_len) vlen = max_len - 1;
    memcpy(ver, p, vlen);
    ver[vlen] = '\0';
    rt_pin_irq_enable(HJ02C_IRQ_PIN, PIN_IRQ_ENABLE);
    return RT_EOK;
}

rt_err_t hj02c_send_set_cmd(const char *cmd)
{
    if(!cmd) return RT_ERROR;

    rt_pin_irq_enable(HJ02C_IRQ_PIN, PIN_IRQ_DISABLE);
    char resp[32];
    uint16_t len = 0;

    rt_err_t err = hj02c_send_cmd_and_get_resp(cmd, resp, sizeof(resp), &len);
    if(err != RT_EOK)
    {
        rt_pin_irq_enable(HJ02C_IRQ_PIN, PIN_IRQ_ENABLE);
        return err;
    }

    rt_pin_irq_enable(HJ02C_IRQ_PIN, PIN_IRQ_ENABLE);
    return memmem(resp, len, "=ok>", 4) ? RT_EOK : RT_ERROR;
}


/* 设置名字 */
rt_err_t hj02c_set_name(const char *name)
{
    char cmd[48];
    snprintf(cmd, sizeof(cmd), "<ST_NAME=%s>", name);
    return hj02c_send_set_cmd(cmd);
}

/* 设置广播间隔 */
rt_err_t hj02c_set_adv_gap(uint16_t gap_ms)
{
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "<ST_ADV_GAP=%u>", gap_ms);
    return hj02c_send_set_cmd(cmd);
}

/* 开关广播 */
rt_err_t hj02c_set_adv(uint8_t on)
{
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "<ST_ADV_ONOFF=%d>", on ? 1 : 0);
    return hj02c_send_set_cmd(cmd);
}

/* 最小连接间隔 */
rt_err_t hj02c_set_con_min_gap(uint16_t ms)
{
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "<ST_CON_MIN_GAP=%u>", ms * 10);
    return hj02c_send_set_cmd(cmd);
}

/* 最大连接间隔 */
rt_err_t hj02c_set_con_max_gap(uint16_t ms)
{
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "<ST_CON_MAX_GAP=%u>", ms * 10);
    return hj02c_send_set_cmd(cmd);
}

/* 设置发射功率 */
rt_err_t hj02c_set_tx_power(int8_t dbm)
{
    char cmd[32];
    if (dbm == 12)
        snprintf(cmd, sizeof(cmd), "<ST_TX_POWER_MAX=+12>");
    else
        snprintf(cmd, sizeof(cmd), "<ST_TX_POWER=%+d>", dbm);
    return hj02c_send_set_cmd(cmd);
}

/* 开关高速模式 */
rt_err_t hj02c_set_high_speed(uint8_t on)
{
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "<ST_HIGH_SPEED=%d>", on ? 1 : 0);
    return hj02c_send_set_cmd(cmd);
}

/* 复位 */
rt_err_t hj02c_reset(void)
{
    return hj02c_send_set_cmd("<ST_RESET_BLE>");
}
MSH_CMD_EXPORT(hj02c_reset, hj02c_reset);

/* 恢复出厂 */
rt_err_t hj02c_factory_reset(void)
{
    return hj02c_send_set_cmd("<ST_FACTORY=1>");
}
MSH_CMD_EXPORT(hj02c_factory_reset, hj02c_factory_reset);

/* 主动断开连接 */
rt_err_t hj02c_disconnect(void)
{
    return hj02c_send_set_cmd("<ST_CLIENT_LINK=0>");
}


/* 初始化 */
rt_err_t hj02c_basic_init(void)
{
    char ver[64];

    hj02c_spi4_init();
//    HJ02C_IRQ_irq_enable();

    rt_thread_mdelay(1000); // 等待 SPI4 初始化完成

//    if (hj02c_factory_reset() != RT_EOK)
//    {
//        rt_kprintf("hj02c factory failed\n");
//        return RT_ERROR;
//    }
//    rt_thread_mdelay(500);

    if(hj02c_read_cmd("<RD_SOFT_VERSION>", ver, sizeof(ver)) != RT_EOK)
    {
            rt_kprintf("hj02c read verssion failed\n");
//            return RT_ERROR;
    }
    rt_kprintf("[HJ02C] reply data: %s\n", ver);

//    if(hj02c_read_cmd("<RD_CLIENT_LINK>", ver, sizeof(ver)) != RT_EOK)
//        return RT_ETIMEOUT;
//    rt_kprintf("[HJ02C] reply data: %s\n", ver);

    char BLE_Name[32] = {0};
    rt_sprintf(BLE_Name, "%02x%02x%02x%02x%02x%02x", ctu_cfg.dlt645_bcd_addr[5], ctu_cfg.dlt645_bcd_addr[4],
                                                     ctu_cfg.dlt645_bcd_addr[3], ctu_cfg.dlt645_bcd_addr[2],
                                                     ctu_cfg.dlt645_bcd_addr[1], ctu_cfg.dlt645_bcd_addr[0] );

    if (hj02c_set_name(BLE_Name) != RT_EOK)
    {
        rt_kprintf("hj02c set name failed\n");
//        return RT_ERROR;
    }
    rt_thread_mdelay(500);

    hj02c_spi_lock = rt_mutex_create("hj02ctx", RT_IPC_FLAG_FIFO);

//    HJ02C_IRQ_irq_enable();
    rt_kprintf("BLE is ready!\n");
    return RT_EOK;
}

extern rt_sem_t irq_sem;
void hj02c_rx_thread_entry(void *parameter)
{
    rt_size_t len;
    uint8_t rx_buf[512];

    while (1)
    {
        if (rt_sem_take(irq_sem, RT_WAITING_FOREVER) == RT_EOK)
        {
            /* 接收与发送共用SPI4和软件CS，先取互斥再拉低CS，避免发送中途被打断。 */
            hj02c_spi_lock_take();

            len = hj02c_spi_recv(&g_hj02c_dev, rx_buf, sizeof(rx_buf));
            hj02c_spi_lock_release();

            if((len > 0U) && (len <= sizeof(rx_buf))) {
                LED_Ctrl(LED_WH_RX, LED_FAST, 1000);
                dlt645_rx_callback(rx_buf, (uint16_t)len, HJ02C);
            }
        }
    }
}

