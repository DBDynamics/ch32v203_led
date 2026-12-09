/*
 * IO 联动固件
 *
 *   DO1（PA5）—— 每 1 秒采样 DI1，有信号 → 关，无信号 → 开（反相跟随）
 *
 *   DO2（PA6）—— 单稳态延时输出：
 *       DI1 由"触发(1)"变成"不触发(0)"的瞬间，DO2 打开，保持 2 分钟后自动关闭
 *
 *   DO3（PA7）—— 长周期脉冲：
 *       每 8 小时打开一次，每次保持 3 秒
 *
 * 采样分两档：
 *   · DO1 沿用 1 秒周期
 *   · 边沿检测用 10ms，否则下降沿最晚要等 1 秒才被发现，30 秒脉冲会不准
 *
 * 时间基准说明：
 *   now_ms 是 32 位毫秒计数，能跑 49.7 天。所有比较都用
 *   `(int32_t)(now - target) >= 0`，而不是 `now >= target`，
 *   这样即使计数器回绕，8 小时的周期也不会失效。
 *
 * 编译：make APP=simple
 * 产物：build/ch32v203_io.bin
 */

#include "board.h"
#include "board_pins.h"

/* ---- 可调参数 ---- */

#define CTRL_PERIOD_MS    1000u     /* DO1 的采样周期 */
#define EDGE_SCAN_MS      10u       /* 主循环节拍（边沿检测） */

#define DO2_PULSE_MS      120000u   /* DO2 输出多久：2 分钟 */

#define DO3_PERIOD_MS     (4u * 3600u * 1000u)   /* DO3 周期：4 小时，一天 6 次 */
#define DO3_PULSE_MS      3000u                  /* DO3 每次输出：3 秒 */

/*
 * DO3 第一次什么时候来。默认等于一个完整周期（上电后 8 小时）。
 * 想立刻验证硬件，把它改成 5000u（上电 5 秒后打一次），测完再改回来。
 */
#define DO3_FIRST_MS      DO3_PERIOD_MS

#define POWERUP_SETTLE_MS 20u       /* 上电先等一会儿，避开引脚浮空毛刺 */

/* ---- 引脚位 ---- */
#define DO1_BIT           0x01u     /* PA5 */
#define DO2_BIT           0x02u     /* PA6 */
#define DO3_BIT           0x04u     /* PA7 */

/* 无符号时差比较，回绕也成立 */
static int time_reached(uint32_t now, uint32_t target)
{
    return ((int32_t)(now - target) >= 0) ? 1 : 0;
}

int main(void)
{
    uint32_t now_ms      = 0;
    uint32_t pulse_start = 0;
    uint32_t do3_next    = 0;
    uint32_t do3_off_at  = 0;
    uint8_t  pulse_on    = 0;
    uint8_t  do3_on      = 0;
    uint8_t  do1         = 1;
    uint8_t  last_di1;

    board_init_early();

    board_printf("\r\n\r\n=== IO 联动 v3 ===\r\n");
    board_printf("DI1(PB1) -> DO1(PA5) 反相, %lu ms 采样\r\n", (unsigned long)CTRL_PERIOD_MS);
    board_printf("             DO2(PA6) 释放沿起 %lu ms\r\n", (unsigned long)DO2_PULSE_MS);
    board_printf("             DO3(PA7) 每 %lu s 打开 %lu ms\r\n",
                 (unsigned long)(DO3_PERIOD_MS / 1000u), (unsigned long)DO3_PULSE_MS);
    board_printf("--- running ---\r\n");

    board_delay_ms(POWERUP_SETTLE_MS);

    /* 上电对齐状态，避免把开机当成一次边沿 */
    last_di1 = (uint8_t)(board_di_read() & 0x01u);
    do1      = last_di1 ? 0u : 1u;
    do3_next = now_ms + DO3_FIRST_MS;

    board_do_write((uint8_t)(do1 ? DO1_BIT : 0u));

    for (;;) {
        uint8_t di1 = (uint8_t)(board_di_read() & 0x01u);

        /* ---- 1. 边沿检测：触发(1) → 不触发(0) ---- */
        if (last_di1 && !di1) {
            pulse_on    = 1;
            pulse_start = now_ms;
            board_printf("[do2] t=%8lu ms  释放沿 → 打开 %lu ms\r\n",
                         (unsigned long)now_ms, (unsigned long)DO2_PULSE_MS);
        }
        last_di1 = di1;

        /* ---- 2. DO1：每 1 秒采样一次 ---- */
        if ((now_ms % CTRL_PERIOD_MS) == 0u) {
            do1 = di1 ? 0u : 1u;
            board_printf("[io]  t=%8lu ms  DI1=%u -> DO1=%u DO2=%u DO3=%u\r\n",
                         (unsigned long)now_ms, (unsigned)di1,
                         (unsigned)do1, (unsigned)pulse_on, (unsigned)do3_on);
        }

        /* ---- 3. DO2：到点关闭 ---- */
        if (pulse_on && time_reached(now_ms, pulse_start + DO2_PULSE_MS)) {
            pulse_on = 0;
            board_printf("[do2] t=%8lu ms  到时 → 关闭\r\n", (unsigned long)now_ms);
        }

        /* ---- 4. DO3：8 小时一次，每次 3 秒 ---- */
        if (!do3_on && time_reached(now_ms, do3_next)) {
            do3_on     = 1;
            do3_off_at = now_ms + DO3_PULSE_MS;
            board_printf("[do3] t=%8lu ms  周期到 → 打开 %lu ms\r\n",
                         (unsigned long)now_ms, (unsigned long)DO3_PULSE_MS);
        }
        if (do3_on && time_reached(now_ms, do3_off_at)) {
            do3_on   = 0;
            /* 下一次用"计划时间 + 周期"，不要用"关断时刻 + 周期"，
             * 否则每次都会多拖 3 秒，一天累计偏差 9 秒 */
            do3_next = do3_next + DO3_PERIOD_MS;
            board_printf("[do3] t=%8lu ms  到时 → 关闭，下次 %lu s 后\r\n",
                         (unsigned long)now_ms,
                         (unsigned long)(DO3_PERIOD_MS / 1000u));
        }

        /* ---- 5. 一次性写三路输出 ---- */
        board_do_write((uint8_t)((do1 ? DO1_BIT : 0u) |
                                 (pulse_on ? DO2_BIT : 0u) |
                                 (do3_on ? DO3_BIT : 0u)));

        board_delay_ms(EDGE_SCAN_MS);
        now_ms += EDGE_SCAN_MS;
    }
}
