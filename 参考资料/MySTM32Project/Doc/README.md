# WS2812 VibeCode

基于 STM32G431CBU6 的 WS2812B LED 矩阵控制器，支持 USB CDC 虚拟串口控制。

## 项目概述

- **主控芯片**: STM32G431CBU6 (Cortex-M4F @ 170MHz)
- **LED矩阵**: WS2812B 8×4 (32颗，两块4×4模块级联)
- **控制方式**: USB CDC 虚拟串口命令 + 板载按键 (PC13)
- **灯光模式**: 15种动态模式 (含 Gamma 校正与亮度控制)
- **USB驱动**: 采用 ST 官方 STM32 USB Device Library (CDC类)

## 目录结构

```
MySTM32Project/                      # 工程根目录
├── Project/                         # 工程文件目录
│   ├── Listings/                    # 编译列表文件 (.lst, .map)
│   ├── Objects/                     # 编译目标文件 (.o, .d)
│   └── Output/                      # 输出文件目录 (.elf, .hex, .bin)
│
├── Src/                             # 源码文件目录
│   ├── Library/                     # 官方固件库
│   │   ├── BSP/                     # STM32 HAL 库
│   │   │   ├── Inc/                 # HAL 头文件
│   │   │   └── Src/                 # HAL 源文件
│   │   └── CMSIS/                   # CMSIS 核心
│   │       └── Include/
│   │
│   ├── Driver/                      # 硬件驱动
│   │   ├── USB_Drivers/             # USB CDC 协议栈 (官方实现)
│   │   │   ├── usbd_conf.c/h        # USB 设备配置 (PMA/NVIC/MSP)
│   │   │   ├── usb_device.c/h       # USB 设备初始化入口
│   │   │   ├── usbd_desc.c/h        # USB 设备/字符串描述符
│   │   │   ├── usbd_cdc_if.c/h      # CDC 应用接口层
│   │   │   ├── usbd_core.c/h        # USB 设备核心库
│   │   │   ├── usbd_cdc.c/h         # CDC 类实现
│   │   │   ├── usbd_ctlreq.c/h      # USB 标准控制请求
│   │   │   ├── usbd_ioreq.c/h       # USB I/O 请求
│   │   │   ├── usbd_def.h           # USB 设备类型定义
│   │   │   └── usb_cmd.c/h          # 命令解析器
│   │   ├── ws2812.c/h               # WS2812B LED 驱动 (PA7, Gamma校正)
│   │   ├── heartbeat.c/h            # 心跳灯驱动 (PC6, TIM3 PWM)
│   │   └── led_mode.c/h             # 灯光模式引擎 (15种模式)
│   │
│   ├── App/                         # 用户代码
│   │   ├── main.c                   # 主程序
│   │   └── main.h
│   │
│   ├── startup_stm32g431xx.s        # 启动文件
│   └── STM32G431CBUX_FLASH.ld       # 链接脚本
│
├── Script/                          # 脚本文件目录
├── Doc/                             # 说明文档目录
│   ├── README.md                    # 项目说明 (本文件)
│   └── USB_FIX_REPORT.md            # USB 修复报告
├── .eide/                           # EIDE 工程配置
│   └── eide.yml                     # EIDE 配置文件
└── .vscode/                         # VSCode 配置
    ├── c_cpp_properties.json        # C/C++ 包含路径
    └── tasks.json                   # 编译任务
```

## 构建说明

### 前置要求

1. **工具链**: ARM GCC Toolchain (arm-none-eabi-gcc 10.2.1)
2. **IDE**: VSCode + EIDE 插件
3. **调试器**: CMSIS-DAP 或 ST-Link

### 编译步骤

1. 在 VSCode 中打开 `MySTM32Project` 文件夹
2. 按 `Ctrl+Shift+B` 编译
3. 输出文件位于 `Project/Output/`

### 烧录步骤

1. 连接 CMSIS-DAP 调试器
2. 按 `Ctrl+Alt+D` 编译并烧录
3. 或运行任务: `build and flash`

### 构建结果

```
   text    data     bss     dec     hex
  29720     512    9512   39744    9b40
```

- Flash 占用: 29720 字节 (约 29KB / 128KB = 23%)
- RAM 占用: 10024 字节 (约 10KB / 32KB = 31%)

## USB CDC 命令

连接虚拟串口 (任意波特率, 8N1):

```
help                - 显示命令列表
modes               - 列出所有灯光模式
mode <0-14>         - 设置灯光模式 (详见下表)
color <R> <G> <B>   - 设置基础颜色 (0-255)
speed <0-255>       - 设置动画速度 (0=最慢, 255=最快)
brightness <0-255>  - 设置全局亮度 (0=关闭, 255=最亮)
status              - 显示当前状态 (模式/速度/亮度/颜色)
```

### 命令简写

支持单字母简写: `m`=mode, `c`=color, `s`=speed, `b`=brightness, `?`=help

### 灯光模式列表

