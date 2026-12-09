/*
 * 转轮控制逻辑 —— 从 STM32F103 工程整体移植
 *
 * 来源：DBDynamics/firmwareProjectF103SingleFlip
 *   Src/timer.c   stateMachineUpdate()  —— 这里逐状态照搬
 *   Src/can.c     sendCANMsg() / CANRxData() —— 这里是 sdo_send() / can_poll()
 *   Src/io.c      IO_IN() / getUPS()    —— 这里是 board_di_read()
 *
 * 保留了原工程的语义：
 *   · 类 CANopen SDO 帧：byte0..1 = index，byte2..3 = subindex，byte4..7 = value（小端）
 *   · 发送 ID = 0x580 + 节点号；subindex 0=写 1=读 2=写确认 3=读确认
 *   · 上电双重回零 → 离开回零位 25000 脉冲 → 再回零 → 回 0 位
 *   · 按一次按钮，1 轴目标位置 += 10000 脉冲（10 叶片，一格）
 *
 * 刻意没有移植的部分（都是与原控制逻辑无关的外围）：
 *   lib 层的 iap.c（在线升级）、des.c（加密）、cloop.c（电流环）、
 *   pwm.c（本板不发 PWM，电机由总线上的步进驱动器驱动）、serial.c。
 */

#include "control.h"
#include "board.h"
#include "board_pins.h"

/* ------------------------------------------------------- 协议常量 ---- */

#define FUNC_TSDO       0x580u      /* 发送 SDO 的基址 */
#define IDX_MODE        1           /* ModesofOperationIndex */
#define IDX_POS         49          /* StepperRunPosIndex */
#define SUB_WRITE       0
#define SUB_READ        1
#define SUB_WRITE_OK    2
#define SUB_READ_OK     3
#define OPMODE_HOMING   40

#define BLADE_PULSE     10000       /* 10 叶片：一圈 100000 脉冲 */
#define FLIP_PULSE      50000       /* flipPostion，轴 5 的旧参数 */
#define HOME_OFFSET     25000       /* state 11 里"离开回零位"的偏移 */

/* ------------------------------------------------------- 板级映射 ---- */
/*
 * 原工程：按键 = PB3（IO_IN bit0，低电平有效），UPS = PB12。
 * 本板  ：DI1 = PB1，板载下拉，按下给高电平 → 高有效。
 * 如果实际接的是别的 DI，只改 APP_BUTTON_DI_BIT 即可。
 */
#define APP_BUTTON_DI_BIT    0      /* 0..3 = DI1..DI4 */
#define APP_BUTTON_KEY_BIT   0      /* 0..3 = KEY1..KEY4 */
#define APP_BUTTON_ACTIVE_HIGH 1    /* 板载下拉 → 高有效 */

/* 本板没接 UPS 时置 0：否则原逻辑会因为读不到 UPS 信号直接卡死在 state 30 */
#define APP_HAS_UPS          0

/* ---- 随机页数 ----
 *
 * 每次按键前进 N 页，N 在 [MIN, MAX] 里均匀取。
 *
 * 为什么默认是 1..10 而不是别的：
 * 转轮一圈 10 页，每页 10000 脉冲。若 N 在 1..10 上均匀分布，
 * 那么无论当前停在哪一页，按下之后落在任意一页的概率都恰好是 1/10。
 * 换句话说，"随机前进 N 页" == "随机跳到某一页"，且不会偏向任何一页。
 *
 * 把 RANDOM_MODE 改成 0 就退回原来的"每按一次前进一页"。
 */
#define APP_RANDOM_MODE      1
#define APP_RANDOM_MIN       1
#define APP_RANDOM_MAX       10

/* 实际在总线上的节点。只挂 1 号驱动器时保持 0x01：
 * 向不存在的节点发帧会让 TEC 一路涨到 bus-off。 */
#define APP_NODE_MASK        0x01u

/* ------------------------------------------------------------ 状态 ---- */

