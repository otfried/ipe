#!/bin/bash
# Build an AppImage of Ipe with linuxdeploy.
#
# Run this as root inside a container based on an old distribution, so that the
# AppImage works on as many systems as possible (the AppImage needs at least the
# glibc of the system it was built on):
#
#   podman run --rm -v "$PWD":/ipe docker.io/library/ubuntu:22.04 bash /ipe/appimage/build.sh
#
# The result is written to appimage/out.  LaTeX is not part of the AppImage;
# Ipe uses the LaTeX installation of the system it runs on.

set -euo pipefail

SRC="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$SRC/appimage/out"
WORK=/tmp/ipe-appimage
APPDIR="$WORK/AppDir"
ARCH="$(uname -m)"

LINUXDEPLOY=1-alpha-20250213-2
LINUXDEPLOY_QT=1-alpha-20250213-1
LINUXDEPLOY_APPIMAGE=continuous

export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends \
	ca-certificates curl file make g++-12 pkg-config patchelf desktop-file-utils \
	qt6-base-dev qt6-base-dev-tools qmake6 libqt6svg6 qt6-wayland \
	libfreetype6-dev libcairo2-dev libjpeg-dev libpng-dev \
	libgsl-dev libspiro-dev libqhull-dev libcurl4-openssl-dev \
	liblua5.4-dev lua5.4 \
	libgl1-mesa-dev libxkbcommon-x11-0 libfontconfig1 libglib2.0-0

IPEVERS="$(sed -n 's/^IPEVERS *= *//p' "$SRC/src/config.mak")"

rm -rf "$WORK"
mkdir -p "$WORK/tools" "$OUT"

# -------------------------------------------------------------------
# Compile Ipe with prefix /usr, and install it into the AppDir.
# Ipe finds its files relative to the executable (see relocateFolders
# in ipelib/ipeplatform.cpp), so the AppDir can be mounted anywhere.
# -------------------------------------------------------------------

export BUILDDIR="$WORK/build"
export IPEPREFIX=/usr
export IPEUI=QT
export IPECXX=g++-12
export IPEQVORONOI=1
export LUA_PACKAGE=lua5.4
export MOC=/usr/lib/qt6/libexec/moc
# Qt 6.2 of Ubuntu 22.04 does not come with pkg-config files
QT_INC="$(qmake6 -query QT_INSTALL_HEADERS)"
export QT_CFLAGS="-I$QT_INC -I$QT_INC/QtCore -I$QT_INC/QtGui -I$QT_INC/QtWidgets"
export QT_LIBS="-lQt6Widgets -lQt6Gui -lQt6Core"

make -C "$SRC/src" -j"$(nproc)"
make -C "$SRC/src" install INSTALL_ROOT="$APPDIR"

# -------------------------------------------------------------------
# Collect libraries with linuxdeploy
# -------------------------------------------------------------------

cd "$WORK/tools"
curl -fsSLO "https://github.com/linuxdeploy/linuxdeploy/releases/download/$LINUXDEPLOY/linuxdeploy-$ARCH.AppImage"
curl -fsSLO "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/$LINUXDEPLOY_QT/linuxdeploy-plugin-qt-$ARCH.AppImage"
curl -fsSLO "https://github.com/linuxdeploy/linuxdeploy-plugin-appimage/releases/download/$LINUXDEPLOY_APPIMAGE/linuxdeploy-plugin-appimage-$ARCH.AppImage"
chmod +x ./*.AppImage

# the container has no FUSE
export APPIMAGE_EXTRACT_AND_RUN=1
export PATH="$WORK/tools:$PATH"

export QMAKE=/usr/bin/qmake6
export EXTRA_PLATFORM_PLUGINS="libqwayland-generic.so;libqwayland-egl.so"
export DEPLOY_PLATFORM_THEMES=1
export LD_LIBRARY_PATH="$APPDIR/usr/lib"
export VERSION="$IPEVERS"
export LDAI_OUTPUT="$OUT/Ipe-$IPEVERS-$ARCH.AppImage"

cd "$WORK"
EXECUTABLES=()
for prog in ipe ipetoipe iperender ipescript ipe6upgrade ipeextract ipepresenter; do
    [ -x "$APPDIR/usr/bin/$prog" ] && EXECUTABLES+=(--executable "$APPDIR/usr/bin/$prog")
done

linuxdeploy-"$ARCH".AppImage --appdir "$APPDIR" \
	"${EXECUTABLES[@]}" \
	--library "$APPDIR/usr/lib/ipe/$IPEVERS/ipelets/qvoronoi.so" \
	--desktop-file "$APPDIR/usr/share/applications/org.otfried.Ipe.desktop" \
	--icon-file "$SRC/artwork/hicolor/256x256/apps/org.otfried.Ipe.png" \
	--icon-filename org.otfried.Ipe \
	--custom-apprun "$SRC/appimage/AppRun" \
	--plugin qt \
	--output appimage

echo "Created $LDAI_OUTPUT"
