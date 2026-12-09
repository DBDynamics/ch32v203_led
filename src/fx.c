/*
 * 灯光表演引擎
 *
 * 四颗 LED 是一条只有 4 个像素的"屏幕"。像素少，就不能靠信息量取胜，
 * 只能靠时间维度：节奏、缓动、余晖、意外感。所以这里没有"流水灯"的循环移位，
 * 而是八个各自成篇的小场景，串成一段约 3 分半的循环演出：
 *
 *   序章 -> 极光 -> 彗星 -> 心跳 -> 雨滴 -> 等离子 -> 萤火 -> 摩尔斯
 *
 * 技术上只有三层：
 *   时间轴（scene 表） -> 图形（每个 scene 的 tick 函数） -> 光子（gamma + PWM）
 *
 * 没有任何浮点：正弦查表 + 线性插值，指数衰减查表，其余是整数运算。
 * 8MHz 的 Cortex-M0 级内核也跑得动 100Hz 的实时渲染。
 */

#include "fx.h"
#include "pwm.h"

/* 注意：本文件刻意不依赖任何芯片寄存器头文件 ——
 * 这样同一份灯效代码可以直接在 PC 上编译，用 tools/preview.c 渲染成图看效果。 */

#define FX_TICK_MS      10u         /* 渲染帧率 100Hz */

extern const int16_t fx_sin_q8[257];        /* 0..90 度，Q8 */
extern const uint8_t fx_beat[71];           /* 心跳包络，10ms 一点 */

/* ------------------------------------------------------------------ 数学 ---- */

static int32_t clamp8(int32_t v)
{
    if (v < 0)   return 0;
    if (v > 255) return 255;
    return v;
}

/* 0..16384（= 0..90 度）的正弦绝对值，Q8：0..256 */
static int32_t sin_abs(uint16_t f)
{
    uint16_t i  = (uint16_t)(f >> 6);           /* 0..256 */
    uint16_t fr = (uint16_t)(f & 0x3F);
    int32_t  a  = fx_sin_q8[i];
    int32_t  b  = fx_sin_q8[i + 1];
    return a + (((b - a) * (int32_t)fr) >> 6);
}

/* 全周期正弦，相位 0..65535，返回 -256..256 */
static int32_t sin_q8(uint16_t ph)
{
    uint16_t q = (uint16_t)(ph >> 14);          /* 象限 */
    uint16_t f = (uint16_t)(ph & 0x3FFFu);

    if (q & 1u) {
        f = (uint16_t)(0x4000u - f);
    }
    int32_t v = sin_abs(f);
    return (q < 2u) ? v : -v;
}

/* xorshift32：够快、够随机，不占存储 */
static uint32_t s_rng = 0x2545F491u;

static uint32_t rnd(void)
{
    uint32_t x = s_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng = x;
    return x;
}

static uint32_t rnd_mod(uint32_t n)
{
    return rnd() % n;
}

/* ------------------------------------------------------------ 场景：序章 ---- */

/*
 * 开场：四路依次点亮，全亮一拍，然后一起熄灭交给下一个场景。
 * 这一段不"好看"，但它告诉人：这块板子上电了，四路都在。
 */
static void sc_overture(uint32_t ms, uint8_t out[4])
{
    for (int i = 0; i < 4; i++) {
        uint32_t t0 = 100u + (uint32_t)i * 170u;
        int32_t  v  = 0;

        if (ms >= t0 && ms < 900u) {
            v = (int32_t)(ms - t0);
            v = (v > 70) ? 255 : (v * 255) / 70;        /* 70ms 软启动 */
        }
        out[i] = (uint8_t)v;
    }
}

/* ------------------------------------------------------------ 场景：极光 ---- */

/*
 * 四条不同相位的正弦波以不同速度流过，叠加一点高频抖动。
 * 再用一个 16 秒周期的呼吸包络整体提亮/压暗，
 * 于是四颗灯像被风吹过的极光，永远在缓慢地改形状。
 */