enum {
    ST_POWER_WAIT   = 0,    /* 上电延时 1s */
    ST_HOMING       = 1,    /* 发回零命令 */
    ST_WAIT_HOME    = 6,    /* 轮询 1 轴运行模式 */
    ST_LEAVE_HOME   = 11,   /* 正转 25000 脉冲离开回零位 */
    ST_WAIT_3S      = 16,   /* 等 3s，然后第二次回零 */
    ST_GOTO_ZERO    = 17,   /* 目标位置回 0 */
    ST_WAIT_2S      = 22,   /* 等 2s */
    ST_WAIT_BUTTON  = 23,   /* 等按键 */
    ST_SEND_AXIS1   = 24,
    ST_SEND_AXIS2   = 25,
    ST_SEND_AXIS3   = 26,
    ST_SEND_AXIS4   = 27,
    ST_SEND_AXIS5   = 28,
    ST_SETTLE       = 29,   /* 0.1s 后回到等按键 */
    ST_UPS_FAULT    = 30,   /* 掉电保护：原工程这里是空实现，只停住 */
};

static int st_state;
static int st_counter;
static int st_tp = 200000;
static int st_target[6];
static int st_display;
static int st_together;
static int st_second_home_flag;
static int st_second_home_done;
static int st_last_btn;
static int st_home_wdog;           /* 回零等待计时，只用于提示 */
static int st_home_warned;
static int st_led_phase;

/* 最近一帧收到的报文（原工程的全局 msg / pmsg） */
static struct {
    uint16_t id;
    uint8_t  data[8];
    uint8_t  dlc;
    uint8_t  valid;
} g_rx;

static uint32_t g_rng = 0x1234567u;
static uint32_t g_tx_count;
static uint32_t g_rx_key;
static int32_t  g_rx_val;
static uint32_t g_rx_last_key;
static uint32_t g_rx_quiet;
static uint32_t g_rx_count;

/* ------------------------------------------------------------ 工具 ---- */

static uint32_t rnd(void)
{
    uint32_t x = g_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng = x;
    return x;
}

static int32_t rd32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                     ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

/* 发送一帧 SDO。quiet=1 时不打印（轮询用的读请求会刷屏） */
static void sdo_send(int node, int index, int sub, int32_t value, int quiet)
{
    uint8_t d[8];
    int     ret;

    d[0] = (uint8_t)(index & 0xFF);
    d[1] = (uint8_t)((index >> 8) & 0xFF);
    d[2] = (uint8_t)(sub & 0xFF);
    d[3] = (uint8_t)((sub >> 8) & 0xFF);
    d[4] = (uint8_t)((uint32_t)value & 0xFF);
    d[5] = (uint8_t)(((uint32_t)value >> 8) & 0xFF);
    d[6] = (uint8_t)(((uint32_t)value >> 16) & 0xFF);
    d[7] = (uint8_t)(((uint32_t)value >> 24) & 0xFF);

    ret = board_can_send((uint16_t)(FUNC_TSDO + node), d, 8);
    g_tx_count++;

    if (!quiet) {
        board_printf("[tx] %03lX idx=%-2d sub=%d val=%-7ld %s\r\n",
                     (unsigned long)(FUNC_TSDO + node), index, sub,
                     (long)value, ret == 0 ? "" : "(no mailbox)");
    }
}

static const char *state_name(int s)
{
    switch (s) {
        case ST_POWER_WAIT:  return "POWER_WAIT";
        case ST_HOMING:      return "HOMING";
        case ST_WAIT_HOME:   return "WAIT_HOME";
        case ST_LEAVE_HOME:  return "LEAVE_HOME";
        case ST_WAIT_3S:     return "WAIT_3S";
        case ST_GOTO_ZERO:   return "GOTO_ZERO";
        case ST_WAIT_2S:     return "WAIT_2S";
        case ST_WAIT_BUTTON: return "WAIT_BUTTON";
        case ST_SEND_AXIS1:  return "SEND_AXIS1";
        case ST_SEND_AXIS2:  return "SEND_AXIS2";
        case ST_SEND_AXIS3:  return "SEND_AXIS3";
        case ST_SEND_AXIS4:  return "SEND_AXIS4";
        case ST_SEND_AXIS5:  return "SEND_AXIS5";
        case ST_SETTLE:      return "SETTLE";
        case ST_UPS_FAULT:   return "UPS_FAULT";
        default:             return "?";
    }
}

