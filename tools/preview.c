/*
 * 灯效预览器（PC 端）
 *
 * 直接把 src/fx.c 编译到主机上跑：不接硬件、不看 LED，
 * 把每一帧的四路亮度写成二进制，再由 tools/preview.mjs 画成图。
 * 因为用的是同一份代码，图里看到的就是板子上会发生的。
 *
 *   cc -O2 -Isrc/inc -o build/preview tools/preview.c src/fx.c src/fx_tables.c
 *   ./build/preview > build/frames.bin
 */
#include <stdio.h>
#include <stdlib.h>
#include "fx.h"

/* fx.c 里唯一的外部依赖：把占空比交给 PWM。这里只记录不输出。 */
static uint8_t g_duty[4];

void pwm_set4(const uint8_t duty[4])
{
    for (int i = 0; i < 4; i++) {
        g_duty[i] = duty[i];
    }
}

int main(int argc, char **argv)
{
    int frames = (argc > 1) ? atoi(argv[1]) : 22000;

    fx_init();
    for (int n = 0; n < frames; n++) {
        const uint8_t *live;

        fx_tick();
        live = fx_frame();

        fputc((int)fx_scene_no(), stdout);
        for (int i = 0; i < 4; i++) fputc((int)live[i], stdout);
        for (int i = 0; i < 4; i++) fputc((int)g_duty[i], stdout);
    }
    return 0;
}
