cmake_minimum_required(VERSION 3.24)
project(kmessaging VERSION 0.11.2 LANGUAGES CXX)

# The flavour: the development line (branch dev, default ON there) builds
# kmessaging-dev, with its own binary, desktop entry, icon, notifications and
# bridge's data (kmessaging-dev-bridged, with accounts of its own); the stable
# line (branch main, default OFF) kmessaging. The two packages install side
# by side. They share the settings and the D-Bus name (Telegram's and
# Session's accounts are apart too: src/accountdirs.h), so
# the two apps never run at once. The packaging
# (packaging/arch/PKGBUILD, build-local.sh) follows this default: it is the
# one line the two branches keep different.
option(KMESSAGING_DEV "Build the development flavour (kmessaging-dev)" OFF)
if(KMESSAGING_DEV)
    set(KM_EXE kmessaging-dev)
    # the bridge's data, its own beside the stable app's (named after the
    # daemon it was until 0.9)
    set(KM_BRIDGED kmessaging-dev-bridged)
    set(KM_OTHER_BRIDGED kmessaging-bridged)
    set(KM_APPID io.github.damiankantorski.kmessaging-dev)
    set(KM_DISPLAY "Kmessaging dev")
    # the release files' name (Kmessaging-dev-<version>-…) and the Windows
    # update service's
    set(KM_PACKAGE_BASE Kmessaging-dev)
    set(KM_UPDATE_SERVICE KmessagingDevUpdate)
else()
    set(KM_EXE kmessaging)
    set(KM_BRIDGED kmessaging-bridged)
    set(KM_OTHER_BRIDGED kmessaging-dev-bridged)
    set(KM_APPID io.github.damiankantorski.kmessaging)
    set(KM_DISPLAY "Kmessaging")
    set(KM_PACKAGE_BASE Kmessaging)
    set(KM_UPDATE_SERVICE KmessagingUpdate)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)

# Windows (packaging/windows, cross-built from Linux, one static .exe): no
# D-Bus; one instance through a local socket instead of KDBusService, and
# Qt's tray icon and its messages instead of KStatusNotifierItem and
# KNotifications. No Breeze icons (20 MB): the app's own have all it asks for
# (tools/make-icons.py)
if(WIN32)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Qml Quick QuickControls2 Network Multimedia LinguistTools)
    find_package(KF6 6.3 REQUIRED COMPONENTS Kirigami Sonnet Config Prison)
elseif(ANDROID)
    # (android/build.sh) no Widgets, no D-Bus; the system's side is Java's
    # (android/app/java)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Network Multimedia Svg LinguistTools CorePrivate QuickPrivate)
    find_package(KF6 6.3 REQUIRED COMPONENTS Kirigami Prison)
else()
    find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Qml Quick QuickControls2 Network DBus Multimedia LinguistTools)
    find_package(KF6 6.0 REQUIRED COMPONENTS Kirigami IconThemes Notifications StatusNotifierItem WindowSystem DBusAddons)
endif()
find_package(Protobuf CONFIG REQUIRED)
# cross-building: the protobuf found is the target's (protoc.exe); the code is
# made by the build machine's protoc, given here (the same version, or older)
set(KMESSAGING_HOST_PROTOC "" CACHE FILEPATH "protoc of the build machine, when cross-building")
if(CMAKE_CROSSCOMPILING AND KMESSAGING_HOST_PROTOC)
    if(NOT TARGET protobuf::protoc)
        # (the target's protobuf was built without one)
        add_executable(protobuf::protoc IMPORTED)
    endif()
    set_target_properties(protobuf::protoc PROPERTIES
        IMPORTED_LOCATION "${KMESSAGING_HOST_PROTOC}"
        IMPORTED_LOCATION_RELEASE "${KMESSAGING_HOST_PROTOC}"
        IMPORTED_LOCATION_NOCONFIG "${KMESSAGING_HOST_PROTOC}")
endif()
# Telegram: TDLib, through its JSON interface (libtdjson); the release
# packages link it statically (docker/build-tdlib.sh, packaging/arch/PKGBUILD)
# (TDLib's version file takes only its exact version, so the minimum is checked here)
find_package(Td REQUIRED)
if(KMESSAGING_WINDOWS_STATIC)
    # MSYS2's protobuf and abseil packages describe their DLLs: their
    # static archives instead (TDLib's static targets need nothing)
    include(packaging/windows/static-imports.cmake)
    # (and Qt's harfbuzz, which MSYS2's package gives as its DLL)
    km_link_statically(protobuf::libprotobuf protobuf::libprotobuf-lite harfbuzz::harfbuzz)
endif()
# .tgs stickers are gzipped JSON
find_package(ZLIB REQUIRED)
# FFmpeg's libraries: the outbox's videos, animated stickers, voice waveforms
# (src/media.cpp); no ffmpeg program needed
find_package(PkgConfig REQUIRED)
pkg_check_modules(KMESSAGING_FFMPEG REQUIRED IMPORTED_TARGET
    libavformat>=61 libavcodec>=61 libavfilter>=10 libavutil>=59 libswresample>=5)
# linked in (the .deb and the AppImage: docker/build-ffmpeg.sh's static build
# in /opt/ffmpeg, first in PKG_CONFIG_PATH), so the package does not depend
# on one version of the system's FFmpeg; its link flags as pkg-config
# --static gives them, its own folder first (with the codec libraries'
# static archives in it)
option(KMESSAGING_FFMPEG_STATIC "Link FFmpeg's static libraries (pkg-config --static)" OFF)
if(KMESSAGING_FFMPEG_STATIC AND NOT WIN32)
    # looked up again on every configure, under a name of its own: pkg-config's
    # answer is cached, and a build folder that once found the system's
    # FFmpeg would keep it (with all its codec libraries on the link line)
    unset(__pkg_config_checked_KM_FFMPEG_ST CACHE)
    pkg_check_modules(KM_FFMPEG_ST REQUIRED
        libavformat>=61 libavcodec>=61 libavfilter>=10 libavutil>=59 libswresample>=5)
    if(NOT KM_FFMPEG_ST_libavcodec_PREFIX OR KM_FFMPEG_ST_libavcodec_PREFIX MATCHES "^/usr/?$")
        message(FATAL_ERROR "KMESSAGING_FFMPEG_STATIC: pkg-config found the system's FFmpeg "
            "(${KM_FFMPEG_ST_libavcodec_PREFIX}), not the static build: put its lib/pkgconfig "
            "first in PKG_CONFIG_PATH (/opt/ffmpeg from docker/build-ffmpeg.sh)")
    endif()
    add_library(km_ffmpeg INTERFACE)
    target_include_directories(km_ffmpeg SYSTEM BEFORE INTERFACE ${KM_FFMPEG_ST_STATIC_INCLUDE_DIRS})
    target_compile_options(km_ffmpeg INTERFACE ${KM_FFMPEG_ST_STATIC_CFLAGS_OTHER})
    target_link_libraries(km_ffmpeg INTERFACE ${KM_FFMPEG_ST_STATIC_LDFLAGS})
    message(STATUS "FFmpeg: static from ${KM_FFMPEG_ST_libavcodec_PREFIX}, libavcodec ${KM_FFMPEG_ST_libavcodec_VERSION}")
    set(KM_FFMPEG km_ffmpeg)
