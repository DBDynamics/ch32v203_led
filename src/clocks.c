/*
 * 时钟配置：外接 8MHz 晶振 → PLL ×18 → 144MHz
 *
 *   HSE 8MHz ──> PLL(MULL=18) ──> SYSCLK 144MHz
 *                                     ├─ AHB  /1   → HCLK  144MHz
 *                                     ├─ APB2 /1   → PCLK2 144MHz（USART1 在这条）
 *                                     └─ APB1 /2   → PCLK1  72MHz（CAN / USART2 在这条）
 *
 * 144MHz 是 CH32V203 的上限。APB1 最大只能 72MHz，所以必须 /2。
 *
 * 两条安全措施：
 *   1. HSE 起振有超时，失败就**留在 HSI 8MHz**继续跑，绝不死等
 *      —— 之前整机静默就是卡在 `while(!(CTLR & HSERDY))` 上
 *   2. 切换系统时钟后回读 SWS 确认真的切过去了，没切过去就退回去
 *
 * 注意：所有外设的波特率/分频都是运行时从 PCLK 现算的（RCC_GetClocksFreq），
 * 所以主频一变，CAN / USART 自动跟着对，不需要改任何别的代码。
 */

#include "ch32v20x.h"

uint32_t SystemCoreClock = 8000000u;

/* 实际生效的主频，以及 HSE 是否起振成功，供启动日志打印 */
volatile uint32_t g_clk_hz  = 8000000u;
volatile uint32_t g_hse_ok  = 0;

#define CLK_TIMEOUT   0x20000u

void SystemCoreClockUpdate(void)
{
    SystemCoreClock = g_clk_hz;
}

void SystemInit(void)
{
    __IO uint32_t t = 0;

    /* ---- 1. 启动 HSE，带超时 ---- */
    RCC->CTLR |= RCC_HSEON;
    while ((RCC->CTLR & RCC_HSERDY) == 0) {
        if (++t > CLK_TIMEOUT) {
            /* 晶振没起来：留在 HSI 8MHz，系统照常运行 */
            RCC->CTLR &= ~RCC_HSEON;
            g_hse_ok = 0;
            g_clk_hz = 8000000u;
            SystemCoreClock = g_clk_hz;
            return;
        }
    }
    g_hse_ok = 1;

    /* ---- 2. 总线分频：AHB /1，APB2 /1，APB1 /2 ---- */
    RCC->CFGR0 &= ~(RCC_HPRE | RCC_PPRE1 | RCC_PPRE2);
    RCC->CFGR0 |= RCC_HPRE_DIV1 | RCC_PPRE2_DIV1 | RCC_PPRE1_DIV2;

    /* ---- 3. PLL = HSE × 18 = 144MHz ---- */
    RCC->CFGR0 &= ~(RCC_PLLSRC | RCC_PLLXTPRE | RCC_PLLMULL);
    RCC->CFGR0 |= (RCC_PLLSRC_HSE | RCC_PLLXTPRE_HSE | RCC_PLLMULL18);

    RCC->CTLR |= RCC_PLLON;
    t = 0;
    while ((RCC->CTLR & RCC_PLLRDY) == 0) {
        if (++t > CLK_TIMEOUT) {
            /* PLL 没锁上：退回 HSI */
            RCC->CTLR &= ~RCC_PLLON;
            RCC->CFGR0 &= ~(RCC_PLLMULL);
            g_hse_ok = 0;
            g_clk_hz = 8000000u;
            SystemCoreClock = g_clk_hz;
            return;
        }
    }

    /* ---- 4. 切到 PLL，并回读确认 ---- */
    RCC->CFGR0 &= ~RCC_SW;
    RCC->CFGR0 |= RCC_SW_PLL;

    t = 0;
    while ((RCC->CFGR0 & RCC_SWS) != RCC_SWS_PLL) {
        if (++t > CLK_TIMEOUT) {
            /* 切不过去：把系统时钟退回 HSI，PLL 关掉 */
            RCC->CFGR0 &= ~RCC_SW;
            RCC->CFGR0 |= RCC_SW_HSI;
            RCC->CTLR &= ~RCC_PLLON;
            g_hse_ok = 0;
            g_clk_hz = 8000000u;
            SystemCoreClock = g_clk_hz;
            return;
        }
    }

    g_clk_hz = 144000000u;
    SystemCoreClock = g_clk_hz;
}
