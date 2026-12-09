# 板级引脚定义（CH32V203C6T6 / LQFP48）

口述信息 + 官方数据手册 `CH32V20x_30x 数据手册` 表 3-1（LQFP48 引脚定义）逐条核对后的结果。
"默认复用 / 重映射" 列直接来自手册，用来判断能不能换用途、会不会撞车。

## 引脚清单

| 引脚 | 板上的用途 | 芯片默认复用功能 | 重映射功能 | 建议配置 | 注意 |
|---|---|---|---|---|---|
| PA0 | 电池电压检测（100K / 10K 分压） | ADC_IN0 | — | 模拟输入 `GPIO_Mode_AIN`，ADC1_IN0 | `Vbat = Vadc × 11`，分压后上限 3.3V → 可测到 36.3V；110K 源阻抗偏高，采样时间要用最长档（239.5 cycles）并在分压点加 100nF 到地 |
| PA5 | **IO 输出一** | SPI1_SCK / ADC_IN5 / OPA2_CH1N | USART1_CK | 推挽输出 | 非 5V 耐受（3.3V 域）；以后接 SPI 屏/Flash 会占用它 |
| PA6 | **IO 输出二** | SPI1_MISO / ADC_IN6 / TIM3_CH1 / OPA1_CH1N | TIM1_BKIN | 推挽输出 | 非 5V 耐受 |
| PA7 | **IO 输出三** | SPI1_MOSI / ADC_IN7 / TIM3_CH2 / OPA2_CH1P | TIM1_CH1N | 推挽输出 | 非 5V 耐受 |
| PA8 | 485 收发器 **DE** | USART1_CK / TIM1_CH1 / MCO | — | 推挽输出 | 可用 TIM1_CH1 做硬件翻转 DE（省中断）；5V 耐受 |
| PA9 | 485 **TX** | USART1_TX 默认 / TIM1_CH2 | USART1_RTS | 复用推挽 | ⚠ 与 PB6 同属 USART1，见下方冲突说明 |
| PA10 | 485 **RX** | USART1_RX 默认 / TIM1_CH3 | USART1_CK | 浮空或上拉输入 | ⚠ 同上 |
| PA11 | CAN 收发器 | USART1_CTS / **USBDM** / CAN1_RX / TIM1_CH4 | — | CAN1_RX | ⚠ 同时是 USB FS 的 DM：CAN 与 USB 不能同时用 |
| PA12 | CAN 收发器 | USART1_RTS / **USBDP** / CAN1_TX / TIM1_ETR | — | CAN1_TX | ⚠ 同时是 USB FS 的 DP |
| PB0 | **IO 输出四** | ADC_IN8 / TIM3_CH3 / OPA1_CH1P | UART4_TX / TIM1_CH2N | 推挽输出 | 非 5V 耐受；也是 ADC_IN8 |
| PB1 | **IO 输入一** | ADC_IN9 / TIM3_CH4 / OPA1_OUT1 | UART4_RX | **浮空输入**（板载下拉） | 非 5V 耐受（模拟脚） |
| PB2 | **IO 输入二** | **PB2 / BOOT1** | — | **浮空输入**（板载下拉） | ⚠ 复位时是 BOOT1：BOOT0=1 且 PB2=1 → 从 SRAM 启动，不跑你的程序 |
| PB6 | B-Link 调试串口 **TX** | I2C1_SCL / TIM4_CH1 | **USART1_TX** | 复用推挽（USART1 remap） | ⚠ 与 PA9 撞 USART1 |
| PB7 | B-Link 调试串口 **RX** | I2C1_SDA / TIM4_CH2 | **USART1_RX** | 浮空输入 | ⚠ 与 PA10 撞 USART1 |
| PB9 | **LED（低电平点亮）** | TIM4_CH4 / I2C1_SDA | CAN1_TX | 推挽输出 | 当前已烧固件就是它；若 CAN 改走 PB8/PB9 重映射会撞 LED |
| PB10 | **IO 输入三** | I2C2_SCL / **USART3_TX** / OPA2_CH0N | TIM2_CH3 | **浮空输入**（板载下拉） | 独立于 485 的调试串口最佳备选 |
| PB11 | **IO 输入四** | I2C2_SDA / **USART3_RX** / OPA1_CH0N | TIM2_CH4 | **浮空输入**（板载下拉） | 同上 |
| PB12 | 遥控按键 1 | SPI2_NSS / I2C2_SMBA / USART3_CK / TIM1_BKIN | — | 上拉输入，按键接地 | 5V 耐受；可用 EXTI12 |
| PB13 | 遥控按键 2 | SPI2_SCK / USART3_CTS / TIM1_CH1N | — | 上拉输入 | 同上，EXTI13 |
| PB14 | 遥控按键 3 | SPI2_MISO / TIM1_CH2N / USART3_RTS / OPA2_CH0P | — | 上拉输入 | EXTI14 |
| PB15 | 遥控按键 4 | SPI2_MOSI / TIM1_CH3N / OPA1_CH0P | USART1_TX | 上拉输入 | EXTI15 |