| 编号 | 名称 | 说明 |
|------|------|------|
| 0 | OFF | 关闭所有 LED |
| 1 | STATIC | 静态纯色显示 |
| 2 | RAINBOW | 彩虹色旋转 (16位色相平滑过渡) |
| 3 | BREATHING | 呼吸灯 (Gamma 校正渐变) |
| 4 | CHASE | 跑马灯 (带渐变拖尾) |
| 5 | SPARKLE | 随机闪烁星光 |
| 6 | SNAKE | 蛇形动画 (平滑移动) |
| 7 | WAVE | 正弦波浪 |
| 8 | FIRE | 火焰效果 (随机闪烁) |
| 9 | AURORA | 极光流动 (多色混合) |
| 10 | MATRIX | 矩阵雨效果 |
| 11 | RIPPLE | 水波涟漪 |
| 12 | CONFETTI | 彩色五彩纸屑 |
| 13 | GRADIENT | 平滑渐变扫描 |
| 14 | COLOR_CYCLE | 全体色相循环 |

## 硬件配置

- **MCU**: STM32G431CBU6 (Cortex-M4F @ 170MHz, HSE 8MHz)
- **LED矩阵**: WS2812B 8×4 (PA7, DWT 周期计数器位打码)
- **USB**: 虚拟串口 (PA11/PA12, HSI48 时钟)
- **心跳灯**: PC6 (TIM3_CH1 硬件 PWM)
- **按键**: PC13 (输入下拉, 循环切换模式)

## USB 驱动实现说明

本项目 USB CDC 驱动**完全采用 ST 官方 STM32 USB Device Library**，来源于 WeAct 官方 `03-ADC_Test` 例程。

### 关键配置

| 配置项 | 值 | 说明 |
|--------|-----|------|
| VID | 0x0483 (1155) | ST 官方 Vendor ID |
| PID | 0x5740 (22336) | CDC 设备 Product ID |
| 产品名称 | "STM32 Virtual ComPort" | 官方驱动识别名称 |
| USB 时钟 | HSI48 (48MHz) | 内部振荡器,无需外部晶振 |
| 中断 | USB_LP_IRQn | 仅低优先级中断 |
| 内存分配 | USBD_static_malloc | 静态数组分配,无需堆 |

### PMA 地址分配

```
0x0000-0x0017: BTABLE (缓冲描述表)
0x0018-0x0057: EP0 OUT (64字节)
0x0058-0x0097: EP0 IN  (64字节)
0x00C0-0x00FF: CDC IN   (EP1, 64字节)
0x0100-0x0107: CDC CMD  (EP2, 8字节)
0x0110-0x014F: CDC OUT  (EP1, 64字节)
```

### 初始化流程

```
1. SystemClock_Config()       → 170MHz + HSI48 使能
2. ws2812_init()              → LED 驱动初始化
3. led_mode_init()            → 灯光模式初始化
4. heartbeat_init()           → 心跳灯初始化
5. MX_USB_Device_Init()       → USB 设备初始化
   ├─ USBD_Init()             → USBD 库初始化 (调用 USBD_LL_Init)
   │   ├─ HAL_PCD_Init()      → PCD 硬件初始化 (GPIO/NVIC/USB_DevInit)
   │   └─ HAL_PCDEx_PMAConfig → PMA 缓冲区配置
   ├─ USBD_RegisterClass()    → 注册 CDC 类
   ├─ USBD_CDC_RegisterInterface() → 注册 CDC 接口回调
   └─ USBD_Start()            → 启动 USB (拉高 D+, 触发枚举)
6. usb_cmd_init()             → 命令解析器初始化
7. HAL_Delay(500)             → 等待 USB 枚举完成
8. 启动彩灯序列               → 红→绿→蓝 (视觉确认系统就绪)
9. 主循环                     → CDC_Process + led_mode_tick + heartbeat_tick
```

## 技术要点

### WS2812B 驱动 (增强版)

- 使用 DWT 周期计数器产生精确时序 (170MHz 下 ±1 周期精度)
- 发送时关中断 (`__disable_irq()`) 防止时序抖动
- **Gamma 校正** (gamma=2.6): 256 字节查找表,补偿人眼非线性亮度感知
- **全局亮度控制**: 0-255 可调,在 `ws2812_show()` 中统一应用
- **颜色混合** (`ws2812_blend`): 两色加权混合,支持 0-255 过渡
- **颜色缩放** (`ws2812_scale`): 线性亮度缩放
- **16位色相 HSV 转 RGB** (`ws2812_hsv_to_rgb_smooth`): 色相范围 0-1535,比传统 0-359 精度高 6 倍,彩虹/极光等渐变效果更丝滑
- 矩阵坐标映射 (蛇形布局)

### Gamma 校正原理

人眼对亮度的感知是非线性的: 低亮度区域的变化比高亮度区域更明显。Gamma 校正通过查找表将线性 PWM 值映射为感知均匀的亮度值:

```
输出 = 输入^2.6 × 255
```

效果: 低亮度区域的亮度变化更细腻,呼吸灯和渐变效果在暗端不会出现"阶梯感"。

### 灯光模式引擎 (15种模式)

