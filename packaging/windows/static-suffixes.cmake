# Included after every project() of the static Windows build (through
# CMAKE_PROJECT_INCLUDE, toolchain-mingw64-static.cmake):
#
#  - CMake's Windows platform files set the library suffixes to ".dll.a;.a"
#    when a project starts, after the toolchain: only static archives may
#    be found
#  - Windows' libraries the static archives call into, last on every link
#    line, after all of them (OpenSSL's sockets, random numbers and
#    certificate store under Qt Core, freetype's bzip2 and brotli, abseil's stack
#    symbols, harfbuzz's graphite2 and Uniscribe)
set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
foreach(_lang C CXX)
    string(APPEND CMAKE_${_lang}_STANDARD_LIBRARIES
        " -lgraphite2 -lbrotlidec -lbrotlicommon -lbz2 -lcrypt32 -lws2_32 -lbcrypt -liphlpapi -ldbghelp -lrpcrt4 -lusp10")
endforeach()
