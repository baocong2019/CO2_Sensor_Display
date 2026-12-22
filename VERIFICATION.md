# 构建与验证记录

记录时间：2026-12-21（Asia/Hong_Kong）

## 1. 工具与来源

| 项目 | 实际使用 |
|---|---|
| MCU 配置 | STM32CubeMX 6.16.1，STM32F103C8Tx / STM32F103C8T6 |
| HAL/CMSIS | STM32Cube FW_F1 V1.8.7，随工程保存在 `Drivers/` |
| IDE/构建器 | VSCode EIDE 3.27.2，`unify_builder` 3.11.1，目标 `Release` |
| 编译器 | EIDE 自带 GNU Arm Embedded Toolchain 10.3.1（2021.10） |
| 静态检查 | EIDE 自带 cppcheck，`--enable=warning,performance,portability --std=c11`，仅 `App/Src` |
| Keil 兼容性抽查 | Keil ARMCC 5：对 `App/Src` 四个新增 `.c` 文件单独编译为目标文件，全部成功 |

## 2. 配置核对

- HSE 外部晶振 8 MHz，PLL×9，SYSCLK/HCLK 72 MHz；APB1 36 MHz、APB2 72 MHz。
- ADC 时钟 = PCLK2 / 6 = 12 MHz（未超过 STM32F103 的 14 MHz 上限）；ADC1_IN0 单次软件触发、右对齐、采样时间 239.5 周期。
- I²C1（PB6/PB7）= 100 kHz，7 位地址 0x62，用于 SCD40；I²C2（PB10/PB11）= 400 kHz，用于 OLED。
- SYS = Serial Wire；生成的 MSP 为 `__HAL_AFIO_REMAP_SWJ_NOJTAG()`，保留 SWDIO/SWCLK、仅关闭 JTAG。
- `_Min_Stack_Size` = 0x800（2 KiB）；向量表首项 `_estack = 0x20005000`，对应 20 KiB RAM 顶端。

以上项目均从最终生成的 `Src/main.c`、`Src/i2c.c`、`Src/adc.c`、`Src/stm32f1xx_hal_msp.c`、ELF 符号表/向量表以及 `.ioc` 重新读取确认。

## 3. 构建结果

使用 `.eide/eide.json` 对应的配置生成 `build/Release/builder.params`，再以 EIDE 的 `unify_builder` 全量重建：

```text
27 C files + 1 ASM file
App/Src/{app,scd40,ssd1315,temt6000}.c
Src/{main,adc,gpio,i2c,stm32f1xx_it,stm32f1xx_hal_msp,syscalls,sysmem,system_stm32f1xx}.c
14 个需要的 STM32F1 HAL 源文件 + startup_stm32f103xb.s
build successfully
```

EIDE/GCC 10.3.1 摘要：

```text
Memory region   Used Size   Region Size   %age Used
RAM:            4144 B      20 KB         20.23%
FLASH:          13556 B     64 KB         20.68%
exit code: 0
编译器日志中的 warning/error 行数：0
```

`build/Release/` 中保留：

- `CO2_Sensor_Display.elf`：带调试信息的 ELF（可配合 GDB/调试器）。
- `CO2_Sensor_Display.hex`：ST-LINK Utility / STM32CubeProgrammer 烧录用。
- `CO2_Sensor_Display.bin`：从 0x08000000 烧录用。
- `CO2_Sensor_Display.map`：链接映射。
- `eide_build.log`、`compiler.log`、`builder.params`、`compile_commands.json`：构建记录/索引。

根目录的 CubeMX `Makefile` 也追加了 App 源文件和包含路径，用同一 GCC 10.3.1 构建一次成功（`-Og`）；该备用产物的临时目录在交付前清理，不替代上面的 EIDE Release 产物。

## 4. 代码与协议检查

- EIDE/GCC 的编译日志中没有错误或警告。
- cppcheck（仅应用层 4 个 `.c`，指定 STM32 头文件搜索路径）退出码 0，没有报告 warning/performance/portability 级问题。
- 新增的 `App/Src/*.c` 已用 Keil ARMCC 5 的 `--c99 --cpu=Cortex-M3 --thumb` 单独编译为 `.o`，全部成功。该检查**不是** Keil 工程导出或完整链接验证；尚未在 Keil 中导出/烧录。
- 5×7 字库核对为 95 个 ASCII 字形（0x20～0x7E）、每个 5 列；电脑预览由驱动中的同一字库直接渲染生成，所有实际显示字符串均不超过每行 21 个字符、行高 8 像素。
- Sensirion CRC-8 已知向量：输入 `BE EF`，结果 `92`，与驱动算法一致。换算边界核对：raw temp=0 → -45.0 °C，0x8000 → 42.5 °C，0xFFFF → 130.0 °C；raw RH=0 → 0.0 %，0x8000 → 50.0 %，0xFFFF → 100.0 %。
- 显示调度中 SCD40 和 TEMT6000 的等待使用 `HAL_GetTick()` 截止时间，不阻塞主循环。

## 5. 未验证 / 使用限制

- **未连接真实 STM32 板、OLED、SCD40、TEMT6000 进行硬件在环测试。** 因此不能把“编译通过”当作“读数一定正确”；首次上电需按 README 的验收步骤核对实际读数。
- OLED 驱动按用户确认的 SSD1315 采用与 SSD1306 兼容的 128×64 初始化序列，自动探测 0x3C/0x3D；不同厂家的模块若初始化/对比度有差异，可能需要按实物微调。
- 温度/湿度来自 SCD40，不是独立校准仪表；未做自热偏移。光照只给 ADC/电压/满量程百分比，不是 lux，不能直接拿 % 当作标准照度值。
- 未实现风扇、继电器、舵机、按键、ESP8266、DHT11 等功能。
