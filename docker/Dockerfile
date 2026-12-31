# Środowisko budowania wydań: pakiet .deb i AppImage na Ubuntu 26.04 LTS
# "resolute" (glibc 2.43, Qt 6.10, KDE Frameworks 6.24), najstarszym
# obsługiwanym systemie (do 0.7.1: Debian 13). Obraz zawiera tylko narzędzia;
# kod, cache i wyniki są montowane z hosta (patrz build-local.sh).
FROM ubuntu:26.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build extra-cmake-modules pkg-config git curl ca-certificates \
        xz-utils zstd file patchelf dpkg-dev fakeroot desktop-file-utils squashfs-tools appstream \
        qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-declarative-private-dev \
        qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools qt6-multimedia-dev qt6-wayland \
        qt6-image-formats-plugins qt6-svg-plugins qt6-xdgdesktopportal-platformtheme \
        libkirigami-dev libkf6notifications-dev libkf6statusnotifieritem-dev libkf6windowsystem-dev \
        libkf6dbusaddons-dev libkf6sonnet-dev libkf6prison-dev \
        qml6-module-org-kde-kirigami qml6-module-org-kde-prison qml6-module-org-kde-desktop \
        qml6-module-org-kde-sonnet qml6-module-qtquick qml6-module-qtquick-controls \
        qml6-module-qtquick-layouts qml6-module-qtquick-dialogs qml6-module-qtquick-window \
        qml6-module-qtquick-templates qml6-module-qtqml-workerscript qml6-module-qtmultimedia qml6-module-qt-labs-lottieqt \
        qml6-module-qt-labs-folderlistmodel qml6-module-qtquick-shapes qml6-module-qt5compat-graphicaleffects \
        sonnet6-plugins breeze-icon-theme libjpeg-dev libturbojpeg0-dev zlib1g-dev gperf libssl-dev \
        libavformat-dev libavcodec-dev libavfilter-dev libswresample-dev libavutil-dev \
        libvips-dev libheif-dev libgnutls28-dev nettle-dev libevent-dev libzstd-dev autoconf automake libtool \
    && rm -rf /var/lib/apt/lists/*

# Go z go.dev: demon wymaga nowszego niż golang-go z Ubuntu
ARG GO_VERSION=1.27.3
RUN curl -fsSL "https://go.dev/dl/go${GO_VERSION}.linux-amd64.tar.gz" | tar -xz -C /usr/local
ENV PATH=/usr/local/go/bin:$PATH

# statyczne abseil + protobuf (systemowe bywają za stare dla plików .proto demona)
COPY build-protobuf.sh /tmp/
RUN bash /tmp/build-protobuf.sh && rm -rf /tmp/build-protobuf.sh /tmp/protobuf-src

# TDLib dla Telegrama, statycznie (Ubuntu go nie ma)
COPY build-tdlib.sh /tmp/
RUN bash /tmp/build-tdlib.sh && rm -f /tmp/build-tdlib.sh

# FFmpeg dla aplikacji, statycznie (docker/build-ffmpeg.sh): pakiet .deb nie
# zależy od jednej wersji FFmpeg systemu (w następnych Ubuntu będzie inna)
RUN apt-get update && apt-get install -y --no-install-recommends \
        nasm libwebp-dev libva-dev libdrm-dev libvpl-dev libdav1d-dev \
    && rm -rf /var/lib/apt/lists/*
COPY build-ffmpeg.sh /tmp/
# (CODECS=source: Ubuntu nie ma libx264.a, więc x264 i libvpx budują się tu)
RUN CODECS=source bash /tmp/build-ffmpeg.sh && rm -f /tmp/build-ffmpeg.sh

# wtyczki libheif (HEIC przez libde265, AVIF przez dav1d) do AppImage'a: w
# systemie z .deb są pakietami systemu
RUN apt-get update && apt-get install -y --no-install-recommends \
        libheif-plugin-libde265 libheif-plugin-dav1d \
    && rm -rf /var/lib/apt/lists/*

# okno logowania Messengera i Instagrama (src/weblogin): QtWebEngine, w .deb
# z systemu, w AppImage'u dołączony razem z modułami NSS (libnss3)
RUN apt-get update && apt-get install -y --no-install-recommends \
        qt6-webengine-dev libnss3 \
    && rm -rf /var/lib/apt/lists/*

# ikony aplikacji w KDE (src/skins.cpp)
RUN apt-get update && apt-get install -y --no-install-recommends \
        libkf6iconthemes-dev \
    && rm -rf /var/lib/apt/lists/*

# narzędzia AppImage (uruchamiane bez FUSE: APPIMAGE_EXTRACT_AND_RUN=1)
RUN mkdir -p /opt/appimage && cd /opt/appimage \
    && for t in linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage \
                linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage \
                AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage; do \
           curl -fsSLO "https://github.com/$t"; done \
    && chmod +x *.AppImage
ENV PATH=/opt/appimage:$PATH

# libclang dla biblioteki Signala (packaging/libsignal.sh; Rust ma własny, w cache)
RUN apt-get update && apt-get install -y --no-install-recommends clang \
    && rm -rf /var/lib/apt/lists/*

# tłumaczenia samego Qt (OK, Anuluj), wbudowywane w program
RUN apt-get update && apt-get install -y --no-install-recommends qt6-translations-l10n \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
