#ifndef __HJ02C_H__
#define __HJ02C_H__

#include <rtthread.h>
#include <stdint.h>

#define HJ02C 0x2c


/* 获取/释放蓝牙SPI互斥：接收线程和发送函数共用SPI4与软件CS，成对使用。 */
void hj02c_spi_lock_take(void);
void hj02c_spi_lock_release(void);

rt_err_t hj02c_send(const void *buf, rt_size_t len);
rt_err_t hj02c_send_cmd_and_get_resp(const char *cmd, char *resp,
                                         uint16_t max_len, uint16_t *len);
/* ========== 配置指令 ========== */
rt_err_t hj02c_set_name(const char *name);
rt_err_t hj02c_set_adv_gap(uint16_t gap_ms);
rt_err_t hj02c_set_adv(uint8_t on);
rt_err_t hj02c_set_con_min_gap(uint16_t ms);
rt_err_t hj02c_set_con_max_gap(uint16_t ms);
rt_err_t hj02c_set_tx_power(int8_t dbm);
rt_err_t hj02c_set_high_speed(uint8_t on);
rt_err_t hj02c_reset(void);


rt_err_t hj02c_basic_init(void);

void hj02c_rx_thread_entry(void *parameter);

#endif

