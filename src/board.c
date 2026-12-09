/*
 * 板级支持实现 —— CH32V203C6T6
 *
 * 时钟由 SDK 的 SystemInit() 负责：HSE 8MHz × 18 = 144MHz（见 sdk/src/system_ch32v20x.c）。
 * 本文件只负责外设：GPIO / USART1(重映射) / ADC1 / CAN1 / SysTick 延时。
 */

#include "board.h"
#include "board_pins.h"

#include <stdarg.h>

/* ------------------------------------------------------------------ 引脚 ---- */

#define DO1_PORT  GPIOA
#define DO1_PIN   GPIO_Pin_5
#define DO2_PORT  GPIOA
#define DO2_PIN   GPIO_Pin_6
#define DO3_PORT  GPIOA
#define DO3_PIN   GPIO_Pin_7
#define DO4_PORT  GPIOB
#define DO4_PIN   GPIO_Pin_0

#define DI1_PIN   GPIO_Pin_1
#define DI2_PIN   GPIO_Pin_2
#define DI3_PIN   GPIO_Pin_10
#define DI4_PIN   GPIO_Pin_11

#define KEY1_PIN  GPIO_Pin_12
#define KEY2_PIN  GPIO_Pin_13
#define KEY3_PIN  GPIO_Pin_14
#define KEY4_PIN  GPIO_Pin_15

/* -------------------------------------------------------------- SysTick ---- */

/*
 * 与厂商 debug.c 的 Delay_Ms 同一套序列：SR 清标志 → CMP 装计数值 →
 * CTLR.bit4 复位计数 → CTLR.bit5|bit0 启动 → 轮询 SR.bit0 → 关掉 bit0。
 * SysTick 计数时钟为 HCLK/8（144MHz 下 18 个计数 = 1us）。
 */
void board_delay_ms(uint32_t ms)
{
    SysTick->SR &= ~(1u << 0);
    SysTick->CMP = (uint32_t)(ms * (SystemCoreClock / 8000u));

    SysTick->CTLR |= (1u << 4);
    SysTick->CTLR |= (1u << 5) | (1u << 0);

    while ((SysTick->SR & (1u << 0)) == 0) {
    }
    SysTick->CTLR &= ~(1u << 0);
}

static void board_systick_init(void)
{
    SysTick->CTLR = 0;
    SysTick->SR   = 0;
    SysTick->CNT  = 0;
    SysTick->CMP  = 0;
}

/* --------------------------------------------------------------- 调试串口 ---- */

/*
 * 2026-12 板子改版：调试串口从 USART1（PB6/PB7）挪到了 USART2（PA2/PA3），
 * 直接接到 B-Link 上；PA9/PA10 留给 485。由 board_pins.h 的
 * BOARD_DEBUG_UART 选择（1 = USART1，2 = USART2）。
 */

#if BOARD_DEBUG_UART == 2
#define DBG_USART   USART2
#else
#define DBG_USART   USART1
#endif

/*
 * 把 USART1 的 TX/RX 挂到哪一组引脚上：
 *   remap = 0 -> PA9 / PA10（默认映射）
 *   remap = 1 -> PB6 / PB7（重映射 1）
 * 用途之一是上电自检：两边轮流发一行，谁的线上有波形就是谁。
 * USART2 用不着这个函数（PA2/PA3 是固定映射）。
 */
void board_uart_pins(int remap)
{
    GPIO_InitTypeDef gpio = {0};
    uint32_t         pcfr1;
    uint32_t         pcfr2;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_APB2Periph_AFIO, ENABLE);

    /*
     * USART1 的重映射是 2 位字段：低位 AFIO_PCFR1[2]，高位 AFIO_PCFR2[26]。
     * 这里直接写寄存器——SPL 的 GPIO_Remap_USART1_HighBit 常量算出来落在 PCFR2[10]，
     * 对 CH32V20x 是错的，所以不用它。
     * 四组 TX/RX 引脚全部配成复用/浮空，之后只靠这两位决定信号从哪组出去，
     * 便于一次固件扫完 remap = 0/1/2/3。
     */
    pcfr1 = AFIO->PCFR1 & ~(1u << 2);
    pcfr2 = AFIO->PCFR2 & ~(1u << 26);
    if (remap & 0x1) pcfr1 |= (1u << 2);
    if (remap & 0x2) pcfr2 |= (1u << 26);
    AFIO->PCFR1 = pcfr1;
    AFIO->PCFR2 = pcfr2;

    /* 可能的 TX 脚：PA9、PB6（推挽复用） */
    gpio.GPIO_Pin   = GPIO_Pin_9;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin = GPIO_Pin_6;
    GPIO_Init(GPIOB, &gpio);

    /* 可能的 RX 脚：PA10、PB7（浮空输入） */
    gpio.GPIO_Pin  = GPIO_Pin_10;
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin = GPIO_Pin_7;
    GPIO_Init(GPIOB, &gpio);
}