else()
    set(KM_FFMPEG PkgConfig::KMESSAGING_FFMPEG)
endif()
if(Td_VERSION VERSION_LESS 1.8.30)
    message(FATAL_ERROR "TDLib ${Td_VERSION} is too old, 1.8.30 or newer is needed")
endif()
option(KMESSAGING_TDLIB_STATIC "Link TDLib statically (Td::TdJsonStatic)" OFF)

# the Arch package: what libraries can go in, go in. A library's name (its
# SONAME) changes with an update there, some with every one (spdlog, ngtcp2),
# and the installed app no longer starts. Left to the system: Qt and KDE's
# frameworks, the C and C++ runtimes, zlib and glib (Qt has them loaded
# already), libva and libdrm (they belong with the graphics drivers), libvips
# and libheif (dozens of codec libraries of the system's own, under names
# that have stayed for years)
option(KMESSAGING_STATIC_DEPS "Build in OpenSSL and what Session needs (libsession's own static builds)" OFF)

# the key Telegram gives an app at my.telegram.org; without one built in, the
# login page asks for it (or KMESSAGING_TG_API_ID / _HASH in the environment)
set(KMESSAGING_TG_API_ID "" CACHE STRING "Telegram api_id built into the app")
set(KMESSAGING_TG_API_HASH "" CACHE STRING "Telegram api_hash built into the app")
# Without -D options the key comes from the environment at configure time, or
# from telegram-api.conf in the source tree (not in git):
#   api_id=1234567
#   api_hash=0123456789abcdef0123456789abcdef
set(_tg_id "${KMESSAGING_TG_API_ID}")
set(_tg_hash "${KMESSAGING_TG_API_HASH}")
if(NOT _tg_id AND DEFINED ENV{KMESSAGING_TG_API_ID})
    set(_tg_id "$ENV{KMESSAGING_TG_API_ID}")
    set(_tg_hash "$ENV{KMESSAGING_TG_API_HASH}")
