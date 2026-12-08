# My_e-ink_ScreenOne — STM32G4

> 本目录为 STM32G431CBU6 版本工程。共用工具与文档位于仓库根目录的 `../Tools/`
> 与 `../Doc/`；以下命令默认在本目录（`STM32G4_Branch/`）执行。

汉朔 2.13 英寸墨水屏价签驱动，运行在 STM32G431CBU6 上。
通过 USB 虚拟串口接收文字、图像和时钟指令，支持**秒级局部刷新**。

- 面板：HINK-E0213A04（250 × 122，单色黑白，SSD16xx 系控制器）
- 主控：STM32G431CBU6（WeAct 板，HSE 8 MHz → 170 MHz）
- 构建：VSCode + EIDE；也可直接使用仓库中的固件镜像烧录
- 验证状态：整屏刷新、局部刷新、汉字、图像上传与秒级时钟均已在实机面板上目视确认

---

## 功能特性

| 功能 | 说明 |
|---|---|
| 整屏刷新 | 约 **6.2 s**，使用面板出厂波形表 |
| 局部刷新 | 约 **0.52 s**，使用 29 字节专用局部 LUT |
| 秒级时钟 | `HH:MM:SS` 每秒局部刷新，每分钟偏移 1 px、每 10 分钟整屏刷新以抑制残影 |
| 文本 | ASCII 5×7 字库 + 16×16 中文子集，串口接收 UTF-8 |
| 图像 | 1bpp 位图流式上传，带 CRC-32 校验，3904 字节约 0.7 s 传完 |
| 绘图 | 矩形、直线、位图、旋转（0/90/180/270） |
| 控制台 | USB CDC 虚拟串口，ASCII 行协议，提示符 `EPD> ` |
| 刷新优化 | 绘图仅修改 framebuffer，批量后统一刷新一次；内容无变化时跳过刷新 |

---

## 硬件与接线

| 信号 | MCU 引脚 | 说明 |
|---|---|---|
| SCK | PA5 | SPI1_SCK (AF5) |
| MOSI / SDA | PA7 | SPI1_MOSI (AF5) |
| CS | PA4 | GPIO 输出 |
| DC | PC4 | GPIO 输出 |
| RST | PA6 | GPIO 输出 |
| BUSY | PA3 | GPIO 输入，内部下拉 |
| LED | PC6 | 心跳灯，高电平点亮 |

- 4 线 SPI，mode 0，约 **1.33 MHz**（APB2 170 MHz / 128）。
- 面板 SPI **只写**，没有 MISO 回读；唯一的反馈是 BUSY，**高电平表示忙**。
- 面板未供电或 FPC 未接通时 BUSY 悬空，内部下拉用于区分“忙”与“未连接”。
- 复位时序必须为 **RST 高 200 ms → 低 2 ms → 高 200 ms**，以保证产生下降沿。
- 数据极性 `inv` 是该面板在当前连接状态下的电气属性，并非固件常量；重新插拔
  FPC 后应使用 `clear w` / `clear b` 复核，必要时通过 `inv 0|1` 切换并更新
  `Src/EPD/epd_config.h` 的 `EPD_DATA_INVERT_DEFAULT`。

---

## 仓库结构

```
STM32G4_Branch/
├── Src/
│   ├── App/        app.c            应用层：开机 demo
│   │               display.c        显示接口：绘图、图像流式上传、合并刷新
│   │               clock.c          时钟页：1 Hz 局部刷新、偏移与周期整屏刷新
│   ├── BSP/        bsp_epd_port.c   引脚 / SPI / 复位 / CS 时序
│   │               bsp_led.c        心跳灯
│   │               bsp_system.c     时钟与毫秒时基
│   ├── EPD/        epd.c            面板协议：初始化 / 写 RAM / 整屏刷新与局部刷新
│   │               epd_config.h     分辨率、缓冲尺寸、BUSY 超时
│   │               epd_gfx.c        framebuffer、旋转、图元、UTF-8
│   │               epd_cnfont.c     16×16 汉字子集（../Tools/mkfont.py 生成）
│   │               epd_font.c       5×7 ASCII 字库
│   ├── USB/        usb_console.c    CDC 虚拟串口控制台
│   ├── Core/       main.c / 启动文件 / 链接脚本
│   └── Drivers/    CMSIS + ST HAL
├── .eide/                         EIDE 工程配置
├── .vscode/                       VSCode 任务与调试配置
├── build/                         构建产物（不纳入版本管理）
├── firmware.hex                   已目视确认可用的固件镜像（对照组）
└── My_e-ink_ScreenOne.code-workspace

../Tools/
├── epd_send.py                    上位机：发送文字 / 图像 / 命令
└── mkfont.py                      生成中文字库子集

../Doc/
├── 串口显示协议.md                命令、图像格式、上位机工具说明
├── 开发调测记录.md                问题记录、定位方法与实测数据
└── images/                        推送图归档
```