/* ------------------------------------------------------------ 输入 ---- */

static int button_down(void)
{
    uint8_t di  = board_di_read();
    uint8_t key = board_key_read();      /* 1 = 按下（上拉，按下接地） */

    /* 两路都认：板载 DI1 是高有效，遥控按键 KEY1 是低有效。
     * 现在还不知道按钮实际接在哪一路，先都接受；确认后再注释掉一个。 */
    if (di & (1u << APP_BUTTON_DI_BIT)) {
        return 1;
    }
    return (key & (1u << APP_BUTTON_KEY_BIT)) ? 1 : 0;
}

/* ------------------------------------------------------ CAN 收包 ---- */

void control_tick_1ms(void)
{
    board_can_collect_tx();
    uint16_t id;
    uint8_t  data[8];
    uint8_t  dlc;

    /* 一次把 FIFO 排空：100Hz 的轮询太慢，堆积会丢回包 */
    while (board_can_recv(&id, data, &dlc)) {
        g_rx.id    = id;
        g_rx.dlc   = dlc;
        g_rx.valid = 1;
        g_rx_count++;
        for (int i = 0; i < 8; i++) {
            g_rx.data[i] = data[i];
        }

        {
            /* 去重 + 限速：100Hz 轮询的重复回包不再刷屏，只在内容变化时打印 */
            int32_t  idx = data[0] | (data[1] << 8);
            int32_t  sub = data[2] | (data[3] << 8);
            int32_t  val = rd32(&data[4]);
            uint32_t key = (((uint32_t)id << 24) ^ ((uint32_t)idx << 16) ^
                            ((uint32_t)sub << 8) ^ (uint32_t)(val & 0xFF));

            g_rx_key = key;
            g_rx_val = val;
            if (key != g_rx_last_key || g_rx_quiet >= 200u) {
                board_printf("[rx] %03lX idx=%-2d sub=%d val=%ld\r\n",
                             (unsigned long)id, (int)idx, (int)sub, (long)val);
                g_rx_last_key = key;
                g_rx_quiet = 0;
            } else {
                g_rx_quiet++;
            }
        }
    }
}

/* ------------------------------------------------- 100Hz 状态机 ---- */