## 遥控器（4 个按钮，PB12–PB15）

遥控器的 4 个按钮分别接 PB12/PB13/PB14/PB15。**实测是空闲低、按下高**
（上电时 PB12–PB15 读回 0x0，按下某键那一位变 1），所以固件不能按"上拉+接地按下"处理。

| 遥控器按键 | 引脚 | 配置 | 读法 | 可用中断 |
|---|---|---|---|---|
| KEY1 | PB12 | 上拉输入 `GPIO_Mode_IPU`（保留，实际由遥控器驱动） | 1 = 按下 | EXTI12 |
| KEY2 | PB13 | 同上 | 1 = 按下 | EXTI13 |
| KEY3 | PB14 | 同上 | 1 = 按下 | EXTI14 |
| KEY4 | PB15 | 同上 | 1 = 按下 | EXTI15 |

- LED 固件在启动时先读一次空闲电平（全 0 → 高有效，全 1 → 低有效），自动适配极性
- `board.c` 里的 `board_key_read()` 仍按"1 = 按下（低电平）"实现，在这块板子上会读反；
  用它的固件（如 `control.c`）要改成直接读引脚或改用极性自适应
- **上电瞬间不要把按键当成一次操作**：先对齐当前电平再取按下沿，否则会像第一版那样误触发"暂停"
- 现有固件用 10ms 轮询 + 30ms 消抖，不依赖 EXTI；需要低功耗时再改 EXTI12..15
- PB12–PB15 全部 5V 耐受，按键线长的话在引脚与 GND 之间并 100nF 消抖
- 这四脚默认复用是 SPI2 / USART3 / TIM1 互补输出，本板都没用，当普通 GPIO 不冲突

## 未使用、但必须留意的脚

| 引脚 | 说明 |
|---|---|
| PA13 / PA14 | `SWDIO` / `SWCLK` —— 调试/下载口，保持空闲，别挂大负载 |
| PA15 / PB3 / PB4 | 默认是 JTAG（JTDI / JTDO / NJTRST）。要当 GPIO 必须先 `GPIO_PinRemapConfig(GPIO_Remap_SWJ_JTAGDisable, ENABLE)` |
| PD0 / PD1 | `OSC_IN` / `OSC_OUT` —— 8MHz 外部晶振占着，**不能当 GPIO**（要当 IO 得 `GPIO_Remap_PD0PD1`，同时放弃晶振） |
| BOOT0 | 自举脚。BOOT0=0 → 用户 Flash；BOOT0=1 + BOOT1(PB2)=0 → 系统区（ISP）；BOOT0=1 + PB2=1 → SRAM |

## 冲突一：PB6/PB7 与 PA9/PA10 都是 USART1 ★ 需要定方案

手册表 3-1 写得很明确：

- PA9 / PA10 = USART1 **默认** TX / RX
- PB6 / PB7 = USART1 **重映射** TX / RX

同一路 USART1，同一时刻只能选一组引脚，所以**"B-Link 串口（PB6/PB7）"和"485（PA9/PA10）"不可能同时收发数据**。另外：芯片自举程序（bootloader）只认 **USART1 默认脚 PA9/PA10** 和 USB，不认重映射后的 PB6/PB7。

可选方案：