---

## 快速开始

需要 VSCode + EIDE 插件和 `arm-none-eabi-gcc`；烧录使用 OpenOCD 或
`STM32_Programmer_CLI`。仓库已包含 `firmware.hex`，不想构建时可直接跳到烧录。

### 1. 构建

用 VSCode 打开 `My_e-ink_ScreenOne.code-workspace`，EIDE 插件选择 Debug
配置后 Build。工具链为 `arm-none-eabi-gcc`。

> 注意：外部修改过 `.eide/eide.yml` 后须重载 VSCode，否则 EIDE 会以内存中的
> 旧配置覆盖该文件。

### 2. 烧录

本机所用克隆版 ST-Link 工作不稳定，须先执行整片擦除，再以跳过擦除的方式写入：

```powershell
STM32_Programmer_CLI -c port=SWD freq=480 mode=NORMAL -e all
```

```powershell
STM32_Programmer_CLI -c port=SWD freq=480 mode=NORMAL -w build/Debug/My_e-ink_ScreenOne.hex --skipErase -rst
```

- 写入路径应指向本次构建产物 `build/Debug/My_e-ink_ScreenOne.hex`；如需烧录本
  目录中已确认的镜像，将路径改为 `firmware.hex`。

- `STM32_Programmer_CLI` 随 EIDE 安装在
  `%USERPROFILE%\.eide\tools\st_cube_programer\bin\`。
- 烧录后 `-rst` 自动复位，开机绘制 demo 并刷新，无需手动发送命令。
- 本目录下的 `firmware.hex` 为已目视验证的版本，可作为回退基准；
  自行构建的镜像位于 `build/<配置>/My_e-ink_ScreenOne.hex`，烧录前应确认路径。
- EIDE 的 OpenOCD 上传配置也已包含在 `.eide/eide.yml` 中，可在插件里直接
  Upload；`.vscode/launch.json` 提供 cortex-debug 的 OpenOCD 调试配置。

### 3. 连接串口

面板枚举为 USB CDC 虚拟串口（VID `0483` / PID `5740`），例如 `COM7`。
CDC 忽略波特率；工具中设置为 `115200` 即可。上位机脚本需要 `pyserial`；
读取 PNG/JPG/BMP 图片时还需要 Pillow。

```powershell
python ../Tools/epd_send.py -p COM7 status
```

```powershell
python ../Tools/epd_send.py -p COM7 demo
```

---

## 常用命令

完整协议见 [../Doc/串口显示协议.md](../Doc/串口显示协议.md)。

| 命令 | 说明 |
|---|---|
| `help` / `?` | 帮助 |
| `status` | 面板、旋转、BUSY、framebuffer、上传进度 |
| `demo` | 重画开机 demo 并刷新 |
| `clear [b\|w]` | 整屏刷黑 / 刷白 |
| `text <x> <y> <size> <s>` | 写文字，字号 1..8，支持 UTF-8 汉字 |
| `rect <x> <y> <w> <h> [f]` | 画矩形，`f=1` 实心 |
| `img` + `data` + `end` | 流式上传 1bpp 图像并刷新；默认先清整页 |
| `flush` | 推送 framebuffer，无变化则跳过 |
| `pbase` / `pflush` | 建立局部刷新基准 / 局部刷新（约 0.52 s） |
| `clock [HH:MM[:SS]]` / `clock stop` | 时钟页，1 Hz 局部刷新 |
| `inv <0\|1>` | 面板数据极性（`status` 显示当前值） |
| `rot <0\|90\|180\|270>` | 逻辑旋转，默认 90（250 × 122 横向） |
| `led <0\|1>` / `reboot` | 心跳灯 / 复位 |

面板 profile 切换、原始寄存器读写、`probe` 等调测命令默认不编译，
需要时加 `-DEPD_CONSOLE_DIAG=1` 构建。

---

## 显示图片

MCU 不解码 PNG/JPEG，只接收 1bpp 原始位图。上位机工具负责缩放、二值化和打包：

```powershell
python ../Tools/epd_send.py -p COM7 image photo.png
```

```powershell
python ../Tools/epd_send.py -p COM7 image photo.png --dither
```

```powershell
python ../Tools/epd_send.py -p COM7 image logo.pbm --no-fit --x 20 --y 20
```

依赖 `pyserial`；PNG/JPG/BMP 还需要 `pillow`，纯 1bpp PBM（P4）不需要。

除上位机工具外，也可使用任意串口工具按 `img` → `data` → `end` 协议发送，
但需自行将图像转换为 1bpp 数据；字节格式、命令示例与流控约束见
[../Doc/串口显示协议.md](../Doc/串口显示协议.md) §3 与 §3.2。

常用参数：`--threshold`（默认 128）、`--dither`（Floyd–Steinberg）、
`--invert`（深底浅字时使用）、`--x/--y/--width/--height`。
发图默认先将整页清成图像背景色，因此屏幕仅保留该图像；需要叠加到已有内容上
时使用 `--no-clear`。工具会打印设备返回的 CRC-32 并与本机计算值比对。

---

## 中文显示

完整 GB2312 包含 6763 个汉字（约 216 KB），超过 128 KB Flash 容量，
因此仅生成实际使用的字符：

```powershell
python ../Tools/mkfont.py --chars "你好世界温度湿度"
```

生成 `Src/EPD/epd_cnfont.c`（16×16、32 B/字、按码点排序、二分查找）。
默认字符集约 52 个，字库中不存在的字符显示为 `?`。

---

## 时钟与局部刷新

```powershell
python ../Tools/epd_send.py -p COM7 clock 12:00:00
```

1. 输入时间后画整页并做一次 baseline 整屏刷新（约 6.5 s）；
2. 之后每秒重画并用局部刷新推送（约 0.52 s）；
3. 内容每分钟横向偏移 1 像素（−1/0/+1 循环），分散局部刷新磨损；
4. 每 10 分钟插入一次整屏刷新清除残影，间隔由
   `Src/App/clock.c` 的 `CLOCK_FULL_REFRESH_SEC` 控制。

**局部刷新不使用 `0x22=0xFF`。** 本屏出厂 30 字节 LUT 不含局部相位，
`0xFF` 仅驱动边框。正确做法来自 reiyawea/HanshowClock：向 `0x32` 写入一张
29 字节局部波形表，随后仍使用 `0x22=0xC7` + `0x20` 触发；初始化时设置
`0x21=0x0D`。局部刷新仅写 `0x24`，不写 `0x26` 参照 bank。

时间由主机提供，MCU 使用毫秒时基计时；无 RTC 电池，断电后需重新发送
`clock HH:MM`。

---

## 文档

- [../Doc/开发调测记录.md](../Doc/开发调测记录.md) —— 问题记录与定位方法：寻址与极性、
  复位时序、BUSY 超时、局部刷新结论的修正、可复用的定位方法。
- [../Doc/串口显示协议.md](../Doc/串口显示协议.md) —— 命令表、图像格式、
  CRC-32 与流控、上位机工具参数。

---

## 已知限制

- 整屏刷新约 6.2 s，由面板出厂波形的相位数决定，与代码效率无关。
- 局部刷新约 0.52 s；连续局部刷新存在残影，通过“每分钟偏移 1 px + 每 10 分钟
  整屏刷新”抑制。
- 汉字仅支持已生成的字符，其它显示为 `?`。
- 图像必须由上位机预先二值化；MCU 不执行 PNG/JPEG 解码。
- 极性随面板与接线状态变化；重新插拔 FPC 后应先通过 `clear w` / `clear b` 复核。
- 面板 X 方向按 128 px 对齐，实际使用 122 px，末尾 6 px 恒为背景色。
- 无 RTC 电池，断电后不保持时间。

---

## 参考

- [reiyawea/HanshowClock](https://github.com/reiyawea/HanshowClock)
  —— 同款汉朔标签的时间显示工程，局部 LUT 与 1 px 偏移方法的来源。
- [mydigit 帖：汉朔 2.13 寸墨水屏改造](https://www.mydigit.cn/thread-270617-1-1.html)
- [mydigit 帖：同款标签显示案例](https://www.mydigit.cn/thread-172891-2-1.html)

---

## 许可证

本项目暂未声明开源许可证。