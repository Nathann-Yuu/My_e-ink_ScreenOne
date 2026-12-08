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
- 串口命令（115200，命令名不区分大小写，`help` 查看完整表）：
  - `status`：复位原因、运行时长、内存、Wi-Fi、面板与时间摘要
  - `wifi`：扫描 → 选编号 → 遮蔽输入密码（保存到 NVS）
  - `scan`：只列出附近热点，不改配置
  - `connect <ssid> <pass|open>`：直接连接；开放网络写 `open`
  - `boot`：上一次复位原因与排查建议
  - `log [off|error|warn|info|debug]`：查看/设置运行期日志级别
  - `clock [stop]`：回到时钟页；`clock stop` 停止时钟并进入手动画面
  - `reboot`：重启
  - `help [命令]`：一行一条命令表，或单条命令的详细说明

`wifi` 的交互示例：

```text
screenone> wifi
scanning ... (about 3 s)
 #  RSSI  AUTH  SSID
 0   -49     4  TeraPark
 1   -63     3  HUAWEI-F1AL1L
select ap # (q to cancel): 1
target  : "HUAWEI-F1AL1L"
password: ******
connecting...
```

- 编号提示处输入 `q` 取消；开放网络在密码处输入 `open`。
- 密码以 `*` 遮蔽（直接读 UART 字节），不会出现在终端回显里。
- `connect` 的 SSID 不能含空格；含空格的 SSID 请用 `wifi` 向导。
- 扫描结果按 SSID 合并重复 BSSID（mesh/多节点只保留信号最强的一条）；
  ESP32 只支持 2.4 GHz，电脑列表里的 5 GHz 网络不会出现。

凭据保存在 NVS，下次上电自动重连；连接失败时每 15 秒重试一次。
断网时每次连接失败最多重绘一次状态页；失败 3 次（`WIFI_FAIL_MAX`）或断网
超过 120 秒（`WIFI_GIVE_UP_US`）仍未连上，就切换为静态的
`WAITING FOR NETWORK` 页，不再随 Wi-Fi 状态翻转反复刷屏；后台仍每 15 秒
重试，连上后自动回到状态页并继续对时。串口 `wifi` 向导的密码输入窗口为
180 秒（`PASSWORD_TIMEOUT_MS`），超时回到命令行，重新输入 `wifi` 即可。

## 时钟页

Wi-Fi 获取 IP 后启动 SNTP（`ntp.tencent.com` / `cn.pool.ntp.org` /
`ntp.aliyun.com`，按此顺序，超时 15 秒换下一个），时区 `CST-8`。SNTP 由
独立任务维护，与开机首屏刷新并行，且关闭了 0–5 秒随机启动延迟；首次对时
期间每 8 秒主动重启一次并轮换主服务器，避免首包丢失后干等 15 秒。换网或重连拿到 IP 后会重启 SNTP 立即再
对一次时，不等退避重试；已连接但时间还没就绪时，状态页最后一行显示
`NTP : waiting for time`。时间有效后切换到时钟页：

- 大字显示 `HH:MM:SS`，下方为 `YYYY年MM月DD日 星期X` 和 `农历X月XX`
- 数字与汉字在同一行内垂直居中（ASCII 在 16 像素汉字行中下移 4 像素）
- 每秒局部刷新（约 0.5 s），内容固定居中，不做周期性像素偏移
- 每秒只重写时间文字所在的原生窗口 RAM，日期/农历保持不动；每分钟做一次
  整屏局刷，刷新日期/农历区域
- 每 10 分钟整屏刷新一次清除残影
- 每秒局刷会带动静止黑框边缘出现轻微 1 Hz 抖动；`0x3C` 试过
  0x03/0x33/0x80 均不能消除。当前按使用需求保留秒数接受该抖动，
  若需画面完全静止可改为每分钟刷新

农历转换覆盖 1900–2099 年，数据表由 `Tools/mklunar.py` 生成并逐日校验；
汉字点阵子集由 `Tools/mkfont.py` 生成，新增农历用字时重新运行即可。

## 网页控制台

浏览器打开设备地址（热点模式 `http://192.168.4.1`，或 STA 模式下的设备 IP），
页面分两个标签：