void board_uart_init(void)
{
    GPIO_InitTypeDef  gpio  = {0};
    USART_InitTypeDef usart = {0};

#if BOARD_DEBUG_UART == 2
    /* USART2：PA2 = TX（复用推挽），PA3 = RX（浮空输入），固定映射，无需 remap */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);

    gpio.GPIO_Pin   = GPIO_Pin_2;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin  = GPIO_Pin_3;
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);

    usart.USART_BaudRate            = 115200;
    usart.USART_WordLength          = USART_WordLength_8b;
    usart.USART_StopBits            = USART_StopBits_1;
    usart.USART_Parity              = USART_Parity_No;
    usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    usart.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
    USART_Init(USART2, &usart);
    USART_Cmd(USART2, ENABLE);
#else
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1, ENABLE);

    usart.USART_BaudRate            = 115200;
    usart.USART_WordLength          = USART_WordLength_8b;
    usart.USART_StopBits            = USART_StopBits_1;
    usart.USART_Parity              = USART_Parity_No;
    usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    usart.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
    USART_Init(USART1, &usart);
    USART_Cmd(USART1, ENABLE);

    /*
     * 引脚切换放在 USART 使能之后。
     * 实测这个顺序才稳：先让 USART1 跑起来，再改 AFIO 重映射 + 配 TX/RX 脚。
     */
    board_uart_pins(BOARD_DEBUG_UART_REMAP);
#endif
}

/*
 * 极简格式化输出：不依赖 libc（本工具链没有 newlib/picolibc 的 TLS 初始化，
 * 直接用 printf 会在 errno 上踩空）。支持 %d %i %u %x %X %c %s %% 与
 * 可选标志：'-' 左对齐、'0' 补零、十进制宽度、'l'/'ll' 长度修饰（本机 long=32bit）。
 */

static void uart_putc(char c)
{
    while (USART_GetFlagStatus(DBG_USART, USART_FLAG_TXE) == RESET) {
    }
    USART_SendData(DBG_USART, (uint8_t)c);
}

/* 把 v 转成字符串，返回长度 */
static int utoa(char *out, uint32_t v, uint32_t base, int upper)
{
    static const char lower[] = "0123456789abcdef";
    static const char upperd[] = "0123456789ABCDEF";
    const char       *digits = upper ? upperd : lower;
    char              tmp[12];
    int               n = 0;
    int               i = 0;

    if (v == 0) {
        tmp[n++] = '0';
    }
    while (v) {
        tmp[n++] = digits[v % base];
        v /= base;
    }
    while (n) {
        out[i++] = tmp[--n];
    }
    return i;
}

/* 按宽度输出一个字段；width 为负表示左对齐 */
static void emit_field(const char *s, int len, int width, char fill)
{
    int pad = (width > 0 ? width : -width) - len;

    if (width < 0) {
        for (int i = 0; i < len; i++) uart_putc(s[i]);
        while (pad-- > 0) uart_putc(' ');
    } else {
        while (pad-- > 0) uart_putc(fill);
        for (int i = 0; i < len; i++) uart_putc(s[i]);
    }
}

int board_printf(const char *fmt, ...)
{
    va_list ap;
    int     total = 0;

    va_start(ap, fmt);

    while (*fmt) {
        char    buf[16];
        int     len = 0;
        int     width = 0;
        char    fill = ' ';
        int     left = 0;

        if (*fmt != '%') {
            uart_putc(*fmt++);
            total++;
            continue;
        }
        fmt++;                                  /* skip '%' */

        if (*fmt == '-') { left = 1; fmt++; }
        if (*fmt == '0') { fill = '0'; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }
        if (left) width = -width;

        while (*fmt == 'l') fmt++;              /* long / long long：都是 32bit */

        switch (*fmt) {
            case 'd':
            case 'i': {
                int32_t v = (int32_t)va_arg(ap, int);
                if (v < 0) {
                    buf[len++] = '-';
                    len += utoa(buf + len, (uint32_t)(-(int64_t)v), 10, 0);
                } else {
                    len += utoa(buf, (uint32_t)v, 10, 0);
                }
                break;
            }
            case 'u':
                len = utoa(buf, (uint32_t)va_arg(ap, unsigned int), 10, 0);
                break;
            case 'x':
                len = utoa(buf, (uint32_t)va_arg(ap, unsigned int), 16, 0);
                break;
            case 'X':
                len = utoa(buf, (uint32_t)va_arg(ap, unsigned int), 16, 1);
                break;
            case 'c':
                buf[len++] = (char)va_arg(ap, int);
                break;
            case 's': {
                const char *s = va_arg(ap, const char *);
                int         n = 0;
                if (!s) s = "(null)";
                while (s[n]) n++;
                emit_field(s, n, width, fill);
                total += n;
                fmt++;
                continue;
            }
            case '%':
                buf[len++] = '%';
                break;
            default:
                buf[len++] = '%';
                if (*fmt) buf[len++] = *fmt;
                break;
        }

        emit_field(buf, len, width, fill);
        total += len;
        if (*fmt) fmt++;
    }

    va_end(ap);
    return total;
}

