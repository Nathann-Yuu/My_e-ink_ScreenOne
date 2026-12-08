# ESP32_Branch

ESP32-WROOM-32（安信可 ESP-32S）分支：驱动与 STM32 分支相同的汉朔 2.13 英寸墨水屏，
并通过 Wi-Fi 配网、SNTP 对时后在默认页显示时钟与日期。

## 硬件与接线

| 项目 | 参数 |
|---|---|
| 模组 | ESP32-WROOM-32（ESP32-D0WDQ6，rev v1.0，双核） |
| Flash | 4 MB（GigaDevice），应用分区 1.5 MB |
| 晶振 | 40 MHz |
| MAC | `30:AE:A4:1B:A8:B4` |
| 串口 | COM10（CP210x），115200 8N1 |

面板接线（4 线 SPI，mode 0，只写）：

| 面板信号 | ESP32 引脚 | 说明 |
|---|---|---|
| SCK | GPIO18 | SPI2_SCK |
| MOSI / SDA | GPIO23 | SPI2_MOSI |
| CS | GPIO4 | GPIO 输出 |
| DC | GPIO32 | GPIO 输出 |
| RST | GPIO33 | GPIO 输出 |
| BUSY | GPIO25 | GPIO 输入，高 = 忙，内部下拉 |
| VCC | 3V3 | |
| GND | GND | |

板载指示灯：GPIO2，高电平点亮。状态含义：

| 指示 | 含义 |
|---|---|
| 1 Hz 慢闪 | Wi-Fi 未配置或连接失败 |
| 5 Hz 快闪 | 正在连接 |
| 常亮 | 已连接，等待对时 |
| 每秒 100 ms 心跳 | 时钟正常运行 |

引脚定义在 `components/bsp/bsp_epd_port.c` 顶部，改动后同步修改本表。

## 联网与配网

设备启动后常驻 APSTA 模式，热点始终开启，便于随时重新配置：

- 热点：`ScreenOne-XXXX`（MAC 后两字节），密码 `screenone`
- 网页：连接热点后打开 `http://192.168.4.1`，可扫描、选择网络并输入密码
- 串口命令（115200，命令名不区分大小写）：
  - `wifi_scan`：扫描并列出网络，随后提示输入编号、再输入密码
  - `wifi_connect <ssid> <password>`：直接指定 SSID 与密码
  - `wifi_status`：查看连接状态、IP 与当前时间

`wifi_scan` 的交互示例：

```text
screenone> WIFI_SCAN
Scanning...
 #  RSSI  AUTH  SSID
 0   -49     4  TeraPark
 1   -63     3  HUAWEI-F1AL1L
Enter network number (q to cancel):
network #: 1
selected: HUAWEI-F1AL1L
password: ********
connecting to "HUAWEI-F1AL1L"...
```

- 编号提示处输入 `q` 取消；开放网络在密码处输入 `open`。
- 密码在串口会回显（linenoise 当前版本不支持掩码输入）。

凭据保存在 NVS，下次上电自动重连；连接失败时每 15 秒重试一次。

## 时钟页

Wi-Fi 获取 IP 后启动 SNTP（`ntp.aliyun.com` / `cn.pool.ntp.org`），时区 `CST-8`。
时间有效后切换到时钟页：

- 大字显示 `HH:MM:SS`，下方为 `YYYY年MM月DD日 星期X` 和 `农历X月XX`
- 数字与汉字在同一行内垂直居中（ASCII 在 16 像素汉字行中下移 4 像素）
- 每秒局部刷新（约 0.5 s），每分钟横向偏移 1 像素分散磨损
- 每 10 分钟整屏刷新一次清除残影

农历转换覆盖 1900–2099 年，数据表由 `Tools/mklunar.py` 生成并逐日校验；
汉字点阵子集由 `Tools/mkfont.py` 生成，新增农历用字时重新运行即可。

## 网页控制台

浏览器打开设备地址（热点模式 `http://192.168.4.1`，或 STA 模式下的设备 IP），
页面分两个标签：

- **推送**：左侧为内容（图片或文字模板）、排版（方向、缩放、抖动、反色）和
  图片处理（亮度/对比度/伽马/阈值、自动对比度、旋转、翻转），右侧为原图缩略图、
  设备像素预览、推送按钮和显示控制（局刷、整屏刷新、反转颜色、清屏、测试图案、
  回到时钟）
  - 彩色图片按亮度转黑白，并可用“自动对比度”按 2%/98% 直方图拉伸；
    “灰度预览”显示连续明暗，实际推送仍由抖动转成黑白
  - 文字模板的字体是下拉框：页面在 HTTPS/localhost 下会用浏览器的本地字体接口
    列出全部已安装字体；通过设备 HTTP 地址访问时浏览器禁止读取字体列表，
    可选“自定义字体…”输入已安装的字体名称，选择会保存在浏览器 localStorage
  - 文字模板支持字号缩放（60%–180%）、水平/垂直位置和笔画阈值调节；
    细笔画字体可提高“笔画”阈值保留浅色笔画；字号超过 100% 会放大整块文字，
    超出画布的部分会被裁掉，可用位置滑杆找回。模板会按字体的实际墨迹尺寸
    自动缩放，避免不同字体的文字被画布裁切
  - 排版区包含方向、缩放、抖动、旋转和水平/垂直翻转；原图预览加大，
    灰度预览开关位于设备预览下方，开启时阈值与抖动自动禁用
  - 载入图片时在浏览器内缩放到最长边 900 像素再处理，拖动参数时预览即时刷新；
    排版下方会显示当前缩放比例与留白/裁切情况