- **推送**：左侧为内容（图片或文字模板）、排版（方向、缩放、抖动、旋转、
  垂直/水平居中、水平/垂直翻转）和画面处理（亮度/对比度/伽马/阈值、自动对比度、反色），
  右侧为原图缩略图、设备像素预览、推送按钮和显示控制（局刷、整屏刷新、
  反转颜色、清屏、测试图案、回到时钟）
  - 彩色图片按亮度转黑白，并可用“自动对比度”按 2%/98% 直方图拉伸；
    “灰度预览”显示连续明暗，实际推送仍由抖动转成黑白
  - 文字模板的字体是下拉框，英文/拼音族名会显示为中文名。页面启动时用画布
    测宽自动识别本机已安装的常用字体（HTTP 访问下浏览器不提供字体枚举接口），
    未列出的可选“自定义字体…”输入名称（带候选联想），选择会保存在浏览器 localStorage
  - 文字模板不再单独提供字号/位置/笔画滑杆：亮度、对比度、伽马与阈值
    对图片和文字共用（文字不做抖动）。模板会按字体的实际墨迹尺寸自动缩放，
    避免不同字体的文字被画布裁切；细笔画字体可提高阈值保留浅色笔画
  - 排版区包含方向、缩放、抖动、旋转，以及一行纯图标按钮：垂直居中、水平居中、
    水平翻转、垂直翻转（翻转状态以按下高亮显示）；原图预览加大，灰度预览开关
    位于设备预览下方，开启时阈值与抖动自动禁用
  - 载入图片时在浏览器内缩放到最长边 900 像素再处理，拖动参数时预览即时刷新；
    排版下方会显示当前缩放比例与留白/裁切情况
  - 可直接在设备预览上拖动照片调整位置（超出部分被裁切，拖到边缘自动停住，
    竖屏时拖拽方向自动换算）；两个居中按钮分别把照片移回水平/垂直居中。
    适应模式只留白不裁切，填满模式才能通过拖动改变可见区域
  - 文字模板同样支持拖动、居中复位与翻转，拖到边缘时限制在半个画布内；
    “价签”模板的金额默认在商品名与规格之间水平、垂直居中显示
- **设备**：网络状态与 Wi-Fi 扫描/连接（合并原“网络”页），以及设备模式、时间、
  内存、运行时长

页面按一屏设计：页头与标签固定高度，推送页左右两栏在 1366×768 下无需滚动，
窄屏（≤900 px）才改为纵向滚动。

设备 HTTP 服务未启用 keep-alive，因此每个响应都显式带 `Connection: close`；
页面状态轮询设 4 秒超时且不重叠，Wi-Fi 短暂抖动时不会堆积请求、卡在“连接中”。
运行期 Wi-Fi 关闭 modem sleep，降低网页请求与串口交互的延迟。

整屏刷新（推送、清屏、测试图案、时钟基准）约 6.2 秒，而 HTTP 请求与刷新在同一个
服务任务里串行执行；刷新进行中打开页面或轮询状态会排队到刷新结束，这是等待而不是
死机。局刷约 0.5 秒，影响小得多。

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

首次在另一台电脑上构建：

1. 安装 ESP-IDF v6.1（本工程以此版本验证），并在终端执行其环境脚本，使
   `idf.py` 与 `ninja` 可用。
2. 打开本目录；`sdkconfig` 不存在时会由 `sdkconfig.defaults` 生成，目标固定为
   `esp32`，Flash 为 4 MB / DIO / 40 MHz。
3. 构建并烧录：

```text
idf.py -p COM10 build flash monitor
```

该板 USB-UART 的 DTR/RTS 接 EN/IO0：自动下载偶发 `Wrong boot mode (0x13)`，
可改用 `idf.py -p COM10 -b 115200 flash`，仍失败时按住 BOOT 再复位。串口工具
打开后如果把 EN 一直拉低，会出现“指示灯不亮、屏幕不动、复位键无效”的假死
现象；把 DTR/RTS 释放为高电平，或重新插拔 USB，即可恢复。

内存较小的电脑可用 2 个并行任务，避免 ninja 并行编译耗尽内存：

```powershell
powershell -ExecutionPolicy Bypass -File .\build_lowmem.ps1
```

VS Code 也可以用 ESP-IDF 扩展选择目标 `esp32` 后 Build → Flash → Monitor。
`build/` 与 `sdkconfig` 都是生成物，不纳入版本管理。

### 直接烧录预编译固件

`firmware/` 已包含当前源码的预编译镜像，克隆后不构建也能烧录：

```powershell
esptool --chip esp32 -p COM10 -b 460800 write-flash 0x0 firmware\ScreenOne-full.bin
```

分区偏移、分文件烧录和校验见 [`firmware/README.md`](firmware/README.md)。

若串口自动复位无法进入下载模式（提示 `Wrong boot mode detected (0x13)`），
先确认 VS Code 的串口监视器已关闭（它会占用 COM10），再重试。
仍失败时可按住开发板 BOOT 键（或把 GPIO0 接 GND）后点按 RST，再执行烧录。

本板实测：DTR 拉低 IO0、RTS 拉低 EN 的经典复位序列可以正常进入下载模式，
`esptool` 的 `--before default-reset` 直接可用，无需手动按 BOOT。
此前看到的失败是串口被占用/复位时序问题，并非自动下载电路故障。

## 当前状态（2026-12-08）

- ESP32 侧 EPD 驱动、图形层、配网、农历与时钟页代码已完成，编译通过并烧录运行。
- 串口配网为交互式：`wifi` → 选编号 → 遮蔽输密码；板载 LED 接入状态指示。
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
- 应用固件约 959 KB，1.5 MB 分区剩余约 36%。
- 预编译镜像位于 `firmware/`（整包 `ScreenOne-full.bin` 从 `0x0` 烧录），
  克隆后无需先构建即可复现当前版本。
- 面板显示与走时已目视确认；每秒局刷时黑框边缘有轻微抖动，按使用需求保留秒数。
