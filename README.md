# CO2 Sensor Display（首版：传感器读数与显示）

STM32F103C8T6 + STM32F1 HAL 的首版固件：读取 **SCD40 的 CO₂、温度和湿度**，读取 **TEMT6000 的 ADC 原始值/电压/相对百分比**，并把四行英文读数显示在 **SSD1315 128×64 OLED** 上。

![电脑生成的显示布局预览](docs/display_preview.png)

> 上图是按驱动中同一套 5×7 字库渲染的**电脑预览**，示例数值为 612 ppm、26.1 °C、48.2 %RH、ADC 1207；不是实物屏幕照片。

## 1. 首版范围与已实现功能

| 项目 | 本版实现 |
|---|---|
| 主控 | STM32F103C8T6 最小系统板，外部 8 MHz 晶振，HSE×9 = 72 MHz |
| 屏幕 | SSD1315 128×64，I²C2：PB10=SCL、PB11=SDA，400 kHz，自动探测 0x3C/0x3D |
| CO₂/温湿度 | SCD40，I²C1：PB6=SCL、PB7=SDA，100 kHz，7 位地址 0x62 |
| 光照 | TEMT6000 OUT → PA0/ADC1_IN0，12 位 ADC，239.5 周期采样，16 次平均 |
| 显示 | CO₂、温度、湿度、ADC 原始值/电压/相对百分比四行；测试中或异常时显示英文状态 |
| 刷新 | 光照约 4 Hz；SCD40 采用 5 秒周期测量，新数据就绪后刷新 |
| 健壮性 | SCD40 数据就绪查询、CRC-8 校验、超时/错误自动重试；OLED 掉线自动重连 |

**本版不包含**：DHT11、按键、风扇/继电器、SG90 舵机、ESP8266、阈值报警、数据记录。温度直接采用 SCD40 输出，没有做温升偏移修正；光照没有标定为 lux。这些可以在首版读数确认后再加。

## 2. 硬件接线

按当前 `SCH_Schematic1_2026-12-18.pdf` 和已确认的引脚方案接线；三个模块全部使用 **3.3 V**，并与 STM32 核心板共地。

| 模块 | 模块引脚 | STM32F103C8T6 引脚 | 说明 |
|---|---|---|---|
| OLED | VCC / VDD | 3.3V | 不要接 5 V，保证 I²C 电平为 3.3 V |
| OLED | GND | GND | 共地 |
| OLED | SCL（模块上可能标 SCK） | PB10 | I²C2_SCL |
| OLED | SDA | PB11 | I²C2_SDA |
| SCD40 | VDD | 3.3V | 模块丝印以实物为准 |
| SCD40 | GND | GND | 共地 |
| SCD40 | SCL | PB6 | I²C1_SCL |
| SCD40 | SDA | PB7 | I²C1_SDA |
| TEMT6000 | VCC | 3.3V | 不要用 5 V 供电；PA0 不是 5 V 耐压的 ADC 输入 |
| TEMT6000 | GND | GND | 共地 |
| TEMT6000 | OUT（模块上可能标 S） | PA0 | ADC1_IN0 |

下载调试口保留 SWD：PA13=SWDIO、PA14=SWCLK。连接 ST-Link 时请使用一种供电来源，避免同时从 USB 和 ST-Link 向 3.3 V 母线反灌。

接线注意：

- 先断电接线并检查 3.3 V 对地没有短路，再上电。
- 杜邦线尽量短，I²C 的 SCL/SDA 不要接反；模块必须和核心板共地。
- 照片中的 OLED、SCD40 成品模块通常自带 I²C 上拉。若实际模块没有上拉，请给各自的 SCL、SDA 各加约 4.7 kΩ 上拉到 3.3 V；不要重复并接过多上拉。
- 核心板需要使用外部 8 MHz 晶振（常见蓝色 STM32F103C8T6 最小系统板即为 8 MHz）。如果换用其他晶振频率的板子，需要修改 CubeMX 的时钟配置，否则系统频率和 I²C/ADC 时序会不对。

