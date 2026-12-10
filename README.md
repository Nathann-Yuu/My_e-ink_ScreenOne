# My_e-ink_ScreenOne

汉朔 2.13 英寸墨水屏项目，按硬件平台分为 STM32G4 与 ESP32 两个版本目录。
两个版本共用同一块 HINK-E0213A04 面板（250 × 122，单色黑白，4 线 SPI）。

## 版本概览

| 版本 | 主控 | 联网与对时 | 控制方式 |
|---|---|---|---|
| STM32G4 | STM32G431CBU6 | 无，时间由上位机提供 | USB CDC 串口 + Web Serial 网页控制台 |
| ESP32 | ESP32-WROOM-32 | Wi-Fi + SNTP | HTTP 网页控制台 + 串口命令 |

- STM32G4 说明：[STM32G4_Branch/README.md](STM32G4_Branch/README.md)
- ESP32 说明：[ESP32_Branch/README.md](ESP32_Branch/README.md)

## 克隆后快速开始

仓库包含源码、预编译固件和参考资料，克隆后不依赖本机的 `build/` 目录。

**STM32G4**

- 需要 VSCode + EIDE 插件、`arm-none-eabi-gcc`；烧录用 OpenOCD 或
  STM32CubeProgrammer。
- 打开 `STM32G4_Branch/My_e-ink_ScreenOne.code-workspace`，选择 Debug 配置后
  Build。
- 不构建时可直接烧录 `STM32G4_Branch/firmware.hex`（已目视确认的镜像）。
- 上位机脚本需要 `pip install pyserial pillow`（Pillow 仅图片输入需要）。

**ESP32**

- 需要 ESP-IDF v6.1，目标 `esp32`。
- 进入 `ESP32_Branch`，执行 `idf.py -p COMx build flash monitor`；内存较小的
  电脑用 `build_lowmem.ps1` 以 2 个并行任务构建。
- 不构建时烧录 `ESP32_Branch/firmware/ScreenOne-full.bin` 到 `0x0`。
- 烧录后通过热点 `ScreenOne-XXXX`（密码 `screenone`）或串口 `wifi` 配网。

`build/`、`sdkconfig` 等生成物不入库；`参考资料/` 与 `firmware/` 随仓库提供。

## STM32G4 串口控制台

`Tools/stm32_console.html` 提供与 ESP32 网页控制台相同的交互（选图 / 文字模板、
排版、画面处理、灰度预览、一键推送），只是传输从 HTTP 换成 Web Serial 直连
STM32 的 USB CDC 虚拟串口，不需要 ESP32。

- 用桌面版 Chrome/Edge 打开本页（双击文件），点击“连接串口”，选择 STM32 的
  USB CDC 设备（VID 0483）
- 推流协议：浏览器渲染 250×122 1bpp 位图，依次发送
  `img 0 0 250 122 0 1 1` → 每行 64 字节的 `data <hex>` → `end`，
  由 STM32 写入 framebuffer 并整屏刷新（约 6 秒）
- 显示控制：整屏刷新（flush）、局刷（pflush，需先“建立基准” pbase）、清屏（clear w）、
  演示图案（demo）、回到时钟（clock），设备页可停止时钟
- 字体下拉框默认显示常用字体，并把英文/拼音族名映射为中文；STM32 本地页面
  （file://）可点“读取本机字体”，浏览器授权后列出全部本机字体。ESP32 通过设备
  HTTP 访问时不是安全上下文，浏览器不提供该接口，只显示内置字体与自定义输入，
  因此没有授权弹窗
- 文字模板不再单独提供字号/位置/笔画滑杆；亮度、对比度、伽马与阈值与图片共用，
  模板按字体实际墨迹尺寸自动缩放
- 竖屏 122×250 与 ESP32 版一致：0° 对应竖装面板的正向；“大字”模板自动竖排，
  每行一列、从右往左；预览按实际方向直立显示
- Web Serial 仅支持桌面版 Chrome/Edge；连接前关闭 VS Code 监视器等占用 COM 口的程序
- 页面必须在插着 USB 线的电脑上使用，Firefox、Safari、手机浏览器不支持

## 目录结构

| 路径 | 说明 |
|---|---|
| `STM32G4_Branch/` | STM32G431CBU6 版本：固件、EIDE 工程、构建与烧录说明 |
| `ESP32_Branch/` | ESP32 版本：EPD 驱动、Wi-Fi 配网、网页控制台与 SNTP 时钟 |
| `Doc/` | 共用文档：串口协议、开发记录、推送图归档 |
| `Tools/` | 共用上位机工具：`epd_send.py`、`stm32_console.html`、`mkfont.py`、`mklunar.py` |
| `参考资料/` | 面板规格、ESP32 资料、参考工程与驱动包（随仓库提供） |

## 共用资源

- 面板：HINK-E0213A04，250 × 122，单色黑白，4 线 SPI。
- 显示协议与图像格式：[Doc/串口显示协议.md](Doc/串口显示协议.md)。
- 开发记录与定位方法：[Doc/开发调测记录.md](Doc/开发调测记录.md)。
- 上位机：`python Tools/epd_send.py -p COM7 status`。
- 网页控制台源码：ESP32 为 `ESP32_Branch/components/wifi_prov/web_page.html`，
  STM32 为 `Tools/stm32_console.html`。

## STM32G4 版本

构建、接线、烧录与命令说明见 [STM32G4_Branch/README.md](STM32G4_Branch/README.md)。
用 VSCode 打开 `STM32G4_Branch/My_e-ink_ScreenOne.code-workspace`。

## ESP32 版本

ESP32-WROOM-32 驱动同一块面板，常驻 APSTA：热点 `ScreenOne-XXXX` 用于配网，
STA 连接路由器后通过 SNTP 对时并显示时钟页。

- 网页控制台：图片/文字模板在浏览器端渲染成 250×122 1bpp，通过 `POST /api/push`
  推送；支持局刷、整屏刷新、反色、清屏、测试图案和恢复显示页；倒计时标签可设置
  下班时间与时钟/倒计时循环显示
- 预编译固件：`ESP32_Branch/firmware/ScreenOne-full.bin`，从 `0x0` 烧录
- 串口命令：`help` / `status` / `wifi` / `scan` / `connect` / `boot` / `log` /
  `clock` / `countdown` / `sync` / `reboot`，命令名不区分大小写，配网密码以 `*` 遮蔽
- 时钟页：`HH:MM:SS` + 日期 + 农历；每秒局刷、每分钟整屏局刷、每 10 分钟全刷。
  每秒局刷会带动静止黑框边缘轻微抖动，当前保留秒数接受该现象
- 下班倒计时页：手提箱图标 + 大号倒计时，网页端设置下班时间与显示方式
  （只时钟 / 只倒计时 / 两者循环），下班后显示加班时长
- 详细接线、构建、烧录与排查见 [ESP32_Branch/README.md](ESP32_Branch/README.md)