/* ------------------------------------------------------------------- ADC ---- */

void board_adc_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    ADC_InitTypeDef  adc  = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_ADC1, ENABLE);

    /* 144MHz 下 /8 = 18MHz ADC 时钟（手册上限 14MHz，电池监控用最长采样时间补偿） */
    RCC_ADCCLKConfig(RCC_PCLK2_Div8);

    gpio.GPIO_Pin  = GPIO_Pin_0;          /* PA0 = ADC_IN0 */
    gpio.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(GPIOA, &gpio);

    ADC_DeInit(ADC1);
    adc.ADC_Mode               = ADC_Mode_Independent;
    adc.ADC_ScanConvMode       = DISABLE;
    adc.ADC_ContinuousConvMode = DISABLE;
    adc.ADC_ExternalTrigConv   = ADC_ExternalTrigConv_None;
    adc.ADC_DataAlign          = ADC_DataAlign_Right;
    adc.ADC_NbrOfChannel       = 1;
    ADC_Init(ADC1, &adc);
    ADC_Cmd(ADC1, ENABLE);

    ADC_ResetCalibration(ADC1);
    while (ADC_GetResetCalibrationStatus(ADC1)) {
    }
    ADC_StartCalibration(ADC1);
    while (ADC_GetCalibrationStatus(ADC1)) {
    }

    /* 239.5 周期：110K 分压源阻抗偏高，必须用最长采样时间 */
    ADC_RegularChannelConfig(ADC1, ADC_Channel_0, 1, ADC_SampleTime_239Cycles5);
}

uint16_t board_vbat_raw(void)
{
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    while (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET) {
    }
    return ADC_GetConversionValue(ADC1);
}

uint32_t board_vbat_mv(void)
{
    /* Vbat = Vadc * (100+10)/10 = Vadc * 11 ; VDDA 按 3300mV 计 */
    uint32_t raw = board_vbat_raw();
    return (raw * 3300u * BOARD_VBAT_SCALE) / 4095u;
}

/* ------------------------------------------------------------ GPIO 初始化 ---- */

static void board_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_APB2Periph_AFIO, ENABLE);

    /* LED: PB9 推挽输出，默认灭（高电平） */
    gpio.GPIO_Pin   = GPIO_Pin_9;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &gpio);
    GPIO_SetBits(GPIOB, GPIO_Pin_9);

    /* DO1..DO3 = PA5/PA6/PA7, DO4 = PB0，全部推挽输出，上电为低 */
    gpio.GPIO_Pin   = GPIO_Pin_5 | GPIO_Pin_6 | GPIO_Pin_7;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);
    GPIO_ResetBits(GPIOA, GPIO_Pin_5 | GPIO_Pin_6 | GPIO_Pin_7);

    gpio.GPIO_Pin   = GPIO_Pin_0;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &gpio);
    GPIO_ResetBits(GPIOB, GPIO_Pin_0);

    /* PA8 = 485 DE：485 暂不使用，固定拉低让收发器保持禁用 */
    gpio.GPIO_Pin   = GPIO_Pin_8;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);
    GPIO_ResetBits(GPIOA, GPIO_Pin_8);

    /* DI1..DI4 = PB1/PB2/PB10/PB11：外部已经有下拉电阻，这里必须配浮空输入
     *
     * 之前配的是内部上拉（IPU）：内部上拉约 40k，外部下拉 10k，
     * 悬空时引脚其实是 3.3 × 10/(10+40) ≈ 0.66V 的分压点 ——
     * 读出来是 0，但离阈值只差一点，换个大点的下拉（比如 47k）就会飘到 1.6V
     * 落进不定区。外部电阻已经定义电平，内部就别再抢。 */
    gpio.GPIO_Pin  = DI1_PIN | DI2_PIN | DI3_PIN | DI4_PIN;
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOB, &gpio);

    /* 遥控按键 PB12..PB15：上拉输入，按下接地 → 读到 0 */
    gpio.GPIO_Pin  = KEY1_PIN | KEY2_PIN | KEY3_PIN | KEY4_PIN;
    gpio.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOB, &gpio);
}

