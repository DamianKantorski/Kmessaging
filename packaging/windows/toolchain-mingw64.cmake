# Cross-building Kmessaging for Windows (x64) on Linux: GCC for MinGW-w64
# (UCRT, as MSYS2's UCRT64 libraries are built), with those libraries (Qt,
# KDE Frameworks, TDLib, ...) unpacked under MSYS2_ROOT by
# packaging/windows/build-windows.sh, and the build machine's Qt tools (moc,
# qmlcachegen, ...) of the same Qt version.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(MINGW_TRIPLE x86_64-w64-mingw32)
# libsession's dependency builds (autotools) take the target from this
set(ARCH_TRIPLET ${MINGW_TRIPLE})
set(CMAKE_C_COMPILER ${MINGW_TRIPLE}-gcc)
set(CMAKE_CXX_COMPILER ${MINGW_TRIPLE}-g++)
set(CMAKE_RC_COMPILER ${MINGW_TRIPLE}-windres)

if(NOT DEFINED MSYS2_ROOT)
    set(MSYS2_ROOT "$ENV{MSYS2_ROOT}")
endif()
if(NOT MSYS2_ROOT)
    set(MSYS2_ROOT /opt/msys2)
endif()
set(MSYS2_PREFIX ${MSYS2_ROOT}/ucrt64)

# libraries and CMake packages from the MSYS2 tree (and the compiler's own);
# programs from the build machine
set(CMAKE_FIND_ROOT_PATH ${MSYS2_PREFIX} /usr/${MINGW_TRIPLE})
set(CMAKE_PREFIX_PATH ${MSYS2_PREFIX})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Qt's tools run on the build machine
set(QT_HOST_PATH /usr CACHE PATH "")
set(QT_HOST_PATH_CMAKE_DIR /usr/lib/cmake CACHE PATH "")

# pkg-config: MSYS2's .pc files say prefix=/ucrt64
set(ENV{PKG_CONFIG_LIBDIR} ${MSYS2_PREFIX}/lib/pkgconfig:${MSYS2_PREFIX}/share/pkgconfig)
set(ENV{PKG_CONFIG_SYSROOT_DIR} ${MSYS2_ROOT})
set(ENV{PKG_CONFIG_PATH} "")
