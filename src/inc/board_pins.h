#ifndef __BOARD_PINS_H
#define __BOARD_PINS_H

/*
 * 板级引脚定义 —— CH32V203C6T6 (LQFP48)
 * 与 hardware/PINMAP.md 一一对应；引脚复用关系取自《CH32V20x_30x 数据手册》表 3-1。
 *
 * 用法：以后写业务代码时引用这里，不要再出现裸的 1/2/5/11 之类数字。
 */

/* ---------------------------------------------------------------- LED --- */
/* PB9，低电平点亮（PB9 -> LED -> 电阻 -> 3V3） */
#define BOARD_LED_PIN           9u
#define BOARD_LED_MASK          (1u << BOARD_LED_PIN)
#define BOARD_LED_ON_LEVEL      0u          /* 低电平点亮 */

/* --------------------------------------------------- 电池电压检测 (PA0) --- */
/* 100K / 10K 分压，Vbat = Vadc * (100 + 10) / 10 = Vadc * 11 */
#define BOARD_VBAT_ADC_CHANNEL  0u          /* PA0 = ADC_IN0 */
#define BOARD_VBAT_DIV_HIGH_KOHM  100u
#define BOARD_VBAT_DIV_LOW_KOHM   10u
#define BOARD_VBAT_SCALE        ((BOARD_VBAT_DIV_HIGH_KOHM + BOARD_VBAT_DIV_LOW_KOHM) / BOARD_VBAT_DIV_LOW_KOHM)

/* ------------------------------------------------------ RS485 (USART1) --- */
/* PA9 = TX, PA10 = RX, PA8 = DE。默认复用，不需要 remap。 */
#define BOARD_RS485_TX_PIN      9u          /* PA9  */
#define BOARD_RS485_RX_PIN      10u         /* PA10 */
#define BOARD_RS485_DE_PIN      8u          /* PA8  */

/* --------------------------------------------- 调试串口 / B-Link --- */
/*
 * !! 2026-12 板子改版 !! 调试串口从 USART1(PB6/PB7) 挪到了 **USART2(PA2/PA3)**，
 * 直接接到 B-Link；PA9/PA10 空出来留给 485（PA8 = DE）。
 *
 *   BOARD_DEBUG_UART = 2 -> USART2, PA2=TX / PA3=RX   ← 当前硬件
 *   BOARD_DEBUG_UART = 1 -> USART1, 由 BOARD_DEBUG_UART_REMAP 决定用哪组脚
 */
#define BOARD_DEBUG_UART        2

/* USART2 固定映射，不能也不需要 remap */
#define BOARD_DBG2_TX_PIN       2u          /* PA2 */
#define BOARD_DBG2_RX_PIN       3u          /* PA3 */

/* PB6 = TX, PB7 = RX。USART1 的【重映射】脚。
 *
 * !! 与 RS485 共用 USART1：同一时刻只能选一组，切换方式见 PINMAP.md 冲突一 !!
 * 若走方案 A（调试口挪到 USART3），把下面三行改成 PB10/PB11 并启用 USART3 即可。
 */
#define BOARD_DBG_TX_PIN        6u          /* PB6 (USART1 remap) */
#define BOARD_DBG_RX_PIN        7u          /* PB7 (USART1 remap) */
#define BOARD_DBG_USES_USART3   0           /* 1 = 改用 USART3 / PB10,PB11 */
#define BOARD_DEBUG_UART_REMAP  1           /* 1 = PB6/PB7 (USART1 remap 1) ; 0 = PA9/PA10 默认脚 */

/* 调试串口是否可用。0 = 不使用串口，改用 LED + DO 做现场自检。
 * 实测：USART1 remap=01 的寄存器配置全部正确，但波形出不到 PB6
 * （详见 hardware/PINMAP.md 的"串口"一节），因此暂时不用 PB6/PB7。 */
#define BOARD_HAS_DEBUG_UART    1

/* ---- 灯光输出 ---- */
/* 外部驱动若是低电平点亮，改成 1（PWM 中断里会取反） */
#define BOARD_DO_ACTIVE_LOW     0

/* ---------------------------------------------------------- CAN (PA11/12) --- */
/* 总线波特率。原 F103 工程默认 1Mbps，这里保持一致。 */
#define BOARD_CAN_BPS           1000000u
/* PA11 = CAN1_RX, PA12 = CAN1_TX（默认复用，无需 remap）。
 * 注意：这两脚同时是 USB FS 的 DM/DP。 */
#define BOARD_CAN_RX_PIN        11u         /* PA11 */
#define BOARD_CAN_TX_PIN        12u         /* PA12 */

/* ------------------------------------------------------------ 数字输入 --- */
/* 板载四路都带下拉电阻：悬空读 0，外部给高电平读 1（高有效）。
 * 因此 MCU 侧配【浮空输入】——不要开内部上拉，否则会和外部下拉分压。 */
/* PB1 非 5V 耐受；PB2 复位时是 BOOT1，务必保证上电为低 */
#define BOARD_DI1_PIN           1u          /* PB1 : IO 输入一 */
#define BOARD_DI2_PIN           2u          /* PB2 : IO 输入二 (BOOT1!) */
#define BOARD_DI3_PIN           10u         /* PB10: IO 输入三 (也是 USART3_TX) */
#define BOARD_DI4_PIN           11u         /* PB11: IO 输入四 (也是 USART3_RX) */

/* ------------------------------------------------------------ 数字输出 --- */
/* PA5/PA6/PA7/PB0 均非 5V 耐受 */
#define BOARD_DO1_PIN           5u          /* PA5 : IO 输出一 */
#define BOARD_DO2_PIN           6u          /* PA6 : IO 输出二 */
#define BOARD_DO3_PIN           7u          /* PA7 : IO 输出三 */
#define BOARD_DO4_PIN           0u          /* PB0 : IO 输出四 */

/* ------------------------------------------------------ 遥控器按键 (PB12-15) --- */
/* 实测：空闲读 0、按下读 1（高有效）；上拉输入保留，极性由应用层自适应；可走 EXTI12..15 */
#define BOARD_KEY1_PIN          12u         /* PB12 */
#define BOARD_KEY2_PIN          13u         /* PB13 */
#define BOARD_KEY3_PIN          14u         /* PB14 */
#define BOARD_KEY4_PIN          15u         /* PB15 */

/* ------------------------------------------------------------ 时钟 --- */
/* 外部晶振 8MHz，接 OSC_IN/PD0、OSC_OUT/PD1（不可当 GPIO） */
#define BOARD_HSE_HZ            8000000u

#endif /* __BOARD_PINS_H */
