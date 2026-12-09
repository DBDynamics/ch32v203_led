/*
 * RS485 总线扫描固件（主站）
 *
 * 目标：找出 485 总线上接了哪几台 fwBeeS_OTA 电机驱动器。
 *
 * 协议来自 codeBeeS/fwBeeS_OTA/Src/rs485.c + qtBeeS_OTA/tuner.cpp：
 *   请求 8 字节： [Func, Index, ID, SubID, Data(4, 小端)]
 *   应答 8 字节： [Func(2/3), Index, ID, SubID, Data(4, 小端)]
 *   Func: 0=读 1=写 2=读应答 3=写应答
 *   扫描方式：往 ID=0..31 各发一帧"读 DeviceIDIndex"，谁能回谁在线。
 *
 * 硬件（改版板）：
 *   PA9  = USART1_TX   → 485 收发器 DI
 *   PA10 = USART1_RX   ← 485 收发器 RO
 *   PA8  = DE          → 收发器 DE/RE，发送时拉高
 *
 * 电机固件里波特率写死 500 kbaud，所以先按 500k 扫；扫不到再退 250k。
 *
 * 编译：make APP=rs485
 * 产物：build/ch32v203_485.bin
 */

#include "board.h"
#include "board_pins.h"

/* ---------------------------------------------------------- 协议常量 ---- */

#define SDO_READ        0
#define SDO_WRITE       1
#define SDO_READ_OK     2
#define SDO_WRITE_OK    3

#define IDX_BOARD_TYPE  0       /* BoardTypeIndex */
#define IDX_DEVICE_ID   1       /* DeviceIDIndex  */
#define IDX_OP_MODE     8       /* OperationModeIndex */

#define NODE_MAX        32      /* 0..31 */
#define REPLY_TIMEOUT_US 3000u  /* 每台等 3ms，32 台最多 100ms */

/* ------------------------------------------------------------ 硬件 ---- */

static uint32_t g_baud = 500000u;

static void rs485_init(uint32_t baud)
{
    GPIO_InitTypeDef  gpio  = {0};
    USART_InitTypeDef usart = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_USART1, ENABLE);

    /* PA9 = TX（复用推挽），PA10 = RX（浮空） */
    gpio.GPIO_Pin   = GPIO_Pin_9;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin  = GPIO_Pin_10;
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);

    /* PA8 = DE，默认拉低（接收态） */
    gpio.GPIO_Pin   = GPIO_Pin_8;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);
    GPIO_ResetBits(GPIOA, GPIO_Pin_8);

    usart.USART_BaudRate            = baud;
    usart.USART_WordLength          = USART_WordLength_8b;
    usart.USART_StopBits            = USART_StopBits_1;
    usart.USART_Parity              = USART_Parity_No;
    usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    usart.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
    USART_Init(USART1, &usart);
    USART_Cmd(USART1, ENABLE);

    g_baud = baud;
}

/* 发一帧，发完等最后一个停止位真正出去再释放总线 */
static void rs485_send(const uint8_t *buf, uint32_t len)
{
    GPIO_SetBits(GPIOA, GPIO_Pin_8);                /* DE = 1，占用总线 */

    for (uint32_t i = 0; i < len; i++) {
        while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET) {
        }
        USART_SendData(USART1, buf[i]);
    }
    while (USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET) {
    }

    GPIO_ResetBits(GPIOA, GPIO_Pin_8);              /* DE = 0，交还总线 */
}

/* 在 timeout 内收满 len 个字节，返回实际收到的个数 */
static int rs485_recv(uint8_t *buf, uint32_t len, uint32_t timeout_us)
{
    uint32_t n = 0;
    uint32_t spent = 0;

    while (n < len && spent < timeout_us) {
        if (USART_GetFlagStatus(USART1, USART_FLAG_RXNE) != RESET) {
            buf[n++] = (uint8_t)USART_ReceiveData(USART1);
        } else {
            board_delay_us(5);
            spent += 5;
        }
    }
    return (int)n;
}

