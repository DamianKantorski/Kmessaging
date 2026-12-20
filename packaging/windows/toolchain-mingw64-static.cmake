# Cross-building for Windows (x64) on Linux, fully static: GCC for MinGW-w64
# (UCRT) with MSYS2's static Qt (qt6-static), MSYS2's static libraries and
# those packaging/windows/build-static.sh built into KMSTATIC_PREFIX; the
# build machine's Qt tools (moc, qmlcachegen, ...) of the same Qt version.
# One .exe: libstdc++, libgcc and winpthread linked in too.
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
if(NOT DEFINED KMSTATIC_PREFIX)
    set(KMSTATIC_PREFIX "$ENV{KMSTATIC_PREFIX}")
endif()
if(NOT KMSTATIC_PREFIX)
    set(KMSTATIC_PREFIX /opt/kmstatic)
endif()
set(KMESSAGING_WINDOWS_STATIC ON CACHE BOOL "" FORCE)

# static libraries only, ours first, then Qt's, then MSYS2's
set(CMAKE_FIND_ROOT_PATH ${KMSTATIC_PREFIX} ${MSYS2_PREFIX}/qt6-static ${MSYS2_PREFIX} /usr/${MINGW_TRIPLE})
set(CMAKE_PREFIX_PATH ${KMSTATIC_PREFIX} ${MSYS2_PREFIX}/qt6-static ${MSYS2_PREFIX})
set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
# (the platform files set them again in project(): once more after it)
set(CMAKE_PROJECT_INCLUDE ${CMAKE_CURRENT_LIST_DIR}/static-suffixes.cmake)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "")

# libraries named bare by the static packages (Qt's -lsharpyuv, ...): found here
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static -static-libgcc -static-libstdc++ -L${KMSTATIC_PREFIX}/lib -L${MSYS2_PREFIX}/qt6-static/lib -L${MSYS2_PREFIX}/lib")
# GLib (under libvips) linked in: its headers must not ask for a DLL
set(_glib_static "-DGLIB_STATIC_COMPILATION -DGOBJECT_STATIC_COMPILATION -DGIO_STATIC_COMPILATION -DGMODULE_STATIC_COMPILATION")
set(CMAKE_C_FLAGS_INIT "${_glib_static}")
set(CMAKE_CXX_FLAGS_INIT "${_glib_static}")

# Qt's tools run on the build machine
set(QT_HOST_PATH /usr CACHE PATH "")
set(QT_HOST_PATH_CMAKE_DIR /usr/lib/cmake CACHE PATH "")

# pkg-config: both trees, --static (packaging/windows/pkg-config-static)
set(PKG_CONFIG_EXECUTABLE ${CMAKE_CURRENT_LIST_DIR}/pkg-config-static CACHE FILEPATH "")
set(ENV{KMSTATIC_PREFIX} ${KMSTATIC_PREFIX})
set(ENV{MSYS2_ROOT} ${MSYS2_ROOT})

# Qt Multimedia's FFmpeg backend (built against build-static.sh's FFmpeg)
# finds it again through Qt's FindFFmpeg
set(FFMPEG_DIR ${KMSTATIC_PREFIX} CACHE PATH "")
list(APPEND CMAKE_MODULE_PATH ${MSYS2_PREFIX}/qt6-static/lib/cmake/Qt6)

# OpenSSL's libcrypto (update signatures; MSYS2's static archive)
set(OPENSSL_USE_STATIC_LIBS TRUE)
set(OPENSSL_ROOT_DIR ${MSYS2_PREFIX})
