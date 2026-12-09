/*
 * DO3 单次输出测试
 *
 *   上电 → 等 3 秒（准备时间，够你拿好万用表/看指示灯）
 *        → DO3（PA7）打开 3 秒
 *        → 关闭，此后不再动作
 *
 *  板载 LED（PB9，低电平亮）与 DO3 同步，方便用肉眼核对时序：
 *      LED 亮了 3 秒 = 固件确实按时打开了输出
 *      这时如果 PA7 上量不到高电平 → 问题在 PA7 到目标的接线上
 *
 * 编译：make APP=do3
 * 产物：build/ch32v203_do3.bin
 */

#include "board.h"
#include "board_pins.h"

#define PREP_MS    20000u       /* 上电后准备时间 */
#define PULSE_MS   3000u        /* DO3 输出时长 */
#define DO3_BIT    0x04u        /* PA7 */

int main(void)
{
    board_init_early();

    board_printf("\r\n\r\n=== DO3 单次测试 ===\r\n");
    board_printf("PA7 将在 %lu ms 后输出 %lu ms\r\n",
                 (unsigned long)PREP_MS, (unsigned long)PULSE_MS);
    board_printf("板载 LED 同步点亮，用于核对时序\r\n");

    /* 全部输出先关掉 */
    board_do_write(0x00);
    board_led(0);

    board_printf("准备中 ...\r\n");
    board_delay_ms(PREP_MS);

    board_printf(">>> DO3 打开（%lu ms）\r\n", (unsigned long)PULSE_MS);
    board_do_write(DO3_BIT);
    board_led(1);                       /* LED 同步亮，作为时序参考 */

    board_delay_ms(PULSE_MS);

    board_do_write(0x00);
    board_led(0);
    board_printf("<<< DO3 关闭，测试结束\r\n");

    for (;;) {
        board_delay_ms(1000);
    }
}