static void sc_aurora(uint32_t ms, uint8_t out[4])
{
    uint16_t ph  = (uint16_t)(ms * 11u);            /* 6.0s 一圈 */
    uint16_t ph2 = (uint16_t)(ms * 29u);            /* 2.3s 一圈，做抖动 */
    uint16_t br  = (uint16_t)(ms * 4u);             /* 16s 呼吸 */

    int32_t env = 200 + (sin_q8(br) * 55) / 256;    /* 145..255 */

    for (int i = 0; i < 4; i++) {
        int32_t a = sin_q8((uint16_t)(ph + (uint16_t)(i * 11000u)));
        int32_t b = sin_q8((uint16_t)(ph2 + (uint16_t)(i * 6100u)));
        int32_t v = 148 + (a * 72) / 256 + (b * 34) / 256;

        v = (v * env) / 256;
        out[i] = (uint8_t)clamp8(v);
    }
}

/* ------------------------------------------------------------ 场景：彗星 ---- */

/*
 * 经典流水灯的"艺术化"版本：一个亮度团块沿位置连续移动，
 * 尾巴按指数衰减，位置用正弦缓动（两端的会减速、中间最快），
 * 所以它不像在跑位，更像一颗有质量的珠子在两端之间荡。
 */
static const uint8_t comet_tail[13] = {
    255, 236, 212, 186, 160, 134, 110, 88, 68, 51, 37, 26, 17
};

static void sc_comet(uint32_t ms, uint8_t out[4])
{
    int32_t s = sin_q8((uint16_t)(ms * 16u));       /* 4.1s 一个来回 */
    int32_t p = 384 + (s * 384) / 256;              /* 0..768，Q8 位置 */

    for (int i = 0; i < 4; i++) {
        int32_t d = ((int32_t)i << 8) - p;
        int32_t k;

        if (d < 0) d = -d;
        k = d >> 6;                                 /* 64 = 0.25 灯位 */
        if (k > 12) k = 12;
        out[i] = comet_tail[k];
    }
}

/* ------------------------------------------------------------ 场景：心跳 ---- */

/*
 * 一次"咚-咚"，然后安静 1.6 秒。
 * 包络是查表的指数衰减，配上余晖滤波器，看起来像血在推。
 * 四路亮度略有差异，中间两路稍暗，像光从心脏中心散开。
 */
static void sc_heart(uint32_t ms, uint8_t out[4])
{
    static const uint8_t gain[4] = { 255, 238, 226, 244 };
    uint32_t t = ms % 1600u;
    int32_t  v = 0;

    if (t < 700u) {
        v = fx_beat[t / 10u];
    }
    if (t >= 230u && t < 930u) {
        int32_t w = fx_beat[(t - 230u) / 10u];
        if (w > v) v = w;
    }

    for (int i = 0; i < 4; i++) {
        out[i] = (uint8_t)((v * gain[i]) / 256);
    }
}

/* ------------------------------------------------------------ 场景：雨滴 ---- */

/*
 * 雨落在一条四格长的水面上。每一滴在落点注入能量，
 * 能量每一步向左右各扩散一点、同时整体衰减一点，
 * 于是会看到一圈涟漪从落点往两边走、直到散尽。
 * 落点时刻是随机的 —— 这是整个演出里最"不机械"的一段。
 */
static int32_t rain_e[4];                           /* 亮度 x256，保留小数精度 */

static void sc_rain_enter(void)
{
    for (int i = 0; i < 4; i++) {
        rain_e[i] = 0;
    }
}

static void sc_rain(uint32_t ms, uint8_t out[4])
{
    int32_t ne[4];

    (void)ms;

    /* 每帧约 1.6% 概率落一滴 —— 平均 1.6 滴/秒，间隔不规则 */
    {
        uint32_t r = rnd();

        if ((r & 0xFFu) < 4u) {
            uint32_t c = (r >> 8) & 3u;

            rain_e[c]             += 170 * 256;
            rain_e[(c + 1u) & 3u] += 55 * 256;
            rain_e[(c + 3u) & 3u] += 55 * 256;
        }
    }

    for (int i = 0; i < 4; i++) {
        int32_t l = rain_e[(i + 3) & 3];
        int32_t r = rain_e[(i + 1) & 3];
        int32_t v = (rain_e[i] * 236) / 256 + (l + r) / 32;

        if (v > 255 * 256) v = 255 * 256;
        ne[i] = v;
    }

    for (int i = 0; i < 4; i++) {
        rain_e[i] = ne[i];
        out[i]    = (uint8_t)(ne[i] >> 8);
    }
}

