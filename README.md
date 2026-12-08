# My_e-ink_ScreenOne

汉朔 2.13 英寸墨水屏项目，按硬件平台分为 STM32G4 与 ESP32 两个版本目录。

## STM32G4 网页串口控制台

`Tools/stm32_serial_console.html` 是单文件 Web Serial 页面，用桌面版 Chrome/Edge
直接打开（双击文件即可）后点击“连接串口”，选择 STM32 的 USB CDC 设备
（VID 0483），即可像串口终端一样收发命令：`status`、`help`、`demo`、
`text`、`rect`、`img/data/end`、`clock` 等。

- 不需要 ESP32：浏览器直接打开 USB 串口，因此页面必须在插着 USB 线的电脑上使用
- 串口是独占的，使用前关闭 VS Code 监视器、串口助手等占用 COM 口的程序
- Firefox、Safari 和手机浏览器不支持 Web Serial
- 行结尾默认 CR（固件同时接受 CR/LF），可切换；USB CDC 下波特率不生效
- 页面会记住行结尾和波特率设置（localStorage）

## 目录结构

| 路径 | 说明 |
|---|---|
| `STM32G4_Branch/` | STM32G431CBU6 版本：固件、EIDE 工程、构建与烧录说明 |
| `ESP32_Branch/` | ESP32 版本开发目录（预留） |
| `Doc/` | 共用文档：串口协议、开发记录、推送图归档 |
| `Tools/` | 共用上位机工具：`epd_send.py`、`mkfont.py` |
| `参考资料/` | 本地参考资料，不纳入版本管理 |

## 共用资源

- 面板：HINK-E0213A04，250 × 122，单色黑白，4 线 SPI。
- 显示协议与图像格式：[Doc/串口显示协议.md](Doc/串口显示协议.md)。
- 开发记录与定位方法：[Doc/开发调测记录.md](Doc/开发调测记录.md)。
- 上位机：`python Tools/epd_send.py -p COM7 status`。

## STM32G4 版本

构建、接线、烧录与命令说明见 [STM32G4_Branch/README.md](STM32G4_Branch/README.md)。
用 VSCode 打开 `STM32G4_Branch/My_e-ink_ScreenOne.code-workspace`。

## ESP32 版本

`ESP32_Branch/` 为 ESP32 开发预留目录；相关工程与说明在后续添加。