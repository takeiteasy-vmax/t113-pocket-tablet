# T113-S3 平板板级移植与验收

## 参考平台

本项目参考开发者提供的 Tina Linux T113 SDK 资料目录，具体开发板硬件版本需以实物丝印和原理图确认。

| 资料 | 用途 |
| --- | --- |
| `硬件资料/T113-S3_Project_V1.2.pdf` | SoC、LCD PWM / RGB 与外围器件参考 |
| `硬件资料/Tina Linux LCD驱动移植指南.pdf` | LCD 驱动移植 |
| `系统镜像/LCD_1024x600` 和 `LCD_800x480` | 两种现有系统镜像目录 |
| `其他开源程序分享/QT5/SDK_Qt-5.15.4.tar.gz` | Qt SDK，包含 linuxfb 平台插件以及 Qt Multimedia 模块 |
| `其他开源程序分享/QT5/Tina-Linux.rootfs.tar.gz` | 目标 rootfs、libtplayer、wpa_supplicant、wpa_cli、TPlayer C 头文件 |
| `其他开源程序分享/QT5/toolchain-sunxi-musl.tar.gz` | ARM musl 工具链 |
| `Tina_Linux_Display_开发指南.pdf`、`Tina_Linux_LCD_调试指南.pdf` | 显示层与 LCD 调试 |
| `Tina_Linux_多媒体解码_开发指南.pdf`、`Tina_Linux_Wi-Fi_开发指南.pdf` | 多媒体与无线网络配置 |

以上资料、原理图及厂商二进制文件均在开发者本地保存，项目不分发这些文件。SDK rootfs 中的 `usr/include/allwinner/tplayer.h` 和示例程序用于校对播放 ABI；当前 Qt SDK 的 mediaservice 目录可见 audioengine，故板端播放使用 Tina 自带的 TPlayer。

## 1. LCD 与触摸

7 英寸表示物理尺寸，具体 RGB 面板时序、分辨率、电源、PWM、DE/HSYNC/VSYNC 配置由屏幕规格书确定。两类分辨率的镜像已提供，烧录前确认型号及板卡 revision。触摸控制器需从板级原理图和 I2C/evdev 驱动确认，项目不假定控制器是 GT911 或 FT 系列。

```sh
ls -l /dev/fb* /dev/input/event*
cat /sys/class/graphics/fb0/virtual_size
cat /proc/bus/input/devices
ls -l /sys/class/backlight
dmesg | grep -iE 'lcd|disp|touch|input'
```

关闭其他正在独占 framebuffer 的 UI 应用。在 Qt linuxfb 中使用内核 evdev 触摸插件。根据 `/proc/bus/input/devices` 选择正确触摸节点，必要时配置 Qt 触摸旋转参数或修改板级设备树。

## 2. 工具链与应用部署

解压 Qt SDK、工具链和目标 rootfs 到 Linux 开发机。SDK 的 qmake 通常依赖原始编译时的 sysroot/toolchain 路径，检查如下输出并参考 SDK 提供的环境配置。

```sh
/path/to/Qt-5.15.4/bin/qmake -query
file /path/to/Qt-5.15.4/lib/libQt5Core.so.5.15.4
```

检查 Qt 库和目标 rootfs 的 ARM ABI、musl 版本一致，编译后使用 `file` 与目标工具链 `readelf` 检查 ELF、解释器及 NEEDED 依赖。板端应已具备兼容的 Qt Core/Widgets/Multimedia 库、平台插件、libtplayer.so 及其依赖。若 Qt 安装在非标准位置，依据实际目录设置 `LD_LIBRARY_PATH` 和 `QT_PLUGIN_PATH`。

将构建所得 `pocket-tablet` 和仓库 `deploy/start-pocket-tablet.sh` 上传并安装至 `/usr/bin/pocket-tablet`、`/usr/bin/start-pocket-tablet`，确保模式为 0755。示例：

```sh
chmod 755 /usr/bin/pocket-tablet /usr/bin/start-pocket-tablet
POCKET_TOUCH_DEVICE=/dev/input/event1 \
POCKET_MEDIA_DIR=/mnt/UDISK \
  /usr/bin/start-pocket-tablet
```

`event1` 只是示例，请替换为实际触摸节点。应用依据实际窗口尺寸布局，不要求硬编码特定物理屏幕分辨率。

若目标 rootfs 缺少默认字体或中文字形，可安装适用的字体，设置 `POCKET_FONT_FILE=/path/to/font.ttf` 后启动应用。

## 3. CedarX 影音播放

启动使用 `--tina` 后，应用动态加载板载 `libtplayer.so` 的 TPlayerCreate、TPlayerSetDataSource、TPlayerPrepareAsync、回调、播放控制、显示矩形及销毁接口。Tina 显示驱动的 layer z-order 决定视频层与 Qt framebuffer 的关系，播放页面预留视频矩形，实际图层叠加、纵横比及触摸点击区域需板端验证。若固件的库 ABI 不同，应按其 `tplayer.h` 调整适配层。

先确认 Tina 自带播放示例可以正常解码并输出音频：

```sh
tplayerdemo /mnt/UDISK/test.mp4
```

从已知的低码率 H.264/AAC MP4 开始，逐步测试 H.265、网络流、进度定位和播放完成。具体最大分辨率、格式和码率由固件的实际解码组件决定。

## 4. Wi-Fi 与亮度

SDK rootfs 的 `etc/wifi/wpa_supplicant.conf` 使用 `/var/sockets` 作为控制接口。板端确认接口名称、控制 socket、权限及 DHCP 启动方式。程序负责关联热点和保存 wpa_supplicant 配置，IP 获取由 Tina 的网络服务负责。

```sh
ls -l /var/sockets
wpa_cli -p /var/sockets -i wlan0 status
ip addr
```

若使用 `/var/run/wpa_supplicant` 或其他接口名称，传入 `--wifi-socket` 对应路径。背光路径可通过 `POCKET_BACKLIGHT` 指定；默认读取 `/sys/class/backlight` 的首个设备。运行用户需有背光及控制 socket 对应权限。

## 5. 自启动及验收

手动验证全部功能后，若 Tina 镜像使用 procd/rc.common，可将 `deploy/pocket-tablet.init` 安装为 `/etc/init.d/pocket-tablet` 并执行：

```sh
chmod 755 /etc/init.d/pocket-tablet
/etc/init.d/pocket-tablet enable
/etc/init.d/pocket-tablet start
```

| 验收项 | 目标 |
| --- | --- |
| 屏幕与触摸 | 1024×600 或 800×480 布局正常，四角触摸定位准确 |
| 本地播放 | 已验证格式文件可播放、暂停、定位及退出 |
| 网络播放 | Wi-Fi 下可播放局域网 HTTP 视频，断网时显示错误或缓冲状态 |
| 断点 | 停止后重新打开媒体可定位至上次进度 |
| Wi-Fi | 热点列表可更新，连接后由系统获取 IP |
| 亮度 | 滑动后屏幕亮度变化，权限失败时显示提示 |
| 稳定性 | 循环播放、断线重连以及重启后服务稳定，记录内存和温度 |

当前硬件测试为待执行项目。建议将实测日志、板卡照片、视频演示与硬件版本记录在后续提交中。
