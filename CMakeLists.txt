cmake_minimum_required(VERSION 3.24)
project(kmessaging VERSION 0.1.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)

find_package(Qt6 6.7 REQUIRED COMPONENTS Core Gui Widgets Qml Quick QuickControls2 Network DBus LinguistTools)
find_package(KF6 6.0 REQUIRED COMPONENTS Kirigami Notifications StatusNotifierItem WindowSystem DBusAddons)
find_package(Protobuf CONFIG REQUIRED)
# Telegram: TDLib, through its JSON interface (libtdjson); the release
# packages link it statically (docker/build-tdlib.sh, packaging/arch/PKGBUILD)
# (TDLib's version file takes only its exact version, so the minimum is checked here)
find_package(Td REQUIRED)
if(Td_VERSION VERSION_LESS 1.8.30)
    message(FATAL_ERROR "TDLib ${Td_VERSION} is too old, 1.8.30 or newer is needed")
endif()
option(KMESSAGING_TDLIB_STATIC "Link TDLib statically (Td::TdJsonStatic)" OFF)

# the key Telegram gives an app at my.telegram.org; without one built in, the
# login page asks for it (or KMESSAGING_TG_API_ID / _HASH in the environment)
set(KMESSAGING_TG_API_ID "" CACHE STRING "Telegram api_id built into the app")
set(KMESSAGING_TG_API_HASH "" CACHE STRING "Telegram api_hash built into the app")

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

# --- the app
qt_add_executable(kmessaging src/main.cpp)
target_compile_definitions(kmessaging PRIVATE KMESSAGING_VERSION="${PROJECT_VERSION}")
target_include_directories(kmessaging PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

qt_add_qml_module(kmessaging
    URI Kmessaging
    VERSION 1.0
    SOURCES
        src/client.h src/client.cpp
        src/view.h src/view.cpp
        src/workspace.h src/workspace.cpp
        src/settings.h src/settings.cpp
        src/emojimodel.h src/emojimodel.cpp
        src/outbox.h src/outbox.cpp
        src/desktop.h src/desktop.cpp
        src/thumbnails.h src/thumbnails.cpp
        src/pbconvert.h src/pbconvert.cpp
        src/service.h src/service.cpp
        src/telegram.h src/telegram.cpp
    QML_FILES
        qml/Main.qml
        qml/LoginPage.qml
        qml/ChatListPane.qml
        qml/ChatPane.qml
        qml/WorkspaceView.qml
        qml/SettingsDialog.qml
        qml/EmojiPicker.qml
        qml/EmojiHints.qml
        qml/TabItem.qml
        qml/MessageDelegate.qml
        qml/MediaBox.qml
        qml/ThinScrollBar.qml
        qml/ServiceRail.qml
        qml/TelegramLoginPage.qml
        qml/ReactionBar.qml
        qml/Composer.qml
        qml/MediaViewer.qml
        qml/VideoPane.qml
        qml/AudioPlayer.qml
        qml/Avatar.qml
        qml/NewChatDialog.qml
        qml/Helpers.js
)

# chat wallpapers and the emoji data, compiled in
qt_add_resources(kmessaging "backgrounds"
    PREFIX "/backgrounds"
    BASE assets/backgrounds
    FILES assets/backgrounds/blekitny.jpg assets/backgrounds/mietowy.jpg
          assets/backgrounds/grafitowy.jpg
)
qt_add_resources(kmessaging "emoji"
    PREFIX "/emoji"
    BASE assets
    FILES assets/emoji.json
)

target_link_libraries(kmessaging PRIVATE
    whatevr_proto
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Qml Qt6::Quick Qt6::QuickControls2
    Qt6::Network Qt6::DBus
    KF6::Notifications KF6::StatusNotifierItem KF6::WindowSystem KF6::DBusAddons
)
if(KMESSAGING_TDLIB_STATIC)
    target_link_libraries(kmessaging PRIVATE Td::TdJsonStatic)
else()
    target_link_libraries(kmessaging PRIVATE Td::TdJson)
endif()
if(KMESSAGING_TG_API_ID AND KMESSAGING_TG_API_HASH)
    target_compile_definitions(kmessaging PRIVATE
        KMESSAGING_TG_API_ID=${KMESSAGING_TG_API_ID}
        KMESSAGING_TG_API_HASH="${KMESSAGING_TG_API_HASH}")
endif()

# Translations: the source strings are English; translations/*.ts are compiled
# into the binary under :/i18n. `cmake --build build --target update_translations`
# refreshes the .ts files from the sources (lupdate).
qt_add_translations(TARGETS kmessaging
    TS_FILES translations/kmessaging_pl.ts
    PLURALS_TS_FILE translations/kmessaging_en.ts
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -no-obsolete -locations none)

install(TARGETS kmessaging ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES packaging/io.github.damiankantorski.kmessaging.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES packaging/io.github.damiankantorski.kmessaging.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
install(FILES packaging/kmessaging.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
install(FILES packaging/io.github.damiankantorski.kmessaging.svg packaging/io.github.damiankantorski.kmessaging-unread.svg
        DESTINATION ${KDE_INSTALL_FULL_ICONDIR}/hicolor/scalable/apps)