void board_led(int on)
{
    /* 低电平点亮 */
    if (on) {
        GPIO_ResetBits(GPIOB, GPIO_Pin_9);
    } else {
        GPIO_SetBits(GPIOB, GPIO_Pin_9);
    }
}

uint8_t board_di_read(void)
{
    uint8_t v = 0;

    if (GPIO_ReadInputDataBit(GPIOB, DI1_PIN)) v |= 0x01u;
    if (GPIO_ReadInputDataBit(GPIOB, DI2_PIN)) v |= 0x02u;
    if (GPIO_ReadInputDataBit(GPIOB, DI3_PIN)) v |= 0x04u;
    if (GPIO_ReadInputDataBit(GPIOB, DI4_PIN)) v |= 0x08u;
    return v;
}

void board_do_write(uint8_t mask)
{
    GPIO_WriteBit(DO1_PORT, DO1_PIN, (mask & 0x01u) ? Bit_SET : Bit_RESET);
    GPIO_WriteBit(DO2_PORT, DO2_PIN, (mask & 0x02u) ? Bit_SET : Bit_RESET);
    GPIO_WriteBit(DO3_PORT, DO3_PIN, (mask & 0x04u) ? Bit_SET : Bit_RESET);
    GPIO_WriteBit(DO4_PORT, DO4_PIN, (mask & 0x08u) ? Bit_SET : Bit_RESET);
}

uint8_t board_key_read(void)
{
    uint8_t v = 0;

    if (GPIO_ReadInputDataBit(GPIOB, KEY1_PIN) == 0) v |= 0x01u;
    if (GPIO_ReadInputDataBit(GPIOB, KEY2_PIN) == 0) v |= 0x02u;
    if (GPIO_ReadInputDataBit(GPIOB, KEY3_PIN) == 0) v |= 0x04u;
    if (GPIO_ReadInputDataBit(GPIOB, KEY4_PIN) == 0) v |= 0x08u;
    return v;
}

/* ------------------------------------------------------------------- CAN ---- */

/*
 * 波特率从 PCLK1 现算，别再写死。
 *
 * CH32V203 的 CAN 挂在 APB1 上。位时间取 8 个 tq（1 同步 + 5 + 2，采样点 75%），
 * 于是 prescaler = PCLK1 / (bps × 8)。HSI 8MHz 下 1Mbps 正好 prescaler = 1。
 *
 * 顺带修掉一个老错误：上一版按"APB1 = 72MHz"写死 prescaler 9 / BS1 12 / BS2 3，
 * 那是 16 tq、2µs 的 500k 配置；但本机跑 8MHz，实际只有 55.6kbps。
 * 回环自测发现不了这个问题（内部直连，不看总线时序）。
 */
static uint8_t g_can_remap;
static uint8_t g_can_remap_found;      /* 0 = PA11/PA12（默认）, 1 = PB8/PB9（重映射） */

void board_can_set_remap(int r)
{
    g_can_remap = (uint8_t)(r ? 1 : 0);
}