endif()
if(NOT _tg_id AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/telegram-api.conf")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS telegram-api.conf)
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/telegram-api.conf" _tg_lines)
    foreach(_l IN LISTS _tg_lines)
        if(_l MATCHES "^[ \t]*api_id[ \t]*=[ \t]*([0-9]+)")
            set(_tg_id "${CMAKE_MATCH_1}")
        elseif(_l MATCHES "^[ \t]*api_hash[ \t]*=[ \t]*([0-9a-fA-F]+)")
            set(_tg_hash "${CMAKE_MATCH_1}")
        endif()
    endforeach()
endif()
if(_tg_id OR _tg_hash)
    if(NOT _tg_id MATCHES "^[0-9]+$" OR NOT _tg_hash MATCHES "^[0-9a-fA-F]+$")
        message(FATAL_ERROR "Telegram api_id must be a number and api_hash hex")
    endif()
    message(STATUS "Telegram: api_id ${_tg_id} built in, no key needed at login")
else()
    message(STATUS "Telegram: no api_id built in, the login page will ask for one")
endif()

qt_standard_project_setup(REQUIRES 6.6)

# --- the whatevr protocol (proto/ is a copy of whatevr's proto/, BSD-3-Clause)
file(GLOB WHATEVR_PROTOS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/proto/whatevr/v2/*.proto)
add_library(whatevr_proto STATIC ${WHATEVR_PROTOS})
target_link_libraries(whatevr_proto PUBLIC protobuf::libprotobuf)
set(PROTO_OUT ${CMAKE_CURRENT_BINARY_DIR}/proto)
file(MAKE_DIRECTORY ${PROTO_OUT})
target_include_directories(whatevr_proto PUBLIC ${PROTO_OUT})
protobuf_generate(TARGET whatevr_proto LANGUAGE cpp
                  IMPORT_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/proto
                  PROTOC_OUT_DIR ${PROTO_OUT})
set_target_properties(whatevr_proto PROPERTIES POSITION_INDEPENDENT_CODE ON)

# --- Session: libsession-util, built from its source tree into the app, as
# TDLib is linked in. packaging/libsession.sh fetches the tree (the commit we
# build with, its submodules, our patches): by itself into the build folder,
# or give one made before with KMESSAGING_LIBSESSION_SOURCE. Without Session
# (KMESSAGING_SESSION off) the app has no Session tab.
option(KMESSAGING_SESSION "Session through libsession-util" ON)
set(KMESSAGING_LIBSESSION_SOURCE "" CACHE PATH "libsession-util's source tree, from packaging/libsession.sh")
if(KMESSAGING_SESSION)
    set(_ls "${KMESSAGING_LIBSESSION_SOURCE}")
    if(NOT _ls)
        set(_ls "${CMAKE_BINARY_DIR}/libsession-src")
        execute_process(COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/libsession.sh" "${_ls}"
                        RESULT_VARIABLE _rc OUTPUT_QUIET)
        if(_rc)
            message(FATAL_ERROR "Session: packaging/libsession.sh could not fetch libsession-util "
                "(or configure with -DKMESSAGING_SESSION=OFF)")
        endif()
    endif()
    if(NOT EXISTS "${_ls}/CMakeLists.txt")
        message(FATAL_ERROR "Session: no libsession-util in ${_ls} (packaging/libsession.sh <folder>)")
    endif()
    # its protobuf code made by the protoc of the app's protobuf: the code in
    # its tree is for protobuf 3.21's headers only
    get_target_property(_protoc protobuf::protoc IMPORTED_LOCATION_RELEASE)
    if(NOT _protoc)
        get_target_property(_protoc protobuf::protoc IMPORTED_LOCATION_NOCONFIG)
    endif()
    if(NOT _protoc)
        get_target_property(_protoc protobuf::protoc LOCATION)
    endif()
    execute_process(COMMAND "${_protoc}" --version OUTPUT_VARIABLE _protoc_version OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(_stamp "${_ls}/proto/.kmessaging-protoc")
    set(_made "")
    if(EXISTS "${_stamp}")
        file(READ "${_stamp}" _made)
    endif()
    if(NOT _made STREQUAL _protoc_version)
        execute_process(COMMAND "${_protoc}" --cpp_out=. SessionProtos.proto WebSocketResources.proto
                        WORKING_DIRECTORY "${_ls}/proto" RESULT_VARIABLE _rc)
        if(_rc)
            message(FATAL_ERROR "Session: ${_protoc} could not make libsession-util's protobuf code")
        endif()
        file(WRITE "${_stamp}" "${_protoc_version}")
    endif()
    # the system's libraries where it has them (vips, gnutls, ngtcp2,
    # protobuf: the app's own); what it lacks, built in
    # (libsession builds every dependency itself when static, glib among
    # them: a second glib beside Qt's in one process)
    set(BUILD_STATIC_DEPS OFF CACHE BOOL "" FORCE)
    set(WITH_TESTS OFF CACHE BOOL "" FORCE)
    set(LIBSESSION_INSTALL OFF CACHE BOOL "" FORCE)
    set(USE_LTO OFF CACHE BOOL "")
    set(SESSION_ENABLE_JPEGLI OFF CACHE BOOL "")
    set(BUILD_STATIC_sqlite3mc ON CACHE BOOL "")
    # static, into the app (its fmt and spdlog too), and no Qt in there: no moc
    set(BUILD_SHARED_LIBS OFF)
    set(CMAKE_AUTOMOC OFF)
    set(CMAKE_AUTOUIC OFF)
    set(CMAKE_AUTORCC OFF)
    if(WIN32)
        # session-router links statically on Windows, as the whole app does
        # (MSYS2's static gnutls, ngtcp2, sodium..., with what they need from
        # pkg-config --static)
        set(STATIC_LINK ON CACHE BOOL "" FORCE)
        set(STATIC_LIBSTD ON CACHE BOOL "" FORCE)
    endif()
    if(ANDROID)
        # Android has none of them, and no glib but this one (Qt has its own
        # event loop there): libsession builds all of it. Not LTO's halfway
        # code, which the app's own link would have to finish each time
        set(BUILD_STATIC_DEPS ON CACHE BOOL "" FORCE)
        set(SESSIONDEPS_LTO OFF CACHE BOOL "" FORCE)
        # it compiles them for Android 6 whatever the app is for, which has no
        # iconv yet; its own check looks at the app's Android, which does
        set(_sdep_libc_has_iconv OFF CACHE INTERNAL "")
        # its makers' copies of the sources first: the authors' own servers
        # drop a version once there is a newer one (each is checked by its sum)
        set(LOCAL_MIRROR https://builds.session.codes/deps CACHE STRING "" FORCE)
        # for those built with CMake: the NDK's toolchain, not Qt's around it
        set(_km_toolchain "${CMAKE_TOOLCHAIN_FILE}")
        set(CMAKE_TOOLCHAIN_FILE "${ANDROID_NDK_ROOT}/build/cmake/android.toolchain.cmake")
    endif()
    # fmt and spdlog: always libsession's own (the system's, where it had
    # them, were linked as shared libraries no package named)
    set(DEPS_FORCE_liboxen-logging_SUBMODULE ON CACHE BOOL "" FORCE)
    if(KMESSAGING_STATIC_DEPS)
        foreach(_dep libutf8proc libsodium libzstd libevent_core libngtcp2 gnutls nettle gmp
                libidn2 libunistring libtasn1)
            set(BUILD_STATIC_${_dep} ON CACHE BOOL "" FORCE)
        endforeach()
        # the machine their configure scripts are told they are on: GMP's,
        # left to look for itself, takes assembly for this very processor
        # (Debian's CMake sets this by itself)
        if(NOT CMAKE_LIBRARY_ARCHITECTURE)
            set(CMAKE_LIBRARY_ARCHITECTURE "${CMAKE_SYSTEM_PROCESSOR}-pc-linux-gnu")
            set(_km_arch_set ON)
        endif()
    endif()
    add_subdirectory("${_ls}" libsession EXCLUDE_FROM_ALL SYSTEM)
    if(_km_arch_set)
        unset(CMAKE_LIBRARY_ARCHITECTURE)
    endif()
    if(ANDROID)
        set(CMAKE_TOOLCHAIN_FILE "${_km_toolchain}")
    endif()
    unset(BUILD_SHARED_LIBS)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTOUIC ON)
    set(CMAKE_AUTORCC ON)
    message(STATUS "Session: libsession-util from ${_ls}, protobuf code by ${_protoc_version}")
else()
    message(STATUS "Session: off")
endif()

# --- updates (Windows install, AppImage): the key their signatures are
# checked with, packaging/update-pubkey.txt (packaging/update-key.sh makes the
# pair once; release.sh signs with the private half). Without it the app
# does not update itself.
# (Windows: MSYS2's static libcrypto; set here, not in the toolchain file,
# which the Docker image's static libraries are built with: a change there
# would rebuild them all)
if(KMESSAGING_WINDOWS_STATIC)
    set(OPENSSL_USE_STATIC_LIBS TRUE)
    set(OPENSSL_ROOT_DIR ${MSYS2_PREFIX})
endif()
if(KMESSAGING_STATIC_DEPS)
    # docker/build-static-libs.sh's, by OPENSSL_ROOT_DIR
    set(OPENSSL_USE_STATIC_LIBS TRUE)
endif()
find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)
set(KM_UPDATE_PUBKEY "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/update-pubkey.txt")
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/update-pubkey.txt" _km_key REGEX "^[A-Za-z0-9+/]+=*$")
    if(_km_key)
        list(GET _km_key 0 KM_UPDATE_PUBKEY)
    endif()
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/update-pubkey.txt")
if(KM_UPDATE_PUBKEY)
    message(STATUS "Updates: signed by the key in packaging/update-pubkey.txt")
else()
    message(STATUS "Updates: off (no key in packaging/update-pubkey.txt)")
endif()
add_library(kmupdatesig STATIC src/update/updatesig.h src/update/updatesig.cpp)
target_link_libraries(kmupdatesig PUBLIC OpenSSL::Crypto)
target_include_directories(kmupdatesig PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/update)
set_target_properties(kmupdatesig PROPERTIES AUTOMOC OFF)
if(KM_UPDATE_PUBKEY)
    target_compile_definitions(kmupdatesig PRIVATE KMESSAGING_UPDATE_PUBKEY="${KM_UPDATE_PUBKEY}")
endif()
if(WIN32)
    # the update service (src/update/updateservice.cpp): beside the app,
    # registered by the installer
    add_executable(kmupdateservice src/update/updateservice.cpp
        src/update/progresswindow.h src/update/progresswindow.cpp)
    set_target_properties(kmupdateservice PROPERTIES OUTPUT_NAME ${KM_EXE}-update AUTOMOC OFF)
    target_compile_definitions(kmupdateservice PRIVATE KMESSAGING_VERSION="${PROJECT_VERSION}"
        KMESSAGING_EXE="${KM_EXE}" KMESSAGING_DISPLAY="${KM_DISPLAY}" KMESSAGING_PACKAGE_BASE="${KM_PACKAGE_BASE}"
        KMESSAGING_UPDATE_SERVICE="${KM_UPDATE_SERVICE}" UNICODE _UNICODE)
    if(KMESSAGING_DEV)
        target_compile_definitions(kmupdateservice PRIVATE KMESSAGING_IS_DEV)
    endif()
    target_link_options(kmupdateservice PRIVATE -municode)
    target_link_libraries(kmupdateservice PRIVATE kmupdatesig wtsapi32 userenv advapi32 version gdi32 dwmapi)
elseif(KM_UPDATE_PUBKEY AND NOT ANDROID)
    # what installs an update of the .deb and Arch packages, as root
    # (src/update/packageupdate.cpp), and the password question before it
    set(KM_PACKAGE_UPDATE "${CMAKE_INSTALL_PREFIX}/lib/${KM_EXE}/package-update")
    add_executable(kmpackageupdate src/update/packageupdate.cpp)
    set_target_properties(kmpackageupdate PROPERTIES OUTPUT_NAME package-update AUTOMOC OFF)
    target_compile_definitions(kmpackageupdate PRIVATE KMESSAGING_VERSION="${PROJECT_VERSION}" KMESSAGING_EXE="${KM_EXE}")
    target_link_libraries(kmpackageupdate PRIVATE kmupdatesig)
    install(TARGETS kmpackageupdate RUNTIME DESTINATION lib/${KM_EXE})
    configure_file(packaging/kmessaging.policy.in ${CMAKE_CURRENT_BINARY_DIR}/io.github.damiankantorski.${KM_EXE}.policy @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/io.github.damiankantorski.${KM_EXE}.policy DESTINATION share/polkit-1/actions)
endif()

# --- the login window of the Messenger and Instagram bridges
# (src/weblogin/request.h): a program of its own beside the app, on
# QtWebEngine; on Windows on WebView2 (Android: LoginActivity.java)
if(ANDROID)
elseif(WIN32)
    add_executable(kmweblogin WIN32 src/weblogin/request.h src/weblogin/weblogin_win.cpp)
    target_compile_definitions(kmweblogin PRIVATE UNICODE _UNICODE)
    set(KMESSAGING_WEBVIEW2_DIR /opt/webview2 CACHE PATH "WebView2.h (docker/Dockerfile.windows)")
    target_include_directories(kmweblogin SYSTEM PRIVATE ${KMESSAGING_WEBVIEW2_DIR})
    target_link_options(kmweblogin PRIVATE -municode)
    target_link_libraries(kmweblogin PRIVATE ole32 user32)
else()
    find_package(Qt6 6.7 REQUIRED COMPONENTS WebEngineWidgets)
    add_executable(kmweblogin src/weblogin/request.h src/weblogin/weblogin_qt.cpp)
    target_compile_definitions(kmweblogin PRIVATE KMESSAGING_APPID="${KM_APPID}")
    target_link_libraries(kmweblogin PRIVATE Qt6::Widgets Qt6::Network Qt6::WebEngineWidgets)
    install(TARGETS kmweblogin ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
endif()
if(TARGET kmweblogin)
    set_target_properties(kmweblogin PROPERTIES OUTPUT_NAME ${KM_EXE}-weblogin AUTOMOC OFF)
endif()

# --- the core: the networks, their data, what is sent and shown, apart from any
# desktop. It has no Qt Widgets, no D-Bus and nothing of KDE's: what it needs of
# the system it asks through src/platform.h. The app's QML module takes its
# types in (IMPORTS), so the QML knows only "Kmessaging".
qt_add_library(kmcore STATIC)
target_compile_definitions(kmcore PUBLIC KMESSAGING_VERSION="${PROJECT_VERSION}"
    KMESSAGING_EXE="${KM_EXE}" KMESSAGING_BRIDGED="${KM_BRIDGED}" KMESSAGING_OTHER_BRIDGED="${KM_OTHER_BRIDGED}" KMESSAGING_APPID="${KM_APPID}" KMESSAGING_DISPLAY="${KM_DISPLAY}"
    KMESSAGING_PACKAGE_BASE="${KM_PACKAGE_BASE}" KMESSAGING_UPDATE_SERVICE="${KM_UPDATE_SERVICE}"
    KMESSAGING_PACKAGE_UPDATE="${KM_PACKAGE_UPDATE}")
if(KMESSAGING_DEV)
    target_compile_definitions(kmcore PUBLIC KMESSAGING_IS_DEV)
endif()
# the app's own code in src/, each protocol's in a folder of its own:
# src/telegram (TDLib), src/bridge (the library from bridged/), src/session (libsession)
target_include_directories(kmcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/telegram ${CMAKE_CURRENT_SOURCE_DIR}/src/bridge
    ${CMAKE_CURRENT_SOURCE_DIR}/src/session ${CMAKE_CURRENT_SOURCE_DIR}/src/linked ${CMAKE_CURRENT_SOURCE_DIR}/src/links
    ${CMAKE_CURRENT_SOURCE_DIR}/bridged/cmd/libkmbridge)

qt_add_qml_module(kmcore
    URI Kmessaging.Core
    VERSION 1.0
    NO_PLUGIN
    SOURCES
        src/platform.h src/platform.cpp
        src/view.h src/view.cpp
        src/messagegroups.h src/messagegroups.cpp
        src/workspace.h src/workspace.cpp
        src/settings.h src/settings.cpp
        src/emojimodel.h src/emojimodel.cpp
        src/emojifont.h src/emojifont.cpp
        src/outbox.h src/outbox.cpp src/albums.h src/openable.h
        src/links/sealed.h src/links/sealed.cpp
        src/links/filelinks.h src/links/filelinks.cpp
        src/media.h src/media.cpp
        src/linkpreviews.h src/linkpreviews.cpp
        src/privatefiles.h src/privatefiles.cpp
        src/keywallet.h src/keywallet.cpp
        src/dbcopies.h src/dbcopies.cpp
        src/accountdirs.h src/accountdirs.cpp
        src/migrations.h src/migrations.cpp
        src/bridge/cookies.h src/bridge/cookies.cpp
        src/bridge/bridge.h src/bridge/bridge.cpp src/bridge/bridge_l10n.inc
        src/voicerecorder.h src/voicerecorder.cpp
        src/thumbnails.h src/thumbnails.cpp
        src/movingpicture.h src/movingpicture.cpp
        src/pbconvert.h src/pbconvert.cpp
        src/service.h src/service.cpp src/chatfilter.h
        src/storage.h src/storage.cpp
        src/session/session.h src/session/session.cpp
        src/linked/linkedchats.h src/linked/linkedchats.cpp
        src/linked/merge.h src/linked/merge.cpp
        src/linked/groups.h src/linked/groups.cpp
        src/telegram/telegram.h src/telegram/telegram_p.h src/telegram/telegram.cpp
        src/telegram/telegram_auth.cpp src/telegram/telegram_chats.cpp src/telegram/telegram_files.cpp
        src/telegram/telegram_messages.cpp src/telegram/telegram_views.cpp src/telegram/telegram_methods.cpp
        src/stickers.h src/stickers.cpp
        src/emotes.h src/emotes.cpp
        src/waveforms.h src/waveforms.cpp
        src/videoposters.h src/videoposters.cpp
        src/zip.h src/zip.cpp
        src/audiodevices.h src/audiodevices.cpp
)
target_link_libraries(kmcore PUBLIC
    whatevr_proto
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Network Qt6::Multimedia
    ZLIB::ZLIB
    OpenSSL::Crypto
    ${KM_FFMPEG}
)

# --- the app
qt_add_executable(kmessaging src/main.cpp)
set_target_properties(kmessaging PROPERTIES OUTPUT_NAME ${KM_EXE})

if(ANDROID)
    # the parts of the app that are a system's own
    set(KM_APP_SYSTEM src/desktop_android.cpp src/androidplatform.h src/androidplatform.cpp
        src/androidheif.cpp)
    # a plugin of Qt's, built in (Q_IMPORT_PLUGIN in androidplatform.cpp)
    set_source_files_properties(src/androidheif.cpp PROPERTIES COMPILE_DEFINITIONS QT_STATICPLUGIN)
    target_link_libraries(kmessaging PRIVATE jnigraphics)
else()
    set(KM_APP_SYSTEM src/autostart.h src/autostart.cpp src/desktop_tray.cpp src/desktopplatform.h src/desktopplatform.cpp
        src/bridge/olddaemon.h src/bridge/olddaemon.cpp)
endif()
set_source_files_properties(qml/Motion.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(kmessaging
    URI Kmessaging
    VERSION 1.0
    IMPORTS Kmessaging.Core
    SOURCES
        src/desktop.h src/desktop.cpp
        ${KM_APP_SYSTEM}
        src/applog.h src/applog.cpp
        src/memorylog.h src/memorylog.cpp
        src/bugreport.h src/bugreport.cpp
        src/crashwatch.h src/crashwatch.cpp
        src/crashreport.h src/crashreport.cpp
        src/report/redact.h src/report/redact.cpp
        src/report/seal.h src/report/seal.cpp
        src/updater.h src/updater.cpp
        src/update/folderupdate.h src/update/folderupdate.cpp
        src/sounds.h src/sounds.cpp
        src/skins.h src/skins.cpp
        src/windowsstyle.h
        src/skinscheme.h src/skinscheme.cpp
    QML_FILES
        qml/Main.qml
        qml/AppWindow.qml
        qml/KeyboardSpace.qml
        qml/PhoneBar.qml
        qml/PhoneLayout.qml
        qml/Motion.qml
        qml/PageTurn.qml
        qml/LookFade.qml
        qml/OnDemand.qml
        qml/DialogLook.qml
        qml/DialogBox.qml
        qml/PromptBox.qml
        qml/ZoomPane.qml
        qml/SectionTitle.qml
        qml/SectionLine.qml
        qml/ChatListPane.qml
        qml/ChatPane.qml
        qml/WorkspaceView.qml
        qml/SettingsWindow.qml
        qml/BugReportWindow.qml
        qml/CrashWindow.qml
        qml/LinkedChatsWindow.qml
        qml/EmojiPicker.qml
        qml/StickerPicker.qml
        qml/ForwardDialog.qml
        qml/EmojiHints.qml
        qml/TabItem.qml
        qml/MessageDelegate.qml
        qml/MediaBox.qml
        qml/QuotePicture.qml
        qml/AlbumGrid.qml
        qml/LottieSticker.qml
        qml/ScaledMenu.qml
        qml/ChatLists.qml
        qml/RowTint.qml
        qml/ProgressLine.qml
        qml/DustEffect.qml
        qml/ThinScrollBar.qml
        qml/ServiceRail.qml
        qml/NetworkIcon.qml
        qml/TelegramLoginPage.qml
        qml/BridgeLoginPage.qml
        qml/BridgeAccountsDialog.qml
        qml/BridgeNewChatDialog.qml
        qml/SearchingIndicator.qml
        qml/QuietSearchField.qml
        qml/ReactionBar.qml
        qml/Composer.qml
        qml/MediaViewer.qml
        qml/VideoPane.qml
        qml/AudioPlayer.qml
        qml/AudioPage.qml
        qml/Avatar.qml
        qml/TelegramNewChatDialog.qml
        qml/SessionLoginPage.qml
        qml/DatabaseStatePage.qml
        qml/SkinEditor.qml
        qml/SkinPreview.qml
        qml/ColorMixer.qml
        qml/SessionNewChatDialog.qml
        qml/Helpers.js
)

# chat wallpapers and the emoji data, compiled in
qt_add_resources(kmessaging "backgrounds"
    PREFIX "/backgrounds"
    BASE assets/backgrounds
    FILES assets/backgrounds/blekitny.jpg assets/backgrounds/mietowy.jpg
          assets/backgrounds/grafitowy.jpg assets/backgrounds/gory.jpg
)
# the icons, light and dark (tools/make-icons.py makes them; :/icons is where
# Qt looks for themes by itself)
file(GLOB_RECURSE KM_ICONS CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/kmessaging-*/*)
qt_add_resources(kmessaging "icons"
    PREFIX "/icons"
    BASE assets/icons
    FILES ${KM_ICONS}
)
# the app's own emoji (tools/make-emoji-font.py), where Qt can use them
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.9)
    qt_add_resources(kmessaging "emoji-font"
        PREFIX "/emoji-font"
        BASE assets/emoji-font
        FILES assets/emoji-font/FluentEmoji.ttf
        OPTIONS -no-compress
    )
    file(SHA256 ${CMAKE_CURRENT_SOURCE_DIR}/assets/emoji-font/FluentEmoji.ttf KM_EMOJI_HASH)
    string(SUBSTRING "${KM_EMOJI_HASH}" 0 16 KM_EMOJI_HASH)
    target_compile_definitions(kmcore PUBLIC KMESSAGING_OWN_EMOJI KMESSAGING_EMOJI_HASH="${KM_EMOJI_HASH}")
