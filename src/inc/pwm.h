#ifndef __PWM_H
#define __PWM_H

#include <stdint.h>

/*
 * DO1..DO4 的软件 PWM 调光。
 *
 * 硬件只用了一个定时器（TIM2）做时基：8MHz / 256 = 31.25kHz 中断，
 * 每次中断决定四路此刻该亮还是该灭。256 级 = 122Hz 刷新率，
 * 人眼看不到闪烁，但能做出真正的"亮度"而不是只有亮/灭。
 */

void     pwm_init(void);
void     pwm_set4(const uint8_t duty[4]);   /* 0..255，0=全灭，255=全亮 */
uint32_t pwm_irq_count(void);               /* 中断计数，用来验证时基是否真的在跑 */

#endif /* __PWM_H */