static void sm_update(void)
{
    /* ---- 10ms 一次：按键在本函数里判沿（原工程也是 100Hz 采样） */

    switch (st_state) {
    case ST_POWER_WAIT:
        if (++st_counter >= 100) {          /* 100 × 10ms = 1s */
            st_counter = 0;
            st_state = ST_HOMING;
        }
        break;

    case ST_HOMING:
        sdo_send(1, IDX_MODE, SUB_WRITE, OPMODE_HOMING, 0);
        st_home_wdog = 0;
        st_state = ST_WAIT_HOME;
        break;

    case ST_WAIT_HOME: {
        /* 回包：1 号节点，index=运行模式，subindex=读确认，值不再是 HOMING → 回零完成 */
        if (g_rx.valid && (g_rx.id & 0x7F) == 1) {
            int idx = g_rx.data[0] | (g_rx.data[1] << 8);
            int sub = g_rx.data[2] | (g_rx.data[3] << 8);
            int val = (int)rd32(&g_rx.data[4]);

            if (idx == IDX_MODE && sub == SUB_READ_OK && val != OPMODE_HOMING) {
                g_rx.valid = 0;
                st_state = st_second_home_flag ? ST_GOTO_ZERO : ST_LEAVE_HOME;
                board_printf("[sm] 回零完成 val=%d\r\n", val);
                break;
            }
        }
        sdo_send(1, IDX_MODE, SUB_READ, 0, 1);

        /*
         * 原工程没有超时，只是一直轮询。我一开始加了"10s 重发 HOMING"的看门狗，
         * 结果回零超过 10s 时会被自己反复打断、永远回不完 —— 已改回原行为。
         * 只在超时后提示一次，不再重发。
         */
        if (++st_home_wdog == 3000 && !st_home_warned) {
            st_home_warned = 1;
            board_printf("[sm] 已等 30s 仍在回零（val=40），继续等待，不打断\r\n");
        }
        break;
    }

    case ST_LEAVE_HOME:
        st_tp = HOME_OFFSET;
        sdo_send(1, IDX_POS, SUB_WRITE, st_tp, 0);
        st_state = ST_WAIT_3S;
        break;

    case ST_WAIT_3S:
        if (++st_counter > 300) {           /* 3s */
            st_counter = 0;
            st_second_home_flag = 1;        /* 第二遍回零 */
            if (st_second_home_done == 1) {
                st_state = ST_GOTO_ZERO;
            } else {
                st_state = ST_HOMING;
            }
        }
        break;

    case ST_GOTO_ZERO:
        st_tp = 0;
        st_second_home_done = 1;
        sdo_send(1, IDX_POS, SUB_WRITE, st_tp, 0);
        st_state = ST_WAIT_2S;
        break;

    case ST_WAIT_2S:
        if (++st_counter > 200) {           /* 2s */
            st_counter = 0;
            st_state = ST_WAIT_BUTTON;
            board_printf("[sm] 就绪：按一次按钮前进一个叶片（%d 脉冲）\r\n", BLADE_PULSE);
        }
        break;

    case ST_WAIT_BUTTON: {
        int now = button_down();

        if (now && !st_last_btn) {
            int pages = 1;

#if APP_RANDOM_MODE
            pages = APP_RANDOM_MIN +
                    (int)(rnd() % (uint32_t)(APP_RANDOM_MAX - APP_RANDOM_MIN + 1));
#endif
            st_display++;
            st_together++;
            st_target[0] += pages * BLADE_PULSE;

            board_printf("[sm] 按键 #%d -> 前进 %d 页 -> 目标 %d 脉冲（第 %d 页）\r\n",
                         st_display, pages, st_target[0], control_page());
            st_state = ST_SEND_AXIS1;
        }
        st_last_btn = now;
        break;
    }

    case ST_SEND_AXIS1:
        sdo_send(1, IDX_POS, SUB_WRITE, st_target[0], 0);
        st_state = (APP_NODE_MASK & 0x02u) ? ST_SEND_AXIS2 : ST_SETTLE;
        break;

    case ST_SEND_AXIS2:
        sdo_send(2, IDX_POS, SUB_WRITE, st_target[1], 0);
        st_state = (APP_NODE_MASK & 0x04u) ? ST_SEND_AXIS3 : ST_SETTLE;
        break;

    case ST_SEND_AXIS3:
        sdo_send(3, IDX_POS, SUB_WRITE, st_target[2], 0);
        st_state = (APP_NODE_MASK & 0x08u) ? ST_SEND_AXIS4 : ST_SETTLE;
        break;

    case ST_SEND_AXIS4:
        sdo_send(4, IDX_POS, SUB_WRITE, st_tp, 0);
        st_state = (APP_NODE_MASK & 0x10u) ? ST_SEND_AXIS5 : ST_SETTLE;
        break;

    case ST_SEND_AXIS5:
        /* 轴 5 沿用原工程的随机逻辑：每 10 格换一次位置，再随机落 1/4 圈 */
        st_tp = (int)(st_display / 10000) * FLIP_PULSE + (int)(rnd() % 4u) * 50000 / 4;
        sdo_send(5, IDX_POS, SUB_WRITE, st_tp, 0);
        st_state = ST_SETTLE;
        break;

    case ST_SETTLE:
        if (++st_counter > 10) {            /* 0.1s */
            st_counter = 0;
            st_state = ST_WAIT_BUTTON;
        }
        break;

    case ST_UPS_FAULT:
        /* 原工程此处为空：掉电期间停住，恢复后由 UPS 检测分支拉回 state 0 */
        break;

    default:
        st_state = ST_POWER_WAIT;
        st_counter = 0;
        break;
    }
}

