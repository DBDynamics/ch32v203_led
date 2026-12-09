/*
 * CH32V203C6T6 · 转轮主控（F103 工程控制逻辑移植版）
 *
 * 逻辑来源：DBDynamics/firmwareProjectF103SingleFlip
 *   —— 状态机、SDO 报文格式、回零流程、按一次走一格，全部照搬（见 src/control.c）
 *
 * 本板资源：
 *   串口   USART1 remap，PB6=TX / PB7=RX，115200
 *   CAN    PA11=RX / PA12=TX，1 Mbps，主站，发 0x580+节点
 *   按键   DI1 = PB1（板载下拉，按下为高）
 *   灯     PB9（低电平亮）+ DO1..DO4 灯效
 *   ADC    PA0 = 电池电压
 *
 * 节拍：主循环 1ms 轮询 CAN，10ms 跑 100Hz 状态机（与原工程一致）。
 */

#include "board.h"
#include "board_pins.h"
#include "pwm.h"
#include "fx.h"
#include "control.h"

/* 灯效与机器控制同时跑。不想要就把这里改成 0（省 23% CPU） */
#define APP_LIGHT_SHOW 0

/* CAN 错误码（LEC）的文字含义，见 ch32v20x.h CAN_ERRSR_LEC */
static uint32_t g_bus_bps;          /* autobaud 扫到的波特率，0 = 没扫到 */
static uint8_t  g_loop_ok;          /* 探针自检结果 */

static const char *lec_name(uint8_t lec)
{
    switch (lec) {
        case 0: return "none";
        case 1: return "stuff";
        case 2: return "form";
        case 3: return "ACK";
        case 4: return "bit1";
        case 5: return "bit0";
        case 6: return "CRC";
        default: return "?";
    }
}

int main(void)
{
    uint32_t tick_ms = 0;

    board_init_early();

    board_printf("\r\n\r\n=== CH32V203 · F103 single-flip port ===\r\n");
    board_printf("SYSCLK : %lu MHz\r\n", (unsigned long)(SystemCoreClock / 1000000u));
    board_printf("UART   : PB6=TX PB7=RX 115200\r\n");
    board_printf("CAN    : PA11=RX PA12=TX, %lu bps, master (0x580+node)\r\n",
                 (unsigned long)BOARD_CAN_BPS);
    board_printf("BUTTON : DI1 = PB1 (板载下拉, 按下=高)\r\n");

    board_adc_init();
    board_can_init();
    board_printf("CAN    : loopback self-test %s\r\n",
                 board_can_self_test() == 0 ? "PASS" : "FAIL");
    g_loop_ok = (uint8_t)board_can_probe_selfcheck();
    board_printf("CAN    : 探针自检 (LoopBack) %s\r\n", g_loop_ok ? "OK" : "BROKEN");
    board_printf("CAN    : 扫描总线波特率 ...\r\n");
    {
        uint32_t found = board_can_autobaud();

        g_bus_bps = found;

        if (found) {
            board_printf("CAN    : 总线上有节点，波特率 %lu bps\r\n", (unsigned long)found);
        } else {
            board_printf("CAN    : 没有任何节点应答，先按 %lu bps 继续\r\n",
                         (unsigned long)BOARD_CAN_BPS);
        }
    }

#if APP_LIGHT_SHOW
    {
        static const uint8_t probe[4] = { 40, 40, 40, 40 };
        uint32_t n0;

        pwm_init();
        pwm_set4(probe);
        n0 = pwm_irq_count();
        board_delay_ms(100);
        board_printf("PWM    : %lu irq/s (expect ~31250)\r\n",
                     (unsigned long)((pwm_irq_count() - n0) * 10u));
        fx_init();
    }
#endif

    control_init();
    board_printf("SM     : start, 上电 1s 后开始回零\r\n");
    board_printf("--- running ---\r\n");

    for (;;) {
        board_delay_ms(1);
        tick_ms++;

        control_tick_1ms();                 /* CAN 收包 */

        if ((tick_ms % 10u) == 0u) {
            control_tick_10ms();            /* 100Hz 状态机 */
#if APP_LIGHT_SHOW
            fx_tick();                      /* 灯效，10ms 一帧 */
#endif
        }

        if ((tick_ms % 1000u) == 0u) {
            uint16_t raw = board_vbat_raw();
            uint32_t mv  = ((uint32_t)raw * 3300u * BOARD_VBAT_SCALE) / 4095u;
            uint8_t  di  = board_di_read();
            uint32_t esr = CAN1->ERRSR;
            /*
             * 注意：CH32 的 ERRSR 和 STM32 布局不一样！
             *   bit0 EWGF, bit1 EPVF, bit2 BOFF, bit6:4 LEC, bit23:16 TEC, bit31:24 REC
             * 按 STM32 的 0..7/8..15 去读，永远读不到真正的 TEC/REC。
             */
            uint8_t  tec = (uint8_t)((esr >> 16) & 0xFFu);
            uint8_t  lec = (uint8_t)((esr >> 4) & 0x7u);

            board_printf("[%6lu s] %-11s blade=%d page=%d tgt=%-6d DI=%u%u%u%u "
                         "CAN tx=%lu rx=%lu OK=%lu ERR=%lu FULL=%lu TEC=%u LEC=%u(%s) "
                         "bus=%lu rxval=%-7ld Vbat=%lu mV\r\n",
                         (unsigned long)(tick_ms / 1000u),
                         control_state_name(),
                         control_blade_count(),
                         control_page(),
                         control_target(),
                         di & 1u, (di >> 1) & 1u, (di >> 2) & 1u, (di >> 3) & 1u,
                         (unsigned long)control_tx_count(),
                         (unsigned long)control_rx_count(),
                         (unsigned long)board_can_tx_ok(),
                         (unsigned long)board_can_tx_err(),
                         (unsigned long)board_can_tx_stuck(),
                         (unsigned)tec, (unsigned)lec,
                         lec_name(lec),
                         (unsigned long)g_bus_bps,
                         (long)control_last_rx_value(),
                         (unsigned long)mv);

            if (lec == 3u && (tick_ms % 5000u) == 0u) {
                board_printf("       ^ ACK 错误：帧发出去了但没人应答——"
                             "检查驱动器是否上电 / 120Ω 终端电阻 / 波特率是否 1Mbps\r\n");
            }
            if (esr & CAN_ERRSR_BOFF) {
                board_printf("       ^ 总线已 bus-off（TEC 溢出），正在自动恢复\r\n");
            }
        }
    }
}