static void board_can_hw_init_bps(uint8_t mode, uint32_t bps)
{
    GPIO_InitTypeDef     gpio  = {0};
    CAN_InitTypeDef      can   = {0};
    CAN_FilterInitTypeDef filt = {0};
    RCC_ClocksTypeDef    clk   = {0};
    uint32_t             presc;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_AFIO, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_CAN1, ENABLE);

    if (g_can_remap == 0) {
        /* 默认复用：PA11 = CAN1_RX（输入），PA12 = CAN1_TX（复用推挽） */
        AFIO->PCFR1 &= ~AFIO_PCFR1_CAN_REMAP;

        gpio.GPIO_Pin  = GPIO_Pin_11;
        gpio.GPIO_Mode = GPIO_Mode_IPU;
        GPIO_Init(GPIOA, &gpio);

        gpio.GPIO_Pin   = GPIO_Pin_12;
        gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
        gpio.GPIO_Speed = GPIO_Speed_50MHz;
        GPIO_Init(GPIOA, &gpio);
    } else {
        /* 重映射：PB8 = CAN1_RX，PB9 = CAN1_TX（和原 F103 板同一组脚） */
        AFIO->PCFR1 = (AFIO->PCFR1 & ~AFIO_PCFR1_CAN_REMAP) | AFIO_PCFR1_CAN_REMAP_REMAP2;

        gpio.GPIO_Pin  = GPIO_Pin_8;
        gpio.GPIO_Mode = GPIO_Mode_IPU;
        GPIO_Init(GPIOB, &gpio);

        gpio.GPIO_Pin   = GPIO_Pin_9;
        gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
        gpio.GPIO_Speed = GPIO_Speed_50MHz;
        GPIO_Init(GPIOB, &gpio);
    }

    RCC_GetClocksFreq(&clk);
    presc = clk.PCLK1_Frequency / (bps * 8u);
    if (presc < 1u) {
        presc = 1u;
    }

    can.CAN_TTCM   = DISABLE;
    can.CAN_ABOM   = ENABLE;     /* 总线无 ACK 级联到 bus-off 时能自动恢复 */
    can.CAN_AWUM   = DISABLE;
    can.CAN_NART   = ENABLE;    /* 失败不重发：总线上没有对应节点时不会无脑重试 */
    can.CAN_RFLM   = DISABLE;
    can.CAN_TXFP   = DISABLE;
    can.CAN_Mode   = mode;
    can.CAN_SJW    = CAN_SJW_1tq;
    can.CAN_BS1    = CAN_BS1_5tq;
    can.CAN_BS2    = CAN_BS2_2tq;
    can.CAN_Prescaler = (uint16_t)presc;
    CAN_Init(CAN1, &can);

    /* 滤波器 0：接收全部标准帧到 FIFO0（主站要听所有节点的回包） */
    filt.CAN_FilterNumber         = 0;
    filt.CAN_FilterMode           = CAN_FilterMode_IdMask;
    filt.CAN_FilterScale          = CAN_FilterScale_32bit;
    filt.CAN_FilterIdHigh         = 0x0000;
    filt.CAN_FilterIdLow          = 0x0000;
    filt.CAN_FilterMaskIdHigh     = 0x0000;
    filt.CAN_FilterMaskIdLow      = 0x0000;
    filt.CAN_FilterFIFOAssignment = CAN_Filter_FIFO0;
    filt.CAN_FilterActivation     = ENABLE;
    CAN_FilterInit(&filt);
}

int board_can_init(void)
{
    board_can_hw_init_bps(CAN_Mode_Normal, BOARD_CAN_BPS);
    return 0;
}

/*
 * 自动波特率扫描。
 *
 * 原理：CAN 是硬件应答——只要总线上有一个活着的节点，它就会在 ACK 位拉低电平。
 * 于是"发一帧之后有没有 ACK 错误"就成了一个可靠的波特率探针：
 * 速率对了必然被应答（TEC 不动、LEC=0），不对就是 ACK 错误。
 *
 * 只试那些在本机 PCLK1 下能整除出 8 个 tq 的速率，避免自己时序不准又去怪别人。
 * 扫描期间会在总线上丢几帧垃圾，驱动器那边会记几个错，仅此而已。
 */
static const uint32_t s_baud_list[] = { 1000000u, 500000u, 250000u, 125000u, 100000u };

static int can_probe_once(uint32_t bps, uint8_t mode)
{
    uint8_t  probe[8] = { 0x55, 0xAA, 0x00, 0xFF, 0x12, 0x34, 0x56, 0x78 };
    uint32_t esr, tec;

    RCC_APB1PeriphResetCmd(RCC_APB1Periph_CAN1, ENABLE);
    RCC_APB1PeriphResetCmd(RCC_APB1Periph_CAN1, DISABLE);
    board_can_hw_init_bps(mode, bps);

    (void)board_can_send(0x123u, probe, 8);
    board_delay_ms(3);

    esr = CAN1->ERRSR;
    tec = (esr >> 16) & 0xFFu;
    return (((esr & 0x7Fu) == 0u) && (tec == 0u)) ? 1 : 0;
}

