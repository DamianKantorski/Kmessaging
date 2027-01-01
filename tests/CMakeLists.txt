# Tests of the app's code that stands on its own. A project apart from the
# app's: it needs Qt, FFmpeg, zlib and OpenSSL, but not TDLib, libsession or
# KDE's frameworks, so it builds in seconds (and in CI):
#
#   cmake -S tests -B build/tests -G Ninja && cmake --build build/tests
#   ctest --test-dir build/tests --output-on-failure
cmake_minimum_required(VERSION 3.24)
project(kmessaging-tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()
add_compile_options(-Wall -Wextra)

option(KMESSAGING_TESTS_SANITIZE "Address and undefined behaviour sanitizers" OFF)
if(KMESSAGING_TESTS_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

find_package(Qt6 6.7 REQUIRED COMPONENTS Core DBus Gui Multimedia Network Qml Quick Test)
find_package(ZLIB REQUIRED)
find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavformat>=61 libavcodec>=61 libavfilter>=10 libavutil>=59 libswresample>=5)

set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)
enable_testing()

# km_test(name SOURCES the app's files, in src/ LIBS libraries RUN what starts it)
function(km_test name)
    cmake_parse_arguments(T "" "" "SOURCES;LIBS;RUN" ${ARGN})
    list(TRANSFORM T_SOURCES PREPEND "${SRC}/")
    add_executable(${name} ${name}.cpp ${T_SOURCES})
    target_include_directories(${name} PRIVATE ${SRC} ${SRC}/bridge ${SRC}/update)
    target_link_libraries(${name} PRIVATE Qt6::Core Qt6::Test ${T_LIBS})
    add_test(NAME ${name} COMMAND ${T_RUN} $<TARGET_FILE:${name}>)
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
endfunction()

km_test(tst_privatefiles SOURCES privatefiles.h privatefiles.cpp accountdirs.h accountdirs.cpp)
km_test(tst_accountdirs SOURCES accountdirs.h accountdirs.cpp)
km_test(tst_dbcopies SOURCES dbcopies.h dbcopies.cpp)
km_test(tst_skinscheme SOURCES skinscheme.h skinscheme.cpp LIBS Qt6::Gui)
km_test(tst_report SOURCES report/redact.h report/redact.cpp report/seal.h report/seal.cpp LIBS OpenSSL::Crypto)
km_test(tst_linked SOURCES linked/merge.h linked/merge.cpp linked/groups.h linked/groups.cpp)
km_test(tst_albums SOURCES albums.h)
km_test(tst_emojifont SOURCES emojifont.h emojifont.cpp LIBS Qt6::Gui)
km_test(tst_zip SOURCES zip.h zip.cpp LIBS ZLIB::ZLIB)
km_test(tst_folderupdate SOURCES update/folderupdate.h update/folderupdate.cpp zip.h zip.cpp LIBS ZLIB::ZLIB)
km_test(tst_cookies SOURCES bridge/cookies.h bridge/cookies.cpp)
km_test(tst_messagegroups SOURCES messagegroups.h messagegroups.cpp LIBS Qt6::Qml)
km_test(tst_linkpreviews SOURCES linkpreviews.h linkpreviews.cpp LIBS Qt6::Gui Qt6::Network Qt6::Qml)
km_test(tst_media SOURCES media.h media.cpp LIBS Qt6::Gui PkgConfig::FFMPEG)
km_test(tst_updatesig SOURCES update/updatesig.h update/updatesig.cpp LIBS OpenSSL::Crypto)
km_test(tst_audiodevices SOURCES audiodevices.h audiodevices.cpp LIBS Qt6::Multimedia Qt6::Qml)
# (Qt's backend looks for video decoders, and NVIDIA's driver leaks as it does)
set_property(TEST tst_audiodevices APPEND PROPERTY ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
km_test(tst_thumbnails SOURCES thumbnails.h thumbnails.cpp LIBS Qt6::Quick)
km_test(tst_sealed SOURCES links/sealed.h links/sealed.cpp LIBS OpenSSL::Crypto ZLIB::ZLIB)
# the public half of the key the test signs with (RFC 8032, 7.1, test 1),
# not the releases' one
target_compile_definitions(tst_updatesig PRIVATE
    KMESSAGING_UPDATE_PUBKEY="11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo=")

if(UNIX)
    km_test(tst_olddaemon SOURCES bridge/olddaemon.h bridge/olddaemon.cpp)
    km_test(tst_crashwatch SOURCES crashwatch.h crashwatch.cpp)
    target_compile_definitions(tst_crashwatch PRIVATE KMESSAGING_EXE="crashwatch-test" KMESSAGING_VERSION="0")
endif()

# on a session bus of its own: never the user's wallet
find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
km_test(tst_secretservice SOURCES secretservice.h secretservice_p.h secretservice.cpp LIBS Qt6::DBus
    RUN ${DBUS_RUN_SESSION} --)
