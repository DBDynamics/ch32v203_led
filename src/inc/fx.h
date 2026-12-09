#ifndef __FX_H
#define __FX_H

#include <stdint.h>

/*
 * 灯光表演引擎（4 路，8 位亮度）
 *
 * 设计思路：
 *   1. 每个"场景"只是一个函数：给定场景内时间，吐出 4 个通道的亮度。
 *   2. 亮度是"人眼看到的亮度"，不是占空比。输出前统一做 gamma 校正，
 *      否则低亮度区会跳台阶、淡入淡出会显得很硬。
 *   3. 所有场景共用一层"余晖"滤波器（快上升 / 慢下降），
 *      相当于老式示波器的荧光粉余晖：图案有了拖影，切换场景自然溶解。
 *   4. 场景按时间轴自动推进，也可以用 KEY1/KEY2 手动切。
 */

void        fx_init(void);
void        fx_tick(void);              /* 每 10ms 调一次 */
void        fx_next(void);
void        fx_prev(void);
void        fx_toggle_pause(void);
const char *fx_name(void);              /* 当前场景名，用于串口日志 */
uint8_t     fx_scene_no(void);          /* 从 1 开始的序号 */
uint8_t     fx_scene_count(void);
const uint8_t *fx_frame(void);          /* 当前 4 路亮度（gamma 前） */

#endif /* __FX_H */