uint32_t board_can_autobaud(void)
{
    /* 两对引脚 × 五个速率：先把"接口有没有接对"排除掉，再谈波特率 */
    for (unsigned r = 0; r < 2; r++) {
        board_can_set_remap((int)r);

        for (unsigned i = 0; i < sizeof(s_baud_list) / sizeof(s_baud_list[0]); i++) {
            uint32_t bps = s_baud_list[i];
            int      ok  = can_probe_once(bps, CAN_Mode_Normal);

            board_printf("[can] %s %7lu bps ... %s\r\n",
                         r ? "PB8/PB9 " : "PA11/PA12",
                         (unsigned long)bps, ok ? "ACK" : "no ACK");
            if (ok) {
                g_can_remap_found = (uint8_t)r;
                return bps;
            }
        }
    }
    board_can_set_remap(0);

    board_printf("[can] 五个速率都没有节点应答，回到默认 %lu bps\r\n",
                 (unsigned long)BOARD_CAN_BPS);
    RCC_APB1PeriphResetCmd(RCC_APB1Periph_CAN1, ENABLE);
    RCC_APB1PeriphResetCmd(RCC_APB1Periph_CAN1, DISABLE);
    board_can_hw_init_bps(CAN_Mode_Normal, BOARD_CAN_BPS);
    return 0;
}

/*
 * 非阻塞发送：只等"有空邮箱"，不等发送完成。
 * 上位逻辑是 100Hz 状态机，绝不能在这里阻塞——总线上没有 ACK 的回包会让
 * 等待发送完成超时，一卡就是几十毫秒，整个节拍就乱了。
 */
static uint8_t g_send_full;

int board_can_send(uint16_t id, const uint8_t *data, uint8_t len)
{
    uint32_t mbox;
    uint32_t lo = 0, hi = 0;

    if (CAN1->TSTATR & CAN_TSTATR_TME0) {
        mbox = 0;
    } else if (CAN1->TSTATR & CAN_TSTATR_TME1) {
        mbox = 1;
    } else if (CAN1->TSTATR & CAN_TSTATR_TME2) {
        mbox = 2;
    } else {
        g_send_full = 1;
        return -1;                      /* 三个邮箱都满了 */
    }
    g_send_full = 0;

    if (len > 8u) {
        len = 8u;
    }
    for (uint32_t i = 0; i < 4u; i++) {
        if (i < len) lo |= (uint32_t)data[i] << (8u * i);
        if (i + 4u < len) hi |= (uint32_t)data[i + 4u] << (8u * i);
    }

    CAN1->sTxMailBox[mbox].TXMIR  = ((uint32_t)id & 0x7FFu) << 21;   /* 标准帧 + 数据帧 */
    CAN1->sTxMailBox[mbox].TXMDTR = (uint32_t)len;                   /* DLC */
    CAN1->sTxMailBox[mbox].TXMDLR = lo;
    CAN1->sTxMailBox[mbox].TXMDHR = hi;
    CAN1->sTxMailBox[mbox].TXMIR |= 1u;                              /* TXRQ */
    return 0;
}

/*
 * 取一帧，没有就返回 0。读的是 FIFO0 的寄存器（不走 SPL 的 CAN_Receive，
 * 那个函数在 FIFO 空时会死等）。
 */
int board_can_recv(uint16_t *id, uint8_t *data, uint8_t *dlc)
{
    const CAN_FIFOMailBox_TypeDef *mb;
    uint32_t lo, hi, dl;

    if ((CAN1->RFIFO0 & 0x3u) == 0u) {
        return 0;
    }

    mb = &CAN1->sFIFOMailBox[0];
    lo = mb->RXMDLR;
    hi = mb->RXMDHR;
    dl = mb->RXMDTR & 0xFu;

    *id = (uint16_t)((mb->RXMIR >> 21) & 0x7FFu);
    for (uint32_t i = 0; i < 4u; i++) {
        data[i]     = (uint8_t)(lo >> (8u * i));
        data[i + 4] = (uint8_t)(hi >> (8u * i));
    }
    *dlc = (uint8_t)(dl > 8u ? 8u : dl);

    CAN1->RFIFO0 |= (1u << 5);          /* RFOM0：释放 FIFO0 */
    return 1;
}

/*
 * 回环自测：切到 LoopBack 模式发一帧，确认能在 FIFO0 收到同样的内容，
 * 再切回 Normal 模式。TX/RX 引脚不需要外部收发器即可验证控制器是否工作。
 */
