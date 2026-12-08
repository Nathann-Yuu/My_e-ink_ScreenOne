# ESP32 预编译固件

由 ESP-IDF v6.1.0、目标 `esp32` 构建，对应本仓库 2026-12-08 的源码。
镜像来自已烧录并目视确认的构建（应用区约 984 KB，1.5 MB 分区剩余约 36%）。

| 文件 | 烧录偏移 | 说明 |
|---|---|---|
| `bootloader.bin` | `0x1000` | 二级引导程序 |
| `partition-table.bin` | `0x8000` | 分区表（单应用大分区） |
| `ScreenOne-app.bin` | `0x10000` | 应用镜像 |
| `ScreenOne-full.bin` | `0x0` | 上面三个镜像合并后的整包 |

## 直接烧录整包

Windows（ESP-IDF 环境或已安装 esptool）：

```powershell
esptool --chip esp32 -p COM10 -b 460800 write-flash 0x0 ScreenOne-full.bin
```

其他平台把 `esptool` 换成 `python -m esptool` 即可。整包按 `0x0` 写入，
内部已包含 `0x1000` 的 bootloader、`0x8000` 的分区表和 `0x10000` 的应用。

## 分文件烧录

```powershell
esptool --chip esp32 -p COM10 -b 460800 write-flash --flash-mode dio --flash-freq 40m --flash-size 4MB 0x1000 bootloader.bin 0x8000 partition-table.bin 0x10000 ScreenOne-app.bin
```

如果之前烧过其他分区布局的固件，先执行一次整片擦除：

```powershell
esptool --chip esp32 -p COM10 erase-flash
```

## 校验

```powershell
sha256sum -c SHA256SUMS.txt
```

## 烧录后

- 设备常驻 APSTA：热点 `ScreenOne-XXXX`，密码 `screenone`，打开 `http://192.168.4.1` 配网。
- 也可用串口 `wifi` 向导配网；连接路由器后 SNTP 对时并进入时钟页。
- 需要重新构建时见 [`../README.md`](../README.md)；`build/` 与 `sdkconfig` 是生成物，不在仓库中。