endif()
if(ANDROID)
    # (tools/make-letters-font.sh)
    qt_add_resources(kmessaging "letters-font" PREFIX "/letters-font" BASE assets/letters-font
        FILES assets/letters-font/KmessagingLetters.ttf)
endif()
# baked by tools/bake-shaders.sh
qt_add_resources(kmessaging "shaders"
    PREFIX "/shaders"
    BASE shaders
    FILES shaders/dust.frag.qsb
)
# the networks' marks in the rail
qt_add_resources(kmessaging "networks"
    PREFIX "/networks"
    BASE assets/networks
    FILES assets/networks/whatsapp.svg assets/networks/telegram.svg assets/networks/messenger.svg
          assets/networks/instagram.svg assets/networks/signal.svg assets/networks/session.svg
          assets/networks/linked.svg
)
# the skins that come with the app, the notification sounds
qt_add_resources(kmessaging "skins"
    PREFIX "/skins"
    BASE assets/skins
    FILES assets/skins/breeze-light.json assets/skins/breeze-dark.json assets/skins/midnight.json
          assets/skins/graphite.json assets/skins/forest.json assets/skins/sand.json assets/skins/lavender.json
)
qt_add_resources(kmessaging "sounds"
    PREFIX "/sounds"
    BASE assets/sounds
    FILES assets/sounds/drop.ogg assets/sounds/bell.ogg assets/sounds/chord.ogg
          assets/sounds/knock.ogg assets/sounds/glass.ogg assets/sounds/spark.ogg
)
# the app's icons (tools/make-app-icon.py makes them): for Settings > About
# and, as pixmaps, for trays that can't find ours by name (an
# AppImage on Cinnamon, ...)
if(KMESSAGING_DEV)
    set(KM_ICONDIR packaging/dev)