int board_can_self_test(void)
{
    static const uint8_t pat[4] = { 0xA5, 0x5A, 0x3C, 0xC3 };
    int      ret = -3;
    uint32_t i;

    /* 注意：全程不用 CAN_Receive()，SPL 那个函数在 FIFO 空时会死等。 */
#if BOARD_HAS_DEBUG_UART
    board_printf("[can] loopback init ... ");
#endif
    board_can_hw_init_bps(CAN_Mode_LoopBack, BOARD_CAN_BPS);
#if BOARD_HAS_DEBUG_UART
    board_printf("ok\r\n[can] tx ... ");
#endif

    if (board_can_send(0x123, pat, 4) != 0) {
#if BOARD_HAS_DEBUG_UART
        board_printf("fail\r\n");
#endif
        board_can_hw_init_bps(CAN_Mode_Normal, BOARD_CAN_BPS);
        return -1;
    }

    /* 等自己发出去的帧回到 FIFO0，最多 50ms */
    for (i = 0; i < 50; i++) {
        if (CAN_MessagePending(CAN1, CAN_FIFO0) > 0) {
            break;
        }
        board_delay_ms(1);
    }
#if BOARD_HAS_DEBUG_UART
    board_printf("ok, pending=%u ... ", (unsigned)CAN_MessagePending(CAN1, CAN_FIFO0));
#endif

    if (CAN_MessagePending(CAN1, CAN_FIFO0) > 0) {
        const CAN_FIFOMailBox_TypeDef *mb = &CAN1->sFIFOMailBox[0];
        uint32_t stdid = (mb->RXMIR >> 21) & 0x7FFu;
        uint32_t dlc   = mb->RXMDTR & 0x0Fu;

        ret = (stdid == 0x123u && dlc == 4u) ? 0 : -2;
        CAN1->RFIFO0 |= (1u << 5);          /* RFOM0：释放 FIFO0 */
    }

    /*
     * 切回 Normal 前先硬复位 CAN 外设：直接再 CAN_Init() 会卡在等 INAK
     * （SPL 那个等待没有超时），表现为整个固件停在这里不再输出。
     */
#if BOARD_HAS_DEBUG_UART
    board_printf("\r\n[can] reset & normal ... ");
#endif
    RCC_APB1PeriphResetCmd(RCC_APB1Periph_CAN1, ENABLE);
    RCC_APB1PeriphResetCmd(RCC_APB1Periph_CAN1, DISABLE);
    board_can_hw_init_bps(CAN_Mode_Normal, BOARD_CAN_BPS);
#if BOARD_HAS_DEBUG_UART
    board_printf("ok\r\n");
#endif
    return ret;
}

/* ------------------------------------------------------------------ 总入口 ---- */

/*
 * 分两段初始化：先 systick + GPIO + 串口，保证 main 能尽早打印；
 * ADC/CAN 放到 board_init_rest()，这样串口一旦没日志，就能判断问题在串口本身
 * 而不是后面的外设把它卡住。
 */
void board_init_early(void)
{
    board_systick_init();
    board_gpio_init();
    board_uart_init();
}

void board_init_rest(void)
{
    board_adc_init();
    board_can_init();
}

void board_init(void)
{
    board_init_early();
    board_init_rest();
}

/*
 * 探针自检：在 LoopBack 模式下跑一次同样的流程。
 * LoopBack 时控制器自己给自己 ACK，所以必然判为成功。
 * 如果这里都不成功，说明探针本身坏了，不能拿它去判断外部总线。
 */
int board_can_probe_selfcheck(void)
{
    int ok = can_probe_once(BOARD_CAN_BPS, CAN_Mode_LoopBack);

    RCC_APB1PeriphResetCmd(RCC_APB1Periph_CAN1, ENABLE);
    RCC_APB1PeriphResetCmd(RCC_APB1Periph_CAN1, DISABLE);
    board_can_hw_init_bps(CAN_Mode_Normal, BOARD_CAN_BPS);
    return ok;
}

/*
 * 统计发送完成情况。
 *
 * TSTATR 里每个邮箱有四个标志：RQCP（请求完成）、TXOK（发送成功，即拿到了 ACK）、
 * ALST（仲裁丢失）、TERR（发送出错）。这比看 ES 里那个含糊的 LEC 直接得多：
 *   TXOK 在涨 → 总线上确实有节点在 ACK
 *   TERR 在涨 → 帧发出去了但没人应答
 *   两个都不涨 → 帧根本没发出去（卡在邮箱里）
 */
static uint32_t g_tx_ok;
static uint32_t g_tx_err;
static uint32_t g_tx_stuck;

