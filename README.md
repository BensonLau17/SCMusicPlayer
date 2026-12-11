# SCMusic

ScienceLinux 的音频播放器。基于 GTK3 与 GStreamer 编写。

## 技术栈

GTK3 + GLib/GIO / GStreamer playbin / TagLib / SQLite / libnotify /
GApplication + D-Bus / MPRIS2

## 功能

- 播放列表与媒体库两个视图，媒体库按 SQLite 索引
- 读取内嵌标签与封面（TagLib）
- 进度条拖动跳转、音量控制、重复与随机
- MPRIS2 接口，可用媒体键与 `playerctl` 控制
- 曲目切换时发桌面通知（libnotify）
- 支持 M3U / PLS 播放列表导入导出

## 构建

```bash
make
sudo make install
```

需要 `gtk+-3.0`、`gstreamer-1.0`、`sqlite3`、`libnotify`、`taglib` 的开发包。

## 打包

```bash
./build-deb.sh
```

产出 `scmusic_1.0.0_amd64.deb`。

## 命令行

```
scmusic [选项] [文件...]

  --play / --pause / --play-pause / --stop
  --next / --previous
  --seek-forward / --seek-backward      快进 / 快退 10 秒
  --volume-up / --volume-down           音量 ±5%
  --set-volume PERCENT                  设置音量（0-100）
  --add PATH                            加入播放列表（可重复）
  --add-folder DIR                      把目录内音频加入播放列表
  --play-file PATH                      立即播放指定文件
  --scan DIR                            扫描目录进媒体库
  --import-playlist FILE                导入 M3U/PLS
  --export-playlist FILE                导出到 M3U/PLS
  --hidden                              不显示窗口（仅后台 / 媒体键）
  --quit                                退出正在运行的实例
  --debug                               输出调试日志
```

## 依赖

| 类型 | 包 |
| --- | --- |
| 运行 | `libc6` (>= 2.34)、`libstdc++6`、`libglib2.0-0t64`、`libgtk-3-0t64`、`libgstreamer1.0-0`、`libgstreamer-plugins-base1.0-0`、`libtag2`、`libsqlite3-0`、`libnotify4` |
| 推荐 | `gstreamer1.0-plugins-good`、`gstreamer1.0-plugins-bad`、`gstreamer1.0-plugins-ugly`、`xfce4-notifyd` |
| 建议 | `playerctl` |

## 许可

MIT，见 [LICENSE](LICENSE)。