else()
    set(KM_ICONDIR packaging)
endif()
qt_add_resources(kmessaging "appicons"
    PREFIX "/appicons"
    BASE ${KM_ICONDIR}
    FILES ${KM_ICONDIR}/${KM_APPID}.svg ${KM_ICONDIR}/${KM_APPID}-unread.svg
)
qt_add_resources(kmessaging "emoji"
    PREFIX "/emoji"
    BASE assets
    FILES assets/emoji.json
)

target_link_libraries(kmessaging PRIVATE
    kmcore
    Qt6::QuickControls2
    kmupdatesig
)
if(NOT ANDROID)
    target_link_libraries(kmessaging PRIVATE Qt6::Widgets)
endif()
if(WIN32)
    if(KMESSAGING_DEV)
        set(KM_WIN_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/kmessaging-dev.ico")
    else()
        set(KM_WIN_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/kmessaging-stable.ico")
    endif()
    configure_file(packaging/windows/kmessaging.rc.in ${CMAKE_CURRENT_BINARY_DIR}/kmessaging.rc @ONLY)
    # (the resource compiler does not tell that it read the icon)
    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/kmessaging.rc PROPERTIES OBJECT_DEPENDS "${KM_WIN_ICON}")
    target_sources(kmweblogin PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/kmessaging.rc)
    target_sources(kmupdateservice PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/kmessaging.rc)
    target_sources(kmessaging PRIVATE src/singleinstance.h src/singleinstance.cpp
                                      src/wintaskbar.h src/wintaskbar.cpp
                                      src/wintextscale.h src/wintextscale.cpp
                                      src/crashlog.h src/crashlog.cpp ${CMAKE_CURRENT_BINARY_DIR}/kmessaging.rc)
    target_link_libraries(kmessaging PRIVATE ole32 uuid)
    # a window program: no console beside it
    set_target_properties(kmessaging PROPERTIES WIN32_EXECUTABLE ON)
    # everything in the one .exe: Qt's plugins (Windows platform, image
    # formats, FFmpeg media backend), the QML modules the QML imports
    # (Qt's, Kirigami, qqc2-desktop-style, Sonnet, Prison) and Qt's own
    # translations
    # (no TIFF and other rare image formats: libtiff would bring its own
    # compressors along; no QML debugger)
    qt_import_plugins(kmessaging INCLUDE_BY_TYPE multimedia Qt6::QFFmpegMediaPlugin
        EXCLUDE Qt6::QTiffPlugin Qt6::QICNSPlugin Qt6::QTgaPlugin Qt6::QWbmpPlugin
        EXCLUDE_BY_TYPE qmltooling)
    target_sources(kmessaging PRIVATE src/winstatic.cpp)
    # (Windows' own libraries after all the archives: static-suffixes.cmake)
    # the QML modules of the KDE Frameworks built for it; qml/StaticImports.qml
    # names those the app's QML does not import itself (the style, loaded
    # by name)
    set_property(TARGET kmessaging APPEND PROPERTY QT_QML_IMPORT_PATH "${KMSTATIC_PREFIX}/lib/qml")
    # qqc2-desktop-style's, Sonnet's and Prison's QML plugins have no CMake
    # targets of their own (Kirigami's do): made here under the names their
    # qmldir gives, linked whole, as their QML and resources register
    # themselves when loaded
    set(_km_qml_deps_org_kde_desktop KF6::KirigamiPlatform KF6::ConfigGui Qt6::QuickControls2)
    set(_km_qml_deps_org_kde_desktop_private KF6::KirigamiPlatform Qt6::QuickControls2)
    set(_km_qml_deps_qqc2desktopstyleplugin KF6::KirigamiPlatform KF6::ConfigCore Qt6::Widgets Qt6::QuickControls2)
    # (with Sonnet's spell checker on Windows' own, ISpellChecker, a static
    # plugin too, before the library both call into)
    set(_km_qml_deps_sonnetquickplugin "${KMSTATIC_PREFIX}/lib/plugins/kf6/sonnet/libsonnet_ispellchecker.a"
        KF6::SonnetCore Qt6::Quick ole32)
    set(_km_qml_deps_prisonquickplugin KF6::Prison Qt6::Quick)
    foreach(_m org_kde_desktop org_kde_desktop_private qqc2desktopstyleplugin sonnetquickplugin prisonquickplugin)
        add_library(${_m} INTERFACE IMPORTED)
        set_target_properties(${_m} PROPERTIES INTERFACE_LINK_LIBRARIES
            "$<LINK_LIBRARY:WHOLE_ARCHIVE,${KMSTATIC_PREFIX}/lib/lib${_m}.a>;${_km_qml_deps_${_m}}")
        # (Qt links only plugins that come with an init object; main.cpp
        # imports these by their class names)
        target_link_libraries(kmessaging PRIVATE ${_m})
    endforeach()
    qt_import_qml_plugins(kmessaging PATH_TO_SCAN ${CMAKE_CURRENT_SOURCE_DIR}/qml)
    target_compile_definitions(kmessaging PRIVATE KMESSAGING_WINDOWS_STATIC)
elseif(ANDROID)
    # the package: the Java half, the manifest. The bridge and
    # the OpenSSL Qt loads (android/build.sh gives them) go beside the app's own
    # library
    set(KMESSAGING_ANDROID_LIBS "" CACHE STRING "Libraries to put into the package")
    set(KM_ANDROID_ID io.github.damiankantorski.kmessaging)
    if(KMESSAGING_DEV)
        string(APPEND KM_ANDROID_ID .dev)
    endif()
    set(_km_pkg ${CMAKE_CURRENT_BINARY_DIR}/android-package)
    file(REMOVE_RECURSE ${_km_pkg})
    file(GLOB_RECURSE _km_java CONFIGURE_DEPENDS android/app/*)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_km_java} ${KMESSAGING_ANDROID_LIBS})
    file(COPY android/app/java android/app/res DESTINATION ${_km_pkg})
    file(COPY ${KMESSAGING_ANDROID_LIBS} DESTINATION ${_km_pkg}/libs/${ANDROID_ABI})
    set(_km_icon ${CMAKE_CURRENT_SOURCE_DIR}/packaging/io.github.damiankantorski.kmessaging.svg)
    if(KMESSAGING_DEV)
        set(_km_icon ${CMAKE_CURRENT_SOURCE_DIR}/packaging/dev/${KM_APPID}.svg)
    endif()
    find_program(KM_RSVG rsvg-convert REQUIRED)
    foreach(_d "mdpi 48" "hdpi 72" "xhdpi 96" "xxhdpi 144" "xxxhdpi 192")
        separate_arguments(_d)
        list(GET _d 0 _dpi)
        list(GET _d 1 _px)
        file(MAKE_DIRECTORY ${_km_pkg}/res/mipmap-${_dpi})
        execute_process(COMMAND ${KM_RSVG} -w ${_px} -h ${_px} -o ${_km_pkg}/res/mipmap-${_dpi}/ic_launcher.png ${_km_icon}
            COMMAND_ERROR_IS_FATAL ANY)
    endforeach()
    configure_file(android/app/AndroidManifest.xml.in ${_km_pkg}/AndroidManifest.xml @ONLY)
    configure_file(android/app/build.gradle.in ${_km_pkg}/build.gradle @ONLY)
    set_target_properties(kmessaging PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${_km_pkg}"
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_PACKAGE_NAME ${KM_ANDROID_ID}
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}")
    # (where Kirigami's and Prison's QML modules are)
    set_property(TARGET kmessaging APPEND PROPERTY QT_QML_IMPORT_PATH "${KF6Kirigami_DIR}/../../qml")
    math(EXPR _km_code "${PROJECT_VERSION_MAJOR} * 10000 + ${PROJECT_VERSION_MINOR} * 100 + ${PROJECT_VERSION_PATCH}")
    # (KDE's settings take the "lib" off, by which it is loaded)
    set_target_properties(kmessaging PROPERTIES PREFIX lib QT_ANDROID_VERSION_CODE ${_km_code})
    # (FFmpeg's assembly calls within the library; what is built in stays its
    # own: Qt loads an OpenSSL of its own beside it)
    target_link_options(kmessaging PRIVATE LINKER:-Bsymbolic LINKER:--exclude-libs,ALL)
    # the phone's look: a style of ours, and Kirigami's colours for it
    file(GLOB _km_phone CONFIGURE_DEPENDS android/qml/Phone/*)
    list(FILTER _km_phone EXCLUDE REGEX "/Theme\\.qml$")
    qt_add_resources(kmessaging "phone_style" PREFIX "/qt/qml/Kmessaging/Phone"
        BASE android/qml/Phone FILES ${_km_phone})
    qt_add_resources(kmessaging "kirigami_colours" PREFIX "/qt/qml/org/kde/kirigami/styles/Kmessaging.Phone"
        BASE android/qml/Phone FILES android/qml/Phone/Theme.qml)
    # (looked for by androiddeployqt: the icons are SVG)
    target_link_libraries(kmessaging PRIVATE Qt6::Svg KF6::Kirigami Qt6::CorePrivate Qt6::QuickPrivate)
else()
    target_sources(kmessaging PRIVATE src/secretservice.h src/secretservice_p.h src/secretservice.cpp)
    target_link_libraries(kmessaging PRIVATE Qt6::DBus KF6::DBusAddons
        KF6::IconThemes KF6::Notifications KF6::StatusNotifierItem KF6::WindowSystem)
endif()
if(KMESSAGING_SESSION)
    # Session's work: only with libsession (session_off.cpp stands in without it)
    target_sources(kmcore PRIVATE
        src/session/session_p.h src/session/session_account.cpp src/session/session_callbacks.cpp
        src/session/session_rows.cpp src/session/session_views.cpp src/session/session_methods.cpp
        src/session/session_media.cpp src/session/session_jpeg.cpp)
    target_link_libraries(kmcore PRIVATE libsession::client libsession::image)
    if(WIN32)
        # what session-router's networking calls (if_nametoindex) and does
        # not name itself
        # (after the libevent it builds, which calls it: given with that one)
        target_link_libraries(kmcore PRIVATE iphlpapi ws2_32)
        if(TARGET sessiondep_ext_libevent_core)
            set_property(TARGET sessiondep_ext_libevent_core APPEND PROPERTY INTERFACE_LINK_LIBRARIES iphlpapi ws2_32)
        endif()
    endif()
    # the libvips libsession uses (the system's; on Android the one it
    # built): HEIC pictures made JPEG for Qt
    if(ANDROID)
        target_link_libraries(kmcore PRIVATE sessiondep::vips)
        # its GnuTLS beside the OpenSSL of TDLib and ours
        get_target_property(_km_gnutls sessiondep_ext_gnutls IMPORTED_LOCATION)
        add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/gnutls-own-names"
            COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/android/own-names.sh" "${CMAKE_NM}" "${CMAKE_OBJCOPY}"
                "${_km_gnutls}" "${OPENSSL_CRYPTO_LIBRARY}" km_gnutls_
            COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_BINARY_DIR}/gnutls-own-names"
            DEPENDS sessiondep_gnutls_external "${CMAKE_CURRENT_SOURCE_DIR}/android/own-names.sh" VERBATIM)
        add_custom_target(km_gnutls_names DEPENDS "${CMAKE_BINARY_DIR}/gnutls-own-names")
        add_dependencies(kmcore km_gnutls_names)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(KMESSAGING_VIPS REQUIRED IMPORTED_TARGET vips)
        target_link_libraries(kmcore PRIVATE PkgConfig::KMESSAGING_VIPS)
    endif()
    target_compile_definitions(kmcore PUBLIC KMESSAGING_SESSION)
else()
    target_sources(kmcore PRIVATE src/session/session_off.cpp)
endif()
if(KMESSAGING_STATIC_DEPS)
    # the built-in libraries' functions stay the app's own: the plugins it
    # loads (Qt's FFmpeg, OpenSSL's) use the system's copies of the same ones
    target_link_options(kmessaging PRIVATE "LINKER:--exclude-libs,ALL")
endif()
if(KMESSAGING_TDLIB_STATIC)
    target_link_libraries(kmcore PRIVATE Td::TdJsonStatic)
else()
    target_link_libraries(kmcore PRIVATE Td::TdJson)
endif()
if(_tg_id AND _tg_hash)
    target_compile_definitions(kmcore PRIVATE
        KMESSAGING_TG_API_ID=${_tg_id}
        KMESSAGING_TG_API_HASH="${_tg_hash}")
endif()

# what problem reports are encrypted for (src/bugreport.h); made by
# packaging/report-key.sh. Without it a report can only be saved to a file.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/report-cert.pem")
    qt_add_resources(kmessaging "report" PREFIX "/report" BASE packaging FILES packaging/report-cert.pem)
else()
    message(STATUS "Problem reports: saved only (no packaging/report-cert.pem)")
endif()
# and where "Send" takes them (report-server/), one line; without it they go
# only by GitHub or e-mail
set(KM_REPORT_SERVER "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/report-server.txt")
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/report-server.txt" KM_REPORT_SERVER REGEX "^https://[^ ]+$" LIMIT_COUNT 1)
endif()
# (for testing: -DKMESSAGING_REPORT_SERVER_TEST=http://127.0.0.1:8787/report)
if(KMESSAGING_REPORT_SERVER_TEST)
    set(KM_REPORT_SERVER "${KMESSAGING_REPORT_SERVER_TEST}")
endif()
target_compile_definitions(kmessaging PRIVATE KMESSAGING_REPORT_SERVER="${KM_REPORT_SERVER}")

# Translations: the source strings are English; translations/*.ts are compiled
# into the binary under :/i18n. `cmake --build build --target update_translations`
# refreshes the .ts files from the sources (lupdate).
qt_add_translations(TARGETS kmessaging
    SOURCE_TARGETS kmessaging kmcore
    TS_FILES translations/kmessaging_pl.ts
    PLURALS_TS_FILE translations/kmessaging_en.ts
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -no-obsolete -locations none)

# Qt's own (OK, Cancel): in the program too, as an AppImage, a phone, Windows
# and a system without that package have none
file(GLOB _qt_qm "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}/qtbase_*.qm")
list(FILTER _qt_qm INCLUDE REGEX "qtbase_(pl|en)\\.qm$")
if(_qt_qm)
    qt_add_resources(kmessaging qt_translations PREFIX /i18n BASE "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}" FILES ${_qt_qm})
else()
    message(WARNING "Qt's translations not found: its buttons will be in English")
endif()

install(TARGETS kmessaging ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
if(WIN32 OR ANDROID)
    # the rest of a Windows install is packaging/windows/build-windows.sh's
elseif(KMESSAGING_DEV)
    install(FILES packaging/dev/${KM_APPID}.desktop DESTINATION ${KDE_INSTALL_APPDIR})
    install(FILES packaging/dev/kmessaging-dev.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
    install(FILES packaging/dev/${KM_APPID}.svg packaging/dev/${KM_APPID}-unread.svg
            DESTINATION ${KDE_INSTALL_FULL_ICONDIR}/hicolor/scalable/apps)
else()
    install(FILES packaging/io.github.damiankantorski.kmessaging.desktop DESTINATION ${KDE_INSTALL_APPDIR})
    install(FILES packaging/io.github.damiankantorski.kmessaging.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
    install(FILES packaging/kmessaging.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
    install(FILES packaging/io.github.damiankantorski.kmessaging.svg packaging/io.github.damiankantorski.kmessaging-unread.svg
            DESTINATION ${KDE_INSTALL_FULL_ICONDIR}/hicolor/scalable/apps)
endif()