void board_can_collect_tx(void)
{
    uint32_t ts  = CAN1->TSTATR;
    uint32_t clr = 0;

    for (uint32_t i = 0; i < 3u; i++) {
        uint32_t base = 8u * i;

        if (ts & (1u << base)) {
            if (ts & (1u << (base + 1u))) g_tx_ok++;
            if (ts & (1u << (base + 3u))) g_tx_err++;
            clr |= (1u << base);            /* 写 RQCPx=1 清掉整组 */
        }
    }
    if (clr) {
        CAN1->TSTATR = clr;
    }
    if (board_can_tx_full()) {
        g_tx_stuck++;
    }
}

uint32_t board_can_tx_ok(void)    { return g_tx_ok; }
uint32_t board_can_tx_err(void)   { return g_tx_err; }
uint32_t board_can_tx_stuck(void) { return g_tx_stuck; }

void board_can_tx_reset_stats(void)
{
    g_tx_ok = g_tx_err = g_tx_stuck = 0;
    CAN1->TSTATR = 0x00000001u | 0x00000100u | 0x00010000u;
}

int board_can_tx_full(void)
{
    return g_send_full ? 1 : 0;
}

int board_can_pins_found(void)
{
    return g_can_remap_found ? 1 : 0;
}


/* 直接写一个字节（阻塞等 TXE） */
void board_uart_tx_byte(char c)
{
    uart_putc(c);
}

/* 调试串口的 STATR（ORE/NE/FE 都在里面），给测试固件看链路质量 */
uint16_t board_uart_status(void)
{
    return (uint16_t)DBG_USART->STATR;
}

/* ------------------------------------------------------- 串口接收中断 ---- */
/*
 * 轮询收 115200 的数据是不够的：一个字节 87µs，而主循环 1ms 才看一次，
 * 串口接收寄存器只有 1 字节深，中间到达的全部溢出丢掉。
 * 所以这里开 RXNE 中断，把字节丢进环形缓冲，主循环慢慢取。
 */

#define UART_RX_BUF 128

static volatile uint8_t  s_rx_buf[UART_RX_BUF];
static volatile uint8_t  s_rx_head;
static volatile uint8_t  s_rx_tail;
static volatile uint32_t s_rx_lost;

static void uart_rx_push(uint8_t b)
{
    uint8_t next = (uint8_t)((s_rx_head + 1u) % UART_RX_BUF);

    if (next != s_rx_tail) {
        s_rx_buf[s_rx_head] = b;
        s_rx_head = next;
    } else {
        s_rx_lost++;
    }
}

#if BOARD_DEBUG_UART == 2
void USART2_IRQHandler(void) __attribute__((interrupt));
void USART2_IRQHandler(void)
{
    if (USART_GetFlagStatus(USART2, USART_FLAG_RXNE) != RESET) {
        uart_rx_push((uint8_t)(USART_ReceiveData(USART2) & 0xFFu));
    }
}
#else
void USART1_IRQHandler(void) __attribute__((interrupt));
void USART1_IRQHandler(void)
{
    if (USART_GetFlagStatus(USART1, USART_FLAG_RXNE) != RESET) {
        uart_rx_push((uint8_t)(USART_ReceiveData(USART1) & 0xFFu));
    }
}
#endif

void board_uart_rx_irq_enable(void)
{
    USART_ITConfig(DBG_USART, USART_IT_RXNE, ENABLE);
#if BOARD_DEBUG_UART == 2
    NVIC_EnableIRQ(USART2_IRQn);
#else
    NVIC_EnableIRQ(USART1_IRQn);
#endif
    __enable_irq();                     /* 打开全局中断（mstatus.MIE） */
}

uint32_t board_uart_rx_lost(void)
{
    return s_rx_lost;
}

/* 从环形缓冲取一个字节，没有就返回 -1（缓冲由 RXNE 中断填） */
int board_uart_rx_byte(void)
{
    uint8_t b;

    if (s_rx_head == s_rx_tail) {
        return -1;
    }
    b = s_rx_buf[s_rx_tail];
    s_rx_tail = (uint8_t)((s_rx_tail + 1u) % UART_RX_BUF);
    return (int)b;
}

/* 微秒级延时：SysTick 计数时钟是 HCLK/8 = 1MHz，1 个计数正好 1µs */
void board_delay_us(uint32_t us)
{
    if (us == 0u) {
        return;
    }
    SysTick->SR &= ~(1u << 0);
    SysTick->CMP = us * (SystemCoreClock / 8000000u);   /* 计数时钟 = HCLK/8 */
    SysTick->CTLR |= (1u << 4);
    SysTick->CTLR |= (1u << 5) | (1u << 0);
    while ((SysTick->SR & (1u << 0)) == 0) {
    }
    SysTick->CTLR &= ~(1u << 0);
}