## 3. 显示内容与读数含义

正常读数示例：

```text
CO2: 612 ppm
T: 26.1 C
RH: 48.2 %
ADC:1207  973mV  29%
```

- **CO₂**：SCD40 的周期测量结果，单位 ppm，每 5 秒更新一次。
- **T**：SCD40 自带温度，单位 °C，显示到 0.1 °C。未做温度偏移；模块自热和安装位置会影响读数。
- **RH**：SCD40 自带相对湿度，单位 %RH，显示到 0.1 %。
- **ADC 原始值**：PA0 的 12 位 ADC 值，经 16 次平均后范围 0～4095。
- **mV**：按标称 3.3 V 参考电压换算，`mV = ADC × 3300 / 4095`，只有几 mV 的量化分辨率，且受核心板实际 3.3 V 供电影响。
- **%**：ADC 满量程百分比，`% = ADC × 100 / 4095`。**它不是标定过的亮度或照度，不是 lux**；强光下可能到 100%，遮挡后接近 0%。

SCD40 换算采用数据手册公式（代码中用整数定点数实现，只保留一位小数）：

```text
T(°C)  = -45 + 175 × raw_temperature / 65536
RH(%)  = 100 × raw_humidity / 65536
```

### 启动与异常提示

| 屏上文字 | 含义 | 程序行为 |
|---|---|---|
| `SCD40: starting` | 正在启动周期测量，等待第一笔数据 | 通常约 5 秒后出现 CO₂/T/RH；最长等待 15 秒 |
| `SCD40: not found` | 0x62 地址没有应答，尚未检测到 SCD40 | 每 2 秒重新探测，可热插拔恢复 |
| `SCD40: retrying` | 已检测到 SCD40，但读取/CRC/超时失败后正在重新启动测量 | 自动重试；连续错误 3 次或 15 秒无新数据触发 |
| `ADC: init error` | ADC 自校准失败 | 检查 ADC1/PA0 配置或硬件 |
| `ADC: read error` | 某次 ADC 转换失败 | 下一个 250 ms 周期继续尝试 |
| 屏幕无任何显示 | OLED 未应答或 I²C 写入失败 | 每 2 秒重试初始化及重刷 |

SCD40 一次测量固定约 5 秒更新；TEMT6000 采样和屏幕内容检查每 250 ms 执行一次，非阻塞状态机不会因为 SCD40 的 30 ms/500 ms 等待而卡住光照刷新。

## 4. 工程结构

工程位于 `1.Daima/CO2_Sensor_Display/`，用 VSCode 打开 `CO2_Sensor_Display.code-workspace`。

| 路径 | 作用 |
|---|---|
| `CO2_Sensor_Display.ioc` | CubeMX 配置：72 MHz、SWD、I²C1/I²C2、ADC1_IN0 |
| `.eide/eide.json` | EIDE 工程/Release 目标，GCC，源文件目录与包含路径 |
| `Src/`、`Inc/` | CubeMX 生成的 HAL 初始化、时钟、中断、启动支撑代码 |
| `App/Src/app.c` | 应用状态机、250 ms 调度、四行文本排版与异常恢复 |
| `App/Src/scd40.c` | SCD40 命令、CRC-8、数据就绪、测量读取和定点换算 |
| `App/Src/ssd1315.c` | SSD1315/SSD1306 兼容初始化、0x3C/0x3D 探测、1024 字节帧缓存、5×7 字库 |
| `App/Src/temt6000.c` | ADC 校准、16 次采样平均、mV/% 换算 |
| `Src/main.c` | 仅在 CubeMX 的 USER CODE 区调用 `App_Init()` 与 `App_Loop()` |
| `build/Release/` | 已生成的 ELF、HEX、BIN、MAP 和构建日志 |
| `docs/display_preview.png` | 电脑生成的界面布局预览 |
| `VERIFICATION.md` | 本版实际做过的编译、静态检查与限制说明 |

