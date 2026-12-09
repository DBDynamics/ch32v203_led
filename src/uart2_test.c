/*
 * USART2 测试固件（2026-12 改版板）
 *
 *   调试串口 = USART2，PA2 = TX / PA3 = RX，115200 8N1
 *   这一对脚直接接到 B-Link 的串口桥上
 *
 * 测试三件事：
 *   1. TX —— 每 500ms 打一行带序号的心跳，能收到就说明发送正常
 *   2. RX —— 从 B-Link 发任何字节过来，**原样回显**，并计数
 *   3. 错误 —— 统计溢出(ORE)/噪声(NE)/帧错误(FE)
 *
 * 编译：make APP=uart2
 * 产物：build/ch32v203_uart2.bin
 */

#include "board.h"
#include "board_pins.h"

int main(void)
{
    uint32_t tick     = 0;
    uint32_t rx_count = 0;
    uint32_t err_last = 0;

    board_init_early();
    board_uart_rx_irq_enable();      /* RX 走中断 + 环形缓冲，避免 115200 下丢字节 */

    board_printf("\r\n\r\n=== USART2 TEST ===\r\n");
    board_printf("PA2 = TX   PA3 = RX   115200 8N1\r\n");
    board_printf("发任意字节过来，会原样回显\r\n");
    board_printf("--- running ---\r\n");

    for (;;) {
        int c = board_uart_rx_byte();

        if (c >= 0) {
            rx_count++;
            board_uart_tx_byte((char)c);        /* 原样回显 */
        }

        tick++;

        if ((tick % 500u) == 0u) {
            uint16_t sr  = board_uart_status();
            uint32_t err = 0;

            if (sr & 0x0008u) err++;            /* ORE 溢出 */
            if (sr & 0x0004u) err++;            /* NE  噪声 */
            if (sr & 0x0002u) err++;            /* FE  帧错误 */

            board_printf("\r\n[tx] tick=%-6lu rx=%-4lu lost=%-3lu err=%lu\r\n",
                         (unsigned long)(tick / 500u),
                         (unsigned long)rx_count,
                         (unsigned long)board_uart_rx_lost(),
                         (unsigned long)(err + err_last));
            err_last += err;
        }

        board_delay_ms(1);
    }
}
