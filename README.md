# My_e-ink_ScreenOne

汉朔 2.13 英寸墨水屏项目，按硬件平台分为 STM32G4 与 ESP32 两个版本目录。

## STM32G4 串口控制台

`Tools/stm32_console.html` 提供与 ESP32 网页控制台相同的交互（选图 / 文字模板、
排版、图片处理、灰度预览、一键推送），只是传输从 HTTP 换成 Web Serial 直连
STM32 的 USB CDC 虚拟串口，不需要 ESP32。

- 用桌面版 Chrome/Edge 打开本页（双击文件），点击“连接串口”，选择 STM32 的
  USB CDC 设备（VID 0483）
- 推流协议：浏览器渲染 250×122 1bpp 位图，依次发送
  `img 0 0 250 122 0 1 1` → 每行 64 字节的 `data <hex>` → `end`，
  由 STM32 写入 framebuffer 并整屏刷新（约 6 秒）
- 显示控制：整屏刷新（flush）、局刷（pflush，需先“建立基准” pbase）、清屏（clear w）、
  演示图案（demo）、回到时钟（clock），设备页可停止时钟
- 字体下拉框会读取本机字体（安全上下文下），文字同样在浏览器端转成位图后推送
- Web Serial 仅支持桌面版 Chrome/Edge；连接前关闭 VS Code 监视器等占用 COM 口的程序
- 页面必须在插着 USB 线的电脑上使用，Firefox、Safari、手机浏览器不支持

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