驱动都使用普通 C99/C11 写法，没有 GCC 专属内联汇编；CubeMX 生成的 HAL、CMSIS 来自 **STM32Cube FW_F1 V1.8.7**。

## 5. 编译、烧录与验证

本版已在本机用 **EIDE 3.27.2 的 unify_builder + arm-none-eabi-gcc 10.3.1** 完成全量重建，得到 0 错误、0 警告；详细数据见 [VERIFICATION.md](VERIFICATION.md)。

### 在 EIDE 中编译

1. 安装/启用 VSCode 的 **EIDE (`cl.eide`)** 扩展，用 VSCode 打开 `CO2_Sensor_Display.code-workspace`。
2. 目标选 **Release**，工具链为 **GCC**。若 EIDE 没有自动找到编译器，在 EIDE 设置中将 ARM GCC 安装目录指向本机包含 `arm-none-eabi-gcc.exe` 的目录（本机可用的已验证版本为 `C:\Users\18738\.eide\tools\gcc_arm_v10`，即 10.3.1）。
3. 点击 EIDE 的 Build/Rebuild，或使用 `.vscode/tasks.json` 的 `EIDE: rebuild` 任务。产物在 `build/Release/`。

根目录下的 `Makefile` 也已同步加入 `App/Src` 和 `App/Inc`，作为命令行备选构建方式。

### 烧录

使用 ST-Link 和 STM32 ST-LINK Utility / STM32CubeProgrammer，选择 `build/Release/CO2_Sensor_Display.hex`，烧录地址为 `0x08000000`；也可以用 `.bin` 从同一地址烧录。核心板 BOOT0 保持低电平（从主 Flash 启动），烧录后复位。EIDE 里的 OpenOCD/ST-Link 上传配置仅作预留，未在上传链路上实测；优先使用你现有的 ST-LINK Utility 即可。

### 首次上电怎么确认

1. 只接核心板 + OLED，确认能亮并出现初始化文字；如果黑屏先只检查这一路。
2. 接入 SCD40，等约 5 秒，确认第一行从 `SCD40: starting` 变成例如 `CO2: 6xx ppm`，同时第二/三行出现 T、RH。不要直接对着传感器呼气（会带来水汽/灰尘和温湿度扰动）。
3. 接入 TEMT6000，用手遮住传感器，最后一行原始值/电压/%应下降；用手机手电筒照近一些应上升。到 4095 时表示该量程已饱和，不是故障。
4. 若显示 `not found`/`retrying`，检查 3.3 V、GND、PB6/PB7 是否交叉接反、模块上拉以及线长；修正后不用重新烧录，程序约 2 秒会自动重新探测。OLED 同理会自动重试 0x3C/0x3D。

当前**没有连接实物板卡做在环验证**：编译、静态检查、协议向量和电脑布局预览已通过，但实际传感器/屏幕的读数与接线仍需你上电确认。

## 6. CubeMX 重新生成时的注意点

- 直接使用随附工程即可，不需要先在 CubeMX 中重新 Generate Code。
- 应用代码全部在 `App/`，并通过 USER CODE 区接入 `Src/main.c`，重新生成不会覆盖应用源码。
- CubeMX 6.16.1 生成的链接脚本带有 GCC 11+ 才支持的 `(READONLY)` 语法；本工程的 `STM32F103XX_FLASH.ld` 已删掉这 5 处，以适配 EIDE 的 GCC 10.3.1。若用 CubeMX 重新生成后改用 GCC 10，请再删除 `(READONLY)`；使用 GCC 11+ 则不需要删。
- 重新生成后，CubeMX 会重写根目录 `Makefile`，可能丢掉手工追加的 `App/Src`；EIDE 工程仍按 `.eide/eide.json` 构建，不受影响。如果继续用 Makefile，需要把 `App/Src/*.c` 和 `-IApp/Inc` 加回去。
- 改引脚或外设参数时，优先在 CubeMX 的 `.ioc` 中改并重新生成；仅改 `Src/i2c.c`/`Src/adc.c` 会在下次 CubeMX 生成时丢失。