/* ---------------------------------------------------------- 场景：等离子 ---- */

/*
 * 三组不同速度、不同空间频率的正弦互相干涉，
 * 产生一种"液体的电"的流动感。速度取得互质，所以肉眼几乎看不到重复。
 */
static void sc_plasma(uint32_t ms, uint8_t out[4])
{
    uint16_t a = (uint16_t)(ms * 41u);
    uint16_t b = (uint16_t)(ms * 17u + 12000u);
    uint16_t c = (uint16_t)(ms * 73u + 44000u);

    for (int i = 0; i < 4; i++) {
        int32_t v = 116;

        v += (sin_q8((uint16_t)(a + (uint16_t)(i * 15000u))) * 74) / 256;
        v += (sin_q8((uint16_t)(b + (uint16_t)((i * i) * 8000u))) * 48) / 256;
        v += (sin_q8((uint16_t)(c * 2u + (uint16_t)(i * 5000u))) * 20) / 256;
        out[i] = (uint8_t)clamp8(v);
    }
}

/* ---------------------------------------------------------- 场景：萤火虫 ---- */

/*
 * 每一路都是一个独立的生命体：慢速地朝一个随机目标漂移，
 * 目标大多偏暗，偶尔出现一只亮的。四路的目标切换时刻互相独立，
 * 所以永远不会同步成"一起呼吸"。
 */
static int32_t  ff_cur[4];
static uint8_t  ff_tgt[4];
static uint16_t ff_timer[4];

static void sc_firefly_enter(void)
{
    for (int i = 0; i < 4; i++) {
        ff_cur[i]   = 0;
        ff_tgt[i]   = (uint8_t)(rnd() & 0x7Fu);
        ff_timer[i] = (uint16_t)(30u + rnd_mod(70u));
    }
}

static void sc_firefly(uint32_t ms, uint8_t out[4])
{
    (void)ms;

    for (int i = 0; i < 4; i++) {
        int32_t d;

        if (ff_timer[i] > 0u) {
            ff_timer[i]--;
        }
        if (ff_timer[i] == 0u) {
            uint32_t r = rnd();

            /*
             * 只有 1/8 的机会去一个亮目标（150..255），其余时间都贴着黑走。
             * 一开始这里给的是 1/2 概率，结果四条都常年亮着，像四盏路灯；
             * 萤火虫的关键不是"亮"，而是"大部分时间不亮，然后突然一闪"。
             */
            if ((r & 7u) == 0u) {
                ff_tgt[i] = (uint8_t)(150u + ((r >> 8) % 106u));
            } else {
                ff_tgt[i] = (uint8_t)((r >> 8) % 44u);
            }
            ff_timer[i] = (uint16_t)(22u + ((r >> 16) % 70u));
        }

        d = (int32_t)ff_tgt[i] - ff_cur[i];
        ff_cur[i] += d / 6 + ((d > 0) ? 1 : ((d < 0) ? -1 : 0));
        out[i] = (uint8_t)clamp8(ff_cur[i]);
    }
}

/* ---------------------------------------------------------- 场景：摩尔斯 ---- */

/*
 * 用光说一句话：ART。
 * 点 = 130ms，划 = 3 点，字母间隔 3 点，词尾 7 点。
 * 这里不用硬开关，靠余晖滤波器做 20ms 的起落，看起来像在呼吸着发光。
 */
static const uint8_t morse_on[12]  = { 1, 0, 1, 0,  1, 0, 1, 0, 1, 0,  1, 0 };
static const uint8_t morse_len[12] = { 1, 1, 3, 3,  1, 1, 3, 1, 1, 3,  3, 7 };

static void sc_morse(uint32_t ms, uint8_t out[4])
{
    const uint32_t unit  = 130u;
    const uint32_t total = 28u * unit;              /* 3640ms 一句话 */
    uint32_t       t     = ms % total;
    uint32_t       acc   = 0;
    int            on    = 0;

    for (unsigned i = 0; i < sizeof(morse_len); i++) {
        uint32_t d = (uint32_t)morse_len[i] * unit;

        if (t < acc + d) {
            on = morse_on[i];
            break;
        }
        acc += d;
    }

    for (int i = 0; i < 4; i++) {
        out[i] = on ? 255u : 0u;
    }
}

