/*
 * 四路软件 PWM（DO1..DO4 = PA5 / PA6 / PA7 / PB0）
 *
 * 为什么是软件 PWM：这四路是普通 GPIO，没有接定时器的比较通道，
 * 但灯效要"亮度"就必须要占空比。于是用 TIM2 产生 31.25kHz 的节拍，
 * 在中断里做 4 路比较——8MHz 主频下每次中断约 250 个周期预算，
 * 实测中断体只有几十条指令，余量很足。
 */

#include "pwm.h"
#include "board_pins.h"
#include "ch32v20x.h"

#define PWM_TOP     255u            /* 8 位分辨率 */

static volatile uint8_t  s_duty[4];         /* 0..255 */
static volatile uint8_t  s_cnt;             /* 当前 PWM 相位 */
static volatile uint32_t s_irq_count;

void TIM2_IRQHandler(void) __attribute__((interrupt));
void TIM2_IRQHandler(void)
{
    TIM2->INTFR = 0;                        /* 清更新标志 */

    uint32_t c = (uint32_t)s_cnt + 1u;
    if (c > PWM_TOP) {
        c = 0;
    }
    s_cnt = (uint8_t)c;

    uint32_t m = 0;
    if (c < s_duty[0]) m |= 0x01u;
    if (c < s_duty[1]) m |= 0x02u;
    if (c < s_duty[2]) m |= 0x04u;
    if (c < s_duty[3]) m |= 0x08u;

#if BOARD_DO_ACTIVE_LOW
    m = (~m) & 0x0Fu;
#endif

    /* 先整组拉低再点亮，避免两次写之间出现错误的过渡电平 */
    GPIOA->BCR  = (uint32_t)(0x07u << 5);        /* PA5/PA6/PA7 */
    GPIOA->BSHR = (uint32_t)((m & 0x07u) << 5);
    GPIOB->BCR  = (uint32_t)(0x01u << 0);        /* PB0 */
    GPIOB->BSHR = (uint32_t)((m >> 3) & 0x01u);

    s_irq_count++;
}

void pwm_init(void)
{
    RCC->APB1PCENR |= RCC_TIM2EN;

    TIM2->CTLR1    = 0;
    TIM2->PSC      = 0;             /* TIM2 计数时钟 = HCLK = 8MHz */
    TIM2->ATRLR    = PWM_TOP;       /* 每 256 个计数进一次中断 */
    TIM2->CNT      = 0;
    TIM2->INTFR    = 0;
    TIM2->DMAINTENR = 0x0001u;      /* UIE：更新中断 */
    TIM2->CTLR1    = (1u << 7) | 1u;/* ARPE | CEN */

    NVIC_EnableIRQ(TIM2_IRQn);
    __enable_irq();                 /* 打开全局中断（mstatus.MIE）—— 少这一句灯全灭 */
}

void pwm_set4(const uint8_t duty[4])
{
    for (int i = 0; i < 4; i++) {
        s_duty[i] = duty[i];
    }
}

uint32_t pwm_irq_count(void)
{
    return s_irq_count;
}
