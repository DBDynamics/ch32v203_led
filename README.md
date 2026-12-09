# ch32v203_led

CH32V203C6T6 开发板固件集合。一块板子、一套板级驱动，用 `APP=` 切出五个独立固件。

| 固件 | 编译 | 产物 | 大小 | 作用 |
|---|---|---|---|---|
| 转轮主控 | `make` | `ch32v203_led.bin` | 11 K | 转轮状态机 + CAN 主站 |
| IO 联动 | `make APP=simple` | `ch32v203_io.bin` | 4.9 K | DI1 → DO1/DO2/DO3 |
| 485 扫描 | `make APP=rs485` | `ch32v203_485.bin` | 5.4 K | 扫 RS485 总线上的电机 |
| 串口自测 | `make APP=uart2` | `ch32v203_uart2.bin` | 4.2 K | USART2 收发回显 |
| DO3 单测 | `make APP=do3` | `ch32v203_do3.bin` | 4.4 K | 单次 3 秒脉冲 |

## 硬件

```
MCU    CH32V203C6T6   RV32IMAC，32K Flash / 10K SRAM，LQFP48
时钟    HSE 8MHz ×18 = 144MHz
        AHB /1 = 144MHz   APB2 /1 = 144MHz   APB1 /2 = 72MHz
调试口  USART2  PA2 = TX / PA3 = RX，115200 8N1（接 B-Link）
485    USART1  PA9 = TX / PA10 = RX / PA8 = DE，500 kbaud
CAN    CAN1    PA11 = RX / PA12 = TX，1 Mbps
输入   DI1..DI4 = PB1 / PB2 / PB10 / PB11（板载下拉，高有效）
输出   DO1..DO4 = PA5 / PA6 / PA7 / PB0
按键   KEY1..KEY4 = PB12..PB15（内部上拉，按下为低）
电池   PA0 = ADC_IN0，100K/10K 分压，Vbat = Vadc × 11
```

引脚复用冲突、5V 耐受等细节见 [hardware/PINMAP.md](hardware/PINMAP.md)。

## 构建与烧录

```bash
apt install gcc-riscv64-unknown-elf binutils-riscv64-unknown-elf
make APP=simple          # 或 control / rs485 / uart2 / do3
```

产物在 `build/`，烧 `ch32v203_*.bin`，写入起点 `0x00000000`。

> ⚠ 烧录工具偶尔会把芯片识别成 `STM32F103 · 512KB`，那个 profile 写进去的镜像**不运行**。
> 必须看到 `CH32V203 · 32KB` 才是对的，看到 STM32 就重烧一次。
>
> ⚠ 不要在目标板运行中重烧：擦写期间 CPU 还在同一片 flash 取指，必然崩，断了电才恢复。

## 各固件说明

### 转轮主控（`make`）

从 STM32F103 工程移植的转轮控制：上电双重回零 → 离开回零位 → 再回零 → 回 0 位，
之后每按一次按钮按随机页数前进。

- 类 CANopen SDO：发送 ID = `0x580 + 节点`，帧为 `[index(2) | subindex(2) | value(4)]`
- `index 1` = 运行模式（写 40 = 回零），`index 49` = 目标位置
- 每按键一次目标 += N×10000 脉冲（10 叶片，一圈 100000）
- 可调：`APP_NODE_MASK`（总线上有几台）、`APP_RANDOM_MODE/MIN/MAX`、`APP_HAS_UPS`

### IO 联动（`make APP=simple`）

| 输出 | 触发 | 时长 |
|---|---|---|
| DO1 (PA5) | DI1 电平反相 | 持续（1 秒采样） |
| DO2 (PA6) | DI1 下降沿 | 2 分钟，可重触发 |
| DO3 (PA7) | 内部定时 | 每 4 小时一次，每次 3 秒 |

参数都在 `src/simple.c` 顶部。

### 485 扫描（`make APP=rs485`）

按 8 字节 SDO 协议往节点 0..31 各发一帧"读 DeviceID"，在线设备会应答。
电机固件固定 500 kbaud，扫不到会退到 250 kbaud 再试一遍。每 3 秒重扫。

### 自测固件

- `uart2`：每 500 ms 打心跳，收到的字节原样回显
- `do3`：上电 20 秒后 DO3 输出 3 秒（LED 同步，用来核对时序）

## 板级层（`src/board.c`）

五个固件共用，值得留意的几处：

