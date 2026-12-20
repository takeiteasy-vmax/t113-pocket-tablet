# Pocket Tablet for Allwinner T113-S3

[![Qt Linux build](https://github.com/takeiteasy-vmax/t113-pocket-tablet/actions/workflows/ci.yml/badge.svg)](https://github.com/takeiteasy-vmax/t113-pocket-tablet/actions/workflows/ci.yml)

一个面向全志 T113-S3 和 7 英寸 RGB 电容触摸屏的轻量级 Linux 平板影音终端。基于 Tina Linux、Qt Widgets 和 CedarX/TPlayer 硬件媒体播放接口，支持本地影音、合法直链/局域网视频、Wi-Fi 和设备设置。

![桌面媒体库预览](docs/desktop-preview.png)

桌面版本实运行截图，显示用于界面测试的示例媒体文件名。

## 功能

| 模块 | 实现 |
| --- | --- |
| 桌面 | 触屏大按钮布局，适配 1024×600 与 800×480 横屏，状态栏及应用导航 |
| 媒体库 | 扫描自定义媒体目录、文件选择、继续上次观看、下一集/下一条媒体 |
| 播放 | MP4 等本地文件和 HTTP/HTTPS 直链，播放、暂停、停止、进度、音量、断点续播 |
| 网络 | wpa_supplicant 控制 socket 扫描热点、WPA/WPA2 Personal 与开放网络连接 |
| 输入 | 触屏软键盘用于地址和 Wi-Fi 密码，支持大小写、数字及常见标点 |
| 设备 | IP 地址、系统架构、可用存储和 sysfs 背光调节 |
| 部署 | qmake、Tina SDK 交叉编译、Linux framebuffer 启动及 procd 服务示例 |

## 技术架构

```mermaid
flowchart TD
    TOUCH[7-inch RGB LCD + capacitive touch] --> QT[Qt Widgets / linuxfb / evdev]
    QT --> LIB[Media library + resume position]
    QT --> WIFI[Wi-Fi controller]
    QT --> SETTINGS[System settings]
    LIB --> PLAYER[Playback adapter]
    PLAYER --> CEDAR[Tina libtplayer.so / CedarX]
    PLAYER --> HOST[Qt Multimedia desktop backend]
    WIFI --> WPA[wpa_supplicant Unix socket]
    SETTINGS --> SYS[Linux sysfs / network / storage]
    CEDAR --> OUT[Display layer + ALSA audio]
```

板端使用动态加载的 TPlayer 接口，避免将厂商 SDK 的库和头文件复制到开源仓库。其回调通过 Qt 事件队列传递，播放对象运行在独立线程。Wi-Fi 控制使用本地 Unix datagram socket，避免把密码作为外部进程命令行参数。

## 开发环境与桌面体验

Ubuntu 22.04 / Qt 5.15 示例。

```sh
sudo apt install build-essential qtbase5-dev qtmultimedia5-dev libqt5multimedia5-plugins
mkdir build && cd build
qmake ../pocket-tablet.pro
make -j2
./pocket-tablet --windowed --media-dir ~/Videos
```

默认桌面模式使用 Qt Multimedia，播放能力由主机的多媒体后端决定。按需安装系统 GStreamer 解码插件。桌面 Wi-Fi 操作需要 Linux wpa_supplicant 控制 socket。

## T113-S3 部署

使用与目标 Tina Linux 镜像匹配的 Qt 5.15.4 SDK 和 ARM musl 工具链，参照 [板级移植指南](docs/bringup.md)。假设 Qt SDK、工具链及 sysroot 已正确配置，在开发机执行目标 SDK 的 qmake。

```sh
mkdir build-tina && cd build-tina
/path/to/Qt-5.15.4/bin/qmake ../pocket-tablet.pro
make -j2
```

将目标程序、启动脚本和相依 Qt 运行库按板级文档部署到目标板后执行：

```sh
QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 \
  /usr/bin/pocket-tablet --tina --media-dir /mnt/UDISK \
  --wifi-socket /var/sockets/wlan0
```

## 视频来源

可使用 SD 卡/USB 存储中的合法媒体、家庭 NAS 的直接 HTTP 视频地址、自建局域网媒体服务器或受支持的媒体流。商业网站的账号登录、平台应用、DRM、网页浏览器及专有服务协议需要另外的客户端集成，当前版本只提供直接媒体资源的播放。

## 如何测试

```sh
mkdir build-tests && cd build-tests
qmake ../tests/tests.pro && make -j2
./tablet-tests
```

GitHub Actions 编译 Qt Linux 版本、执行单元测试并生成桌面截图 artifact。板端视频硬解、屏幕时序、触摸坐标、网络吞吐量及温度功耗仍需真实硬件测试。

## 代码目录

| 路径 | 作用 |
| --- | --- |
| `src/main.cpp` | Qt 平板 UI、媒体库、断点及设置 |
| `src/cedarplayer.*` | Tina libtplayer 动态 ABI 和播放事件回调 |
| `src/wifi.*` | 无线热点解析与 wpa_supplicant 控制 |
| `deploy/` | framebuffer 启动及 Tina procd 脚本 |
| `tests/` | 主机测试 |
| `docs/bringup.md` | 实物板级移植与验收 |

MIT License. 厂商 Tina Linux、Qt、CedarX 等组件遵循各自许可协议，需从适用 SDK 独立获取。