- **设备**：网络状态与 Wi-Fi 扫描/连接（合并原“网络”页），以及设备模式、时间、
  内存、运行时长

页面按一屏设计：页头与标签固定高度，推送页左右两栏在 1366×768 下无需滚动，
窄屏（≤900 px）才改为纵向滚动。

图片和文字都在浏览器端渲染成 250×122 的 1bpp 位图（每行 32 字节，MSB first，
1 = 黑），再 `POST /api/push`（3904 字节）。设备写入 framebuffer 后整屏刷新，
约 6.2 秒。推送后进入手动画面模式，时钟停止重绘；点“回到时钟页”恢复每秒走时。
预览就是实际发送的像素，勾选“反色”时预览会同步反色。

| 方法 | 路径 | 说明 |
|---|---|---|
| POST | `/api/push` | 3904 字节 1bpp 位图，整屏刷新 |
| POST | `/api/control` | `action=partial\|refresh\|invert\|clear\|test\|clock` |
| GET | `/api/status` | JSON：manual/clock/ticks/wifi/time/ip/mac/heap/uptime |

客户端渲染的好处是中文、任意字体和图片都能推，不受设备内置 59 字子集的限制；
设备只负责位图和刷新。

### 画面不更新排查

墨水屏断电或数据线松脱时会**保留最后一幅画面**，看起来像“死机”。若网页接口正常、
`/api/status` 的 `ticks` 持续增加，但画面不动，依次检查：

1. DC（GPIO32）、MOSI（GPIO23）、SCK（GPIO18）、CS（GPIO4）是否插紧；
2. RST（GPIO33）、BUSY（GPIO25）与 3V3/GND 是否可靠；
3. 重新插拔后执行 `action=test`，正常应显示左半屏黑、四周黑框。

命令和 BUSY 通路正常、只有图像不更新，通常是 DC 或数据线接触不良。

配网未完成时显示配网提示页；连接状态变化会刷新提示页。

## 目录结构

与 STM32 分支的分层对应，按 ESP-IDF 组件组织：

```text
ESP32_Branch/
├── main/main.c              入口，相当于 Src/Core/main.c
├── components/app/          应用层：app.c 状态机、app_http.c 推送 API、clock.c 时钟页
├── components/bsp/          板级支持：bsp_system.c、bsp_epd_port.c、bsp_led.c
├── components/epd/          面板驱动与图形层（从 STM32 分支复用）
│   ├── epd.c / epd_config.h
│   ├── epd_gfx.c
│   ├── epd_font.c / epd_cnfont.c
├── components/wifi_prov/    Wi-Fi 配网与网页：SoftAP + HTTP + 串口命令 + NVS
│   └── web_page.html        控制台页面（CMake EMBED_FILES 打包）
├── CMakeLists.txt
└── sdkconfig.defaults       4 MB Flash、1.5 MB 应用分区、8 KB main 栈
```

## 构建与烧录

VS Code：ESP-IDF 扩展中选择目标 `esp32`，然后 Build → Flash → Monitor。

终端（已进入 ESP-IDF 环境）：

```text
idf.py -p COM10 build flash monitor
```

若串口自动复位无法进入下载模式（提示 `Wrong boot mode detected (0x13)`），
先确认 VS Code 的串口监视器已关闭（它会占用 COM10），再重试。
仍失败时可按住开发板 BOOT 键（或把 GPIO0 接 GND）后点按 RST，再执行烧录。

本板实测：DTR 拉低 IO0、RTS 拉低 EN 的经典复位序列可以正常进入下载模式，
`esptool` 的 `--before default-reset` 直接可用，无需手动按 BOOT。
此前看到的失败是串口被占用/复位时序问题，并非自动下载电路故障。

## 当前状态（2026-12-08）

- ESP32 侧 EPD 驱动、图形层、配网、农历与时钟页代码已完成，编译通过并烧录运行。
- 串口配网为交互式：`wifi_scan` → 选编号 → 输密码；板载 LED 接入状态指示。
- 时钟页已去掉所有装饰标签，日期数字与汉字垂直居中，并增加农历显示。
- 新增网页控制台：图片/文字模板推送、局刷/全刷/反色/清屏/回到时钟、网络与设备信息。
- 控制台合并为“推送 / 设备”两个标签：推送页左右两栏，图片工具与显示控制同屏；
  文字模板字体支持下拉选择与自定义输入，图片支持自动对比度与灰度预览并在载入时缩放，
  参数拖动即时预览；整体配色改为灰底，1366×768 下无需滚动页面。
- 推送后进入手动画面模式；网页端把内容渲染成 1bpp，设备只负责写屏。
- 自动下载可用：`esptool --before default-reset` 无需按 BOOT（需先关闭串口监视器）。
- 修复 100 Hz tick 下 `pdMS_TO_TICKS(1)=0` 导致全刷期间触发任务看门狗的问题。
- BUSY 采样延时由 10 ms 调整为 50 ms，整屏刷新会完整等待约 6.2 秒再返回。
- `/api/status` 增加刷新计数，显示控制增加半屏黑测试图案，便于排查面板接线。
- 应用固件约 937 KB，1.5 MB 分区剩余约 39%。
- 面板最终显示效果仍需使用者目视确认。