/* 发一帧 SDO 请求，返回 1 = 收到合法应答，0 = 超时/格式错 */
static int sdo_request(uint8_t node, uint8_t index, int32_t data, int32_t *out)
{
    uint8_t req[8];
    uint8_t rep[8];
    uint32_t u = (uint32_t)data;

    req[0] = SDO_READ;
    req[1] = index;
    req[2] = node;
    req[3] = 0;
    req[4] = (uint8_t)(u & 0xFF);
    req[5] = (uint8_t)((u >> 8) & 0xFF);
    req[6] = (uint8_t)((u >> 16) & 0xFF);
    req[7] = (uint8_t)((u >> 24) & 0xFF);

    /* 先清掉接收寄存器里的残留 */
    while (USART_GetFlagStatus(USART1, USART_FLAG_RXNE) != RESET) {
        (void)USART_ReceiveData(USART1);
    }

    rs485_send(req, 8);

    if (rs485_recv(rep, 8, REPLY_TIMEOUT_US) != 8) {
        return 0;
    }

    /* 应答必须是 读应答，且 ID 对得上 */
    if ((rep[0] != SDO_READ_OK && rep[0] != SDO_WRITE_OK) || rep[2] != node) {
        return 0;
    }

    *out = (int32_t)((uint32_t)rep[4] | ((uint32_t)rep[5] << 8) |
                     ((uint32_t)rep[6] << 16) | ((uint32_t)rep[7] << 24));
    return 1;
}

/* 返回扫到的节点数 */
static int scan_bus(void)
{
    int found = 0;

    board_printf("  扫描 %lu baud ...\r\n", (unsigned long)g_baud);

    for (uint8_t id = 0; id < NODE_MAX; id++) {
        int32_t v = 0;

        if (sdo_request(id, IDX_DEVICE_ID, 0, &v)) {
            int32_t board = 0;
            int32_t mode  = 0;

            (void)sdo_request(id, IDX_BOARD_TYPE, 0, &board);
            (void)sdo_request(id, IDX_OP_MODE, 0, &mode);

            board_printf("  [在线] 节点 %-2u  DeviceID=%-3ld BoardType=%-3ld 模式=%ld\r\n",
                         (unsigned)id, (long)v, (long)board, (long)mode);
            found++;
        }
    }

    board_printf("  -> %d 台在线\r\n", found);
    return found;
}

int main(void)
{
    board_init_early();

    board_printf("\r\n\r\n=== RS485 总线扫描 ===\r\n");
    board_printf("SYSCLK : %lu Hz (HSE %s)\r\n",
                 (unsigned long)g_clk_hz, g_hse_ok ? "锁定 PLL×18" : "未起振，留在 HSI");
    board_printf("PCLK1  : %lu Hz  PCLK2 : %lu Hz\r\n",
                 (unsigned long)(g_clk_hz / 2u), (unsigned long)g_clk_hz);
    board_printf("PA9=TX PA10=RX PA8=DE\r\n");
    board_printf("协议: 8 字节 SDO, 读 DeviceID(索引 1)\r\n");
    board_printf("--- start ---\r\n");

    for (;;) {
        int n;

        /* 先 500k（电机固件写死的速率），扫不到再退 250k */
        rs485_init(500000u);
        n = scan_bus();

        if (n == 0) {
            rs485_init(250000u);
            n = scan_bus();
        }

        if (n > 0) {
            board_printf("=== 结果：%d 台在线 ===\r\n", n);
        } else {
            board_printf("=== 结果：两种速率都没有应答 ===\r\n");
            board_printf("检查：DE 极性 / A-B 接反 / 终端电阻 / 电机是否上电\r\n");
        }
        board_printf("  SYSCLK=%lu Hz (HSE %s)\r\n\r\n",
                     (unsigned long)g_clk_hz, g_hse_ok ? "PLL×18 OK" : "未起振");
        board_delay_ms(3000);          /* 每 3 秒重扫一次，电机上电/掉电都能跟上 */
    }
}
