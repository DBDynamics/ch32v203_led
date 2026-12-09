#ifndef __CONTROL_H
#define __CONTROL_H

#include <stdint.h>

/*
 * 转轮控制逻辑 —— 移植自 GitHub 私有仓库
 * DBDynamics/firmwareProjectF103SingleFlip（STM32F103CBTx 版）。
 *
 * 原工程的调度是 TIM4 10kHz 中断 → 每 100 计数做一次 100Hz 状态机。
 * 这里降到 1ms 轮询 CAN + 10ms 跑状态机，节奏与原版一致（100Hz）。
 */

void control_init(void);
void control_tick_1ms(void);        /* CAN 收包轮询 */
void control_tick_10ms(void);       /* 100Hz 状态机 + LED */

int         control_state(void);
const char *control_state_name(void);
int         control_blade_count(void);   /* displayCounter：按过几次按钮 */
int         control_target(void);        /* target_p[0]：1 轴目标脉冲 */
int         control_page(void);          /* 当前停在第几页（1..10） */
uint32_t    control_tx_count(void);
uint32_t    control_rx_count(void);
int32_t     control_last_rx_value(void);   /* 最近一帧的 value */

#endif /* __CONTROL_H */