/* ------------------------------------------------------------- 场景表 ---- */

typedef struct {
    const char *name;
    uint32_t    dur_ms;
    uint8_t     attack;         /* 余晖上升系数 /256，越大越快 */
    uint8_t     release;        /* 余晖下降系数 /256，越大越快 */
    void      (*enter)(void);
    void      (*tick)(uint32_t ms, uint8_t out[4]);
} scene_t;

static const scene_t s_scenes[] = {
    { "overture", 1600u,  200, 200, 0,             sc_overture },
    { "aurora",  45000u,  120,  26, 0,             sc_aurora   },
    { "comet",   24000u,  200,  40, 0,             sc_comet    },
    { "heart",   12000u,  230,  16, 0,             sc_heart    },
    { "rain",    35000u,  170,  32, sc_rain_enter, sc_rain     },
    { "plasma",  30000u,  170,  44, 0,             sc_plasma   },
    { "firefly", 40000u,  110,  30, sc_firefly_enter, sc_firefly },
    { "morse",   22000u,  180,  95, 0,             sc_morse    },
};

#define SCENE_COUNT (sizeof(s_scenes) / sizeof(s_scenes[0]))

/* --------------------------------------------------------------- 引擎 ---- */

static uint32_t s_ms;               /* 当前场景已经跑了多久 */
static uint8_t  s_idx;              /* 当前场景下标 */
static uint8_t  s_live[4];          /* 余晖滤波后的亮度 */
static uint8_t  s_paused;

static void fx_enter(uint8_t idx)
{
    s_idx = (uint8_t)(idx % SCENE_COUNT);
    s_ms  = 0;
    if (s_scenes[s_idx].enter) {
        s_scenes[s_idx].enter();
    }
}

void fx_init(void)
{
    for (int i = 0; i < 4; i++) {
        s_live[i] = 0;
    }
    s_paused = 0;
    fx_enter(0);
}

/*
 * 余晖：亮度朝目标值逼近，但上升快、下降慢。
 * 这一步把"数字开关"变成了"有惯性的光"，
 * 也是场景切换时那种溶解感的来源，所以不需要额外的交叉淡入。
 */
void fx_tick(void)
{
    const scene_t *sc = &s_scenes[s_idx];
    uint8_t        raw[4] = { 0, 0, 0, 0 };
    uint8_t        duty[4];

    if (!s_paused) {
        s_ms += FX_TICK_MS;
        if (s_ms >= sc->dur_ms) {
            fx_enter((uint8_t)(s_idx + 1u));
            sc = &s_scenes[s_idx];
        }
    }

    sc->tick(s_ms, raw);

    for (int i = 0; i < 4; i++) {
        int32_t d = (int32_t)raw[i] - (int32_t)s_live[i];
        int32_t k = (d >= 0) ? (int32_t)sc->attack : (int32_t)sc->release;

        s_live[i] = (uint8_t)clamp8((int32_t)s_live[i] + ((d * k) >> 8));
    }

    /*
     * gamma：人眼对亮度的响应接近幂函数，直接按比例给占空比，
     * 淡入淡出会显得"前半段没变化、后半段突然亮"。
     * 这里用 v*(v+24)/256 近似 gamma 1.8，低亮度区也能留住细节。
     */
    for (int i = 0; i < 4; i++) {
        uint32_t v = s_live[i];
        uint32_t g = (v * (v + 24u)) >> 8;

        duty[i] = (uint8_t)(g > 255u ? 255u : g);
    }
    pwm_set4(duty);
}

void fx_next(void)
{
    fx_enter((uint8_t)(s_idx + 1u));
}

void fx_prev(void)
{
    fx_enter((uint8_t)((s_idx + SCENE_COUNT - 1u) % SCENE_COUNT));
}

void fx_toggle_pause(void)
{
    s_paused ^= 1u;
}

const char *fx_name(void)
{
    return s_scenes[s_idx].name;
}

uint8_t fx_scene_no(void)
{
    return (uint8_t)(s_idx + 1u);
}

uint8_t fx_scene_count(void)
{
    return (uint8_t)SCENE_COUNT;
}

const uint8_t *fx_frame(void)
{
    return s_live;
}