/* ------------------------------------------------------------ LED ---- */
/*
 * 原工程 LED 只在上电时灭一次，没有状态指示。这里补上：
 *   回零/初始化：5Hz 快闪    就绪等按键：1Hz 慢闪
 *   运动中：常亮             掉电保护：灭
 */
static void led_update(void)
{
    int on;

    st_led_phase = (st_led_phase + 1) % 100;

    if (st_state <= ST_WAIT_2S) {
        on = (st_led_phase % 10) < 5;
    } else if (st_state == ST_WAIT_BUTTON) {
        on = (st_led_phase % 100) < 20;
    } else if (st_state == ST_UPS_FAULT) {
        on = 0;
    } else {
        on = 1;
    }
    board_led(on);
}

void control_tick_10ms(void)
{
    /* 输入监视：任何一路 DI 变化都打印，方便确认按钮接在哪一路 */
    {
        static uint8_t last_di;
        static uint8_t last_key;
        uint8_t di = board_di_read();

        if (di != last_di || board_key_read() != last_key) {
            last_key = board_key_read();
            uint8_t key = board_key_read();

            board_printf("[di]  DI1=%u DI2=%u DI3=%u DI4=%u  |  KEY1=%u KEY2=%u KEY3=%u KEY4=%u\r\n",
                         di & 1u, (di >> 1) & 1u, (di >> 2) & 1u, (di >> 3) & 1u,
                         key & 1u, (key >> 1) & 1u, (key >> 2) & 1u, (key >> 3) & 1u);
            last_di = di;
        }
    }

    sm_update();
    led_update();
}

/* ------------------------------------------------------------ 初始化 ---- */

void control_init(void)
{
    st_state = ST_POWER_WAIT;
    st_counter = 0;
    st_tp = 200000;
    st_display = 0;
    st_together = 0;
    st_second_home_flag = 0;
    st_second_home_done = 0;
    st_last_btn = button_down();
    st_home_wdog = 0;
    st_led_phase = 0;

    /* 随机种子：SysTick 残值 + 两次 ADC 采样，保证每次上电的序列不一样 */
    g_rng = 0x2545F491u ^ (uint32_t)SysTick->CNT ^
            ((uint32_t)board_vbat_raw() << 16) ^ (uint32_t)board_vbat_raw();

    for (int i = 0; i < 6; i++) {
        st_target[i] = 0;
    }
    g_rx.valid = 0;

#if APP_HAS_UPS
    /* UPS 检测移植：原工程用 PB12，读到 0 视为掉电 */
    {
        int ups = (board_di_read() >> 3) & 1;

        if (!ups) {
            st_state = ST_UPS_FAULT;
        }
    }
#endif
}

int control_state(void)
{
    return st_state;
}

const char *control_state_name(void)
{
    return state_name(st_state);
}

int control_blade_count(void)
{
    return st_display;
}

int control_target(void)
{
    return st_target[0];
}

/* 当前页 = 目标脉冲 / 每页脉冲，再对 10 取模。返回 1..10，日志里直读 */
int control_page(void)
{
    int n = (st_target[0] / BLADE_PULSE) % 10;

    if (n < 0) {
        n += 10;
    }
    return n + 1;
}

uint32_t control_tx_count(void)
{
    return g_tx_count;
}

uint32_t control_rx_count(void)
{
    return g_rx_count;
}

int32_t control_last_rx_value(void)
{
    return g_rx_val;
}