- **帧率控制**: 速度参数 0-255 映射到 200ms-20ms 帧间隔
- **呼吸模式独立帧率**: 呼吸模式使用专属快速更新间隔 (11-31ms),周期 3-8 秒可调,确保正弦波平滑无阶梯
- **伪随机数生成器**: 线性同余法 (LCG),用于 Sparkle/Fire/Confetti/Matrix 等随机效果
- **16位色相**: Rainbow/Aurora/Gradient/Color_Cycle 使用 0-1535 色相范围,实现 6 倍精度的平滑色彩过渡
- **颜色混合**: Aurora 模式使用双正弦波混合,产生有机流动感
- **持久状态**: Matrix/Ripple/Snake 模式使用 static 变量维护跨帧状态

### USB CDC 驱动

- **完全官方实现**: 与 WeAct 官方例程代码一致
- **静态内存分配**: 使用 `USBD_static_malloc` (静态数组),避免堆碎片
- **无 CRS 配置**: HSI48 精度足够,无需时钟恢复系统
- **单中断设计**: 仅启用 USB_LP_IRQn,简化中断处理

### 矩阵呼吸灯 (模式 3, 丝滑优化)

- **256 步纯正弦波查找表**: 预计算 gamma 校正正弦值,无运行时近似计算
- **最低亮度 = 80** (经全局 gamma 后 ≈ 21,约 8%): 始终保持微光,彻底消除熄灭过程
- **呼吸专用 gamma = 0.8**: 提升低中亮度区域,等效 gamma = 0.8 × 2.6 = 2.08
- **独立帧率**: 呼吸模式不使用全局 200ms-20ms 帧间隔,而是使用专属的 11-31ms 快速更新
- **呼吸周期可调**: speed=0 → 8 秒, speed=255 → 3 秒 (256 步 × 帧间隔)
- **直接索引**: `breathing_table[phase]` 无除法无近似,每帧 phase +1,无跳跃

#### 呼吸曲线公式

```
val = 80 + (sin(2πt - π/2) + 1)/2)^0.8 × 175
```

其中 `t = phase / 256`,输出范围 80..255,再经全局 gamma_table 映射到最终 PWM 值。

#### 旧实现问题与修复

| 问题 | 旧实现 | 新实现 |
|------|--------|--------|
| 谷底熄灭 | 亮度降至 0,LED 完全熄灭 | 最低亮度 80 (gamma 后 21),始终微光 |
| 曲线不平滑 | 抛物线近似正弦,谷底平坦区域长 | 256 步纯正弦查找表,谷底快速通过 |
| phase 跳跃 | `step = phase/2`,phase+=3,整数除法丢精度 | `phase & 0xFF` 直接索引,每帧 +1 |
| 帧率不足 | 依赖全局 200ms-20ms 帧间隔 | 专属 11-31ms 快速更新 |
| 周期不可控 | 约 18 秒 (太慢) | 3-8 秒可调 |

### 心跳灯 (丝滑呼吸优化)

- TIM3_CH1 硬件 PWM 输出 (PC6)
- **256 步** Gamma 校正正弦波表 (原 100 步,精度提升 2.56 倍)
- **8ms 更新间隔** (原 20ms,刷新率提升 2.5 倍)
- **Gamma 校正** (gamma=2.6): 补偿人眼非线性感知,暗端过渡无阶梯感
- **纯正弦波**: 峰值和谷底导数连续,无拐点
- 占空比范围: 30-1700 (最暗时保持微光,避免突变)
- 呼吸周期: 2048ms (256步 × 8ms)

#### 呼吸曲线公式

```
duty = 30 + ((sin(2πt - π/2) + 1) / 2)^2.6 × 1670
```

其中 `t = step / 256`,输出范围 30..1700。

#### 优化对比

| 参数 | 优化前 | 优化后 | 提升 |
|------|--------|--------|------|
| 步数 | 100 | 256 | 2.56× |
| 更新间隔 | 20ms | 8ms | 2.5× |
| Gamma 校正 | 无 | 2.6 | 暗端丝滑 |
| 波形 | 非对称 | 纯正弦 | 峰谷平滑 |
| 最小占空比 | 85 | 30 | 更大动态范围 |
| 周期 | 2000ms | 2048ms | - |

## 故障排查

### USB 无法识别

1. 检查设备管理器是否显示 "STM32 Virtual ComPort"
2. 确认使用官方 USB 库 (非自实现)
3. 检查 PMA 地址配置是否与官方一致
4. 确认 HSI48 时钟已使能

### LED 不亮

1. 检查 PA7 引脚连接
2. 确认 WS2812B 供电正常 (5V)
3. 用示波器测量 PA7 波形
4. 检查亮度设置 (`brightness` 命令, 0=关闭)

### 编译错误

1. 确认 arm-none-eabi-gcc 版本 >= 9.0
2. 检查 `.eide/eide.yml` 中的 `incList` 配置
3. 确认 `excludeList` 未排除必要文件

## 参考资料

- STM32G4 参考手册: RM0440
- STM32 USB Device Library 文档: UM1734
- WeAct 官方例程: `例程/03-ADC_Test/`
- USB CDC 规范: PSTN120
- WS2812B 数据手册 (800KHz 协议, ±300ns 容差)
- Gamma 校正参考: Adafruit NeoPixel Gamma 库