| 方案 | 做法 | 代价 |
|---|---|---|
| A | 485 用 USART1（PA9/PA10），调试串口改到 **USART3（PB10/PB11）** | 要把"IO 输入三/四"从 PB10/PB11 挪走 |
| B | 保留现状，软件里 `GPIO_PinRemapConfig` 动态切换（调试时 remap 到 PB6/PB7，通信时切回 PA9/PA10） | 485 通信期间无法调试；切换瞬间要处理收发器状态 |
| C | 485 改用 **UART4**（重映射到 PB0/PB1） | 撞"IO 输出四"和"IO 输入一" |
| D | B-Link 只用于烧录/看日志，硬件上就把 PB6/PB7 当**下载口**，运行时不接 | 运行时没有调试串口输出 |

## 冲突二：PA11/PA12 的 CAN 与 USB

PA11/PA12 在默认复用里**同时**挂着 `USBDM/USBDP` 和 `CAN1_RX/CAN1_TX`。CH32V203C6T6 带 USB FS，
所以只要板上还有 USB 接口并打算用，CAN 就得让路（CAN 可重映射到 PB8/PB9 或 PD0/PD1，但 PB9 是 LED、PD0/PD1 是晶振）。

## 5V 耐受提醒

| 5V 耐受（可直连 5V 逻辑） | 仅 3.3V |
|---|---|
| PA8–PA12、PA15、PB2、PB6–PB15 | PA0、PA1、PA5–PA7、PB0、PB1 |

也就是说 **IO 输出一/二/三（PA5/PA6/PA7）、IO 输出四（PB0）、IO 输入一（PB1）都不是 5V 耐受**，
接 5V 信号需要电平转换或至少串阻+钳位。

## 时钟

外部晶振 **8MHz** 接 `OSC_IN/PD0`、`OSC_OUT/PD1`。PLL 可做到 144MHz 系统时钟；
ADC 时钟（PCLK2 分频）必须 ≤ 14MHz，否则采样不准——做电池检测时这条要核对。

---

## 调试串口排查记录（已解决：PB6 虚焊）

> **结论**：重新加焊芯片后，PB6/PB7 双向收发正常。PB6 = TX、PB7 = RX，与手册一致。
> 下面保留当时的排查过程，供以后参考。

现象：USART1 重映射到 PB6/PB7 后，B-Link 串口桥一个字节也收不到。

已经排除的项（都是板上实测，不是推测）：

| 检查项 | 结果 |
|---|---|
| PB6 → B-Link RX 的连线 | **通**。用纯 GPIO bit-bang 在 PB6 上 9600 发 `'A'`，B-Link 收到成串 `A`；改在 PB7 上发 `'B'`，收不到（符合 PB6=TX、PB7=RX 的接法） |
| `AFIO_PCFR1` 可写性 | 写 `0xC` 读回 `0x4`（bit3 不可写）、写 `0x0` 读回 `0x0` → **bit2 可写**，且能稳定置 1 |
| 重映射值 | `PCFR1[2]=1`、`PCFR2[26]=0` → USART1RM = `01`，按手册 D6 只支持 `00`(PA9/PA10) 与 `01`(PB6/PB7) |
| USART1 寄存器 | `CTLR1=0x2008`（UE+TE）、`BRR=0x34`（8MHz 下 9600）、`STATR=0xC0`（TXE+TC 置位，字节确实发完） |
| PB6 引脚模式 | `GPIOB->CFGLR` 回读 pin6 = `0xB`（CNF=10 / MODE=11，复用推挽 50MHz） |
| PB6 上的 USART1 波形 | **没有**。同一根线同一个字节，GPIO 打得出去、USART1 打不出去 |

也就是说：寄存器层面"该配的都配上了、也确实生效了"，但 USART1 的 TX 信号没有出现在 PB6 上。
两种可能，需要硬件侧确认：

1. **板子 PB6 网络**：是不是串了电阻/缓冲器，或者丝印上的"PB6"实际接到芯片别的脚（比如 PB7）。建议对着原理图核对网络名。
2. **芯片/批次**：不排除这颗 CH32V203C6T6 的 USART1 重映射行为与手册不符。

**当前绕行方案**：485 暂不使用，PA9/PA10 空着，调试串口走 **USART1 默认映射（PA9=TX / PA10=RX）**，
把 `src/inc/board_pins.h` 里的 `BOARD_HAS_DEBUG_UART` 设为 1 即可。

**另一个已验证可用的通道**：PB6 用 GPIO bit-bang 发 9600 8N1 是通的，必要时可作为
"没有串口外设也要打日志" 的兜底方案（`src/board.c` 里 `board_printf` 换成 bit-bang 实现即可）。
