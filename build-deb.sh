#!/bin/sh
# 构建 scmusic 的 .deb 包（在 Debian 13 构建机上执行）
set -e

VER=1.0.0
ARCH=amd64
PKG=scmusic_${VER}_${ARCH}
ROOT=build/$PKG

rm -rf build
mkdir -p "$ROOT/DEBIAN" \
         "$ROOT/usr/bin" \
         "$ROOT/usr/share/applications" \
         "$ROOT/usr/share/icons/hicolor/scalable/apps" \
         "$ROOT/usr/share/scmusic" \
         "$ROOT/usr/share/doc/scmusic"

make clean >/dev/null 2>&1 || true
make

install -m 0755 scmusic "$ROOT/usr/bin/scmusic"
install -m 0644 data/scmusic.desktop "$ROOT/usr/share/applications/scmusic.desktop"
install -m 0644 data/scmusic.svg "$ROOT/usr/share/icons/hicolor/scalable/apps/scmusic.svg"
install -m 0644 data/scmusic.svg "$ROOT/usr/share/scmusic/scmusic.svg"

cat > "$ROOT/DEBIAN/control" <<EOF
Package: scmusic
Version: $VER
Section: sound
Priority: optional
Architecture: $ARCH
Depends: libc6 (>= 2.34), libstdc++6 (>= 4.9), libglib2.0-0t64, libgtk-3-0t64,
 libgstreamer1.0-0, libgstreamer-plugins-base1.0-0, libtag2, libsqlite3-0, libnotify4
Recommends: gstreamer1.0-plugins-good, gstreamer1.0-plugins-bad, gstreamer1.0-plugins-ugly, xfce4-notifyd
Suggests: playerctl
Maintainer: ScienceLinux Team <noreply@sciencelinux.local>
Homepage: https://sciencelinux.local/scmusic
Description: SCMusic - ScienceLinux 音频播放器
 SCMusic 是 ScienceLinux 自带的音频播放器，基于 GTK3 + GLib/GIO 构建。
 .
 特性：
  * 音频后端 GStreamer playbin / playbin3
  * 标签读取 TagLib（标题/艺术家/专辑/时长/曲目号/封面）
  * 本地媒体库 SQLite 索引，支持目录扫描与搜索
  * 播放列表 M3U / PLS 导入导出
  * MPRIS2 over D-Bus（XFCE 媒体键、面板插件、锁屏媒体控制的主路径）
  * libnotify 桌面通知（xfce4-notifyd）
  * GApplication 单实例 + 命令行接口（可绑定 XFCE 全局快捷键）
EOF

cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
    command -v update-desktop-database >/dev/null 2>&1 && \
        update-desktop-database -q /usr/share/applications || true
    command -v gtk-update-icon-cache >/dev/null 2>&1 && \
        gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
fi
EOF
chmod 0755 "$ROOT/DEBIAN/postinst"

cat > "$ROOT/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
    command -v update-desktop-database >/dev/null 2>&1 && \
        update-desktop-database -q /usr/share/applications || true
    command -v gtk-update-icon-cache >/dev/null 2>&1 && \
        gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
fi
EOF
chmod 0755 "$ROOT/DEBIAN/postrm"

cat > "$ROOT/usr/share/doc/scmusic/README.Debian" <<'EOF'
SCMusic 命令行接口（可绑定到 XFCE 全局快捷键）：

  scmusic                      打开播放器窗口
  scmusic --play               播放
  scmusic --pause              暂停
  scmusic --play-pause         播放/暂停切换
  scmusic --stop               停止
  scmusic --next               下一曲
  scmusic --previous           上一曲
  scmusic --seek-forward       快进 10 秒
  scmusic --seek-backward      快退 10 秒
  scmusic --volume-up          音量 +5%
  scmusic --volume-down        音量 -5%
  scmusic --set-volume 70      设置音量
  scmusic --add FILE           加入播放列表（可重复）
  scmusic --add-folder DIR     把目录内音频加入播放列表
  scmusic --play-file FILE     立即播放指定文件
  scmusic --scan DIR           扫描目录进媒体库
  scmusic --import-playlist F  导入 M3U/PLS
  scmusic --export-playlist F  导出 M3U/PLS
  scmusic --hidden             不显示窗口

MPRIS2：总线名 org.mpris.MediaPlayer2.scmusic，对象 /org/mpris/MediaPlayer2

日志：~/.cache/scmusic/scmusic.log
配置：~/.config/scmusic/config.ini
媒体库：~/.local/share/scmusic/library.db
EOF

dpkg-deb --build --root-owner-group "$ROOT" "$PKG.deb" >/dev/null
echo "生成: $PKG.deb"
dpkg-deb -I "$PKG.deb" | head -20
