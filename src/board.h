#ifndef __BOARD_H
#define __BOARD_H

/*
 * 板级支持层 —— CH32V203C6T6 bring-up
 * 引脚定义见 hardware/PINMAP.md / src/inc/board_pins.h
 */

#include "ch32v20x.h"
#include <stdint.h>

/* ---- 初始化 ---- */
void board_init(void);                 /* 时钟已由 SystemInit 设好，这里配外设 */
void board_init_early(void);           /* systick + GPIO + 串口（尽早能打印） */
void board_init_rest(void);            /* ADC + CAN */

/* ---- 时间 ---- */
void board_delay_ms(uint32_t ms);
void board_delay_us(uint32_t us);

/* 实际生效的主频（clocks.c 里设定），以及 HSE 是否起振成功 */
extern volatile uint32_t g_clk_hz;
extern volatile uint32_t g_hse_ok;

/* ---- LED (PB9, 低电平点亮) ---- */
void board_led(int on);

/* ---- 调试串口 (USART1, 115200 8N1) ---- */
void board_uart_init(void);
void board_uart_pins(int remap);       /* 0 = PA9/PA10 默认 ; 1 = PB6/PB7 重映射 */
int  board_printf(const char *fmt, ...);
int  board_uart_rx_byte(void);         /* -1 = 没有数据 */
void board_uart_tx_byte(char c);
void     board_uart_rx_irq_enable(void);
uint32_t board_uart_rx_lost(void);
uint16_t board_uart_status(void);      /* STATR：bit1 FE, bit2 NE, bit3 ORE */

/* ---- 电池电压 (PA0 = ADC_IN0, 100K/10K 分压) ---- */
void     board_adc_init(void);
uint16_t board_vbat_raw(void);         /* 12-bit ADC 原始值 */
uint32_t board_vbat_mv(void);          /* 换算后的电池电压 (mV)，已 ×11 */

/* ---- 数字量 I/O ---- */
uint8_t  board_di_read(void);          /* bit0..bit3 = DI1..DI4 (1 = 高电平) */
void     board_do_write(uint8_t mask); /* bit0..bit3 = DO1..DO4 (1 = 高电平) */

/* ---- 遥控按键 (PB12..PB15, 上拉输入, 按下为 0) ---- */
uint8_t  board_key_read(void);         /* bit0..bit3 = KEY1..KEY4 (1 = 按下) */

/* ---- CAN (PA11 = RX, PA12 = TX, 默认复用) ---- */
int board_can_init(void);              /* BOARD_CAN_BPS（默认 1 Mbps）, 正常模式 */
int board_can_self_test(void);         /* 回环自测，会临时切 LoopBack 再切回 */
int board_can_send(uint16_t id, const uint8_t *data, uint8_t len);   /* 非阻塞，0=已入队 */
uint32_t board_can_autobaud(void);                                     /* 扫描总线上的波特率，0=没找到 */
int      board_can_pins_found(void);                                  /* 1 = 实际用的是 PB8/PB9 */
int      board_can_probe_selfcheck(void);                              /* 探针自检（LoopBack），1=正常 */
void     board_can_collect_tx(void);
uint32_t board_can_tx_ok(void);
uint32_t board_can_tx_err(void);
uint32_t board_can_tx_stuck(void);
int      board_can_tx_full(void);
int board_can_recv(uint16_t *id, uint8_t *data, uint8_t *dlc);       /* 1=取到一帧 */

#endif /* __BOARD_H */