- **调试串口可切换**：`BOARD_DEBUG_UART` = 2（USART2 PA2/PA3，当前）或 1（USART1）
- **串口接收走中断**：115200 一个字节 87 µs，1 ms 轮询必然丢数据，所以 RXNE 中断 + 128 字节环形缓冲
- **CAN 波特率现算**：`prescaler = PCLK1 / (bps × 8)`，主频一变自动跟着对
- **延时**：SysTick 计数时钟是 HCLK/8，`delay_ms` / `delay_us` 都按 `SystemCoreClock` 换算

## 时钟

`src/clocks.c`：HSE 起振 → PLL ×18 → 144 MHz。

三道超时保护，任何一道失败都自动退回 HSI 8 MHz 继续跑，**绝不死等**：
HSE 起振超时、PLL 锁定超时、切换后回读 `SWS` 确认。

## 灯效（`src/fx.c` + `src/pwm.c`，当前未编入）

四路 8 位软件 PWM（TIM2 @ 122 Hz 刷新）+ gamma 校正 + 余晖滤波，
跑一段约 3 分半、八个场景的灯光演出。预览图在 [docs/preview/](docs/preview/)，
`make preview` 可以在 PC 上把 `fx.c` 渲染成亮度时间图，不用烧板子。

## 踩过的坑

1. **`mstatus` 少了 bit7 → 全局中断永久关闭**
   启动代码 `mstatus = 0x1800` 只设了 MPP，`mret` 会把 MIE 设成 **MPIE**，
   而 MPIE 是 0。表现：定时器在计数、`PFIC->ISR` 里中断一直 pending、`IENR` 也设了，
   但 handler 一次都进不去；固件其它部分全部正常。正确值是 `0x1880`。

2. **CH32 的 CAN `ERRSR` 和 STM32 布局不同**
   `TEC[23:16]`、`REC[31:24]`、`LEC[6:4]`。按 STM32 的 `[7:0]/[15:8]` 读，永远读到垃圾。

3. **CAN 波特率从来没算对**
   老配置按 "APB1 = 72MHz" 写死 prescaler，实际跑 8MHz 时只有 55 kbps。
   回环自测发现不了（内部直连不看时序），一上真总线就是 ACK 错误。

4. **串口轮询收数据会丢**
   1 ms 轮询 + 1 字节深的接收寄存器，115200 下 19 字节只收到 3 个。改中断 + 环形缓冲。

5. **自写格式化器里 `%s` 爆栈**
   Makefile 一旦漏掉 `-ffreestanding`，GCC 会把 `while (s[n]) n++;` 优化成 `strlen()`，
   而 `strlen` 正是自己实现的 → 无限递归。`-ffreestanding -fno-builtin` 必须留着。

6. **HSE 起振失败会静默**
   原厂商代码用无超时的 `while(!(CTLR & HSERDY))`，晶振没起就永远进不去 `main`。

7. **自己加的回零看门狗会打断回零**
   每 10 秒重发一次 HOMING，如果驱动器回零本来就超过 10 秒，会被反复打断、永远回不完。

8. **长周期的下一次时间要从"计划时间"累加**
   `下次 = 关断时刻 + 周期` 会让每轮多拖一个脉冲宽度，一天累计偏差好几秒。

9. **烧录工具认错芯片时不报错**
   进度条照样 100%、显示"烧录成功"，但芯片根本没跑起来。只认 `CH32V203 · 32KB`。

## 目录

```
├── Makefile              五种固件切换（APP=...）
├── src/
│   ├── board.c/.h        板级：GPIO / USART / ADC / CAN / SysTick
│   ├── clocks.c          HSE→PLL 144MHz，带超时回退
│   ├── main.c            转轮主控
│   ├── control.c         F103 控制逻辑移植（状态机 + SDO 主站）
│   ├── simple.c          IO 联动
│   ├── rs485_test.c      485 总线扫描
│   ├── uart2_test.c      串口自测
│   ├── do3_test.c        DO3 单次测试
│   ├── fx.c / fx_tables.c 灯光引擎与查表
│   ├── pwm.c             TIM2 + 4 路软件 PWM
│   ├── startup_ch32v203.S 复位向量 + 向量表
│   └── inc/              头文件
├── sdk/                  WCH SPL 驱动源码
├── ld/ch32v203c6.ld      32K Flash / 10K RAM
├── hardware/PINMAP.md    引脚表与复用冲突
├── tools/                PC 端工具（灯效查表生成、预览渲染）
└── docs/preview/         灯效预览图